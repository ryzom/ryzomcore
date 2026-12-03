/**
 * \file ut_color_selector.test.cpp
 * \brief Tests of CColorSwatch and CColorSelectorDialog: live signals, Reset, original, retargeting, drops.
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

#include <memory>

#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QPushButton>

#include "test_support.h"
#include "widgets/color_field.h"
#include "widgets/color_math.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/gradient_slider.h"
#include "widgets/spinner.h"

using namespace NLMTLUI;
using namespace NLMTLTEST;

namespace {

void connectAll(CColorSwatch *swatch, CSignalLog *log)
{
	QObject::connect(swatch, &CColorSwatch::interactionStarted, log, &CSignalLog::started);
	QObject::connect(swatch, &CColorSwatch::valueChanging, log, &CSignalLog::changingColor);
	QObject::connect(swatch, &CColorSwatch::interactionFinished, log, &CSignalLog::finished);
	QObject::connect(swatch, &CColorSwatch::valueEdited, log, &CSignalLog::editedColor);
}

/// What a drag does: the target is entered (and has to accept), then the drop is delivered
bool dropOn(CColorSwatch *target, const QMimeData *data, Qt::KeyboardModifiers modifiers)
{
	QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction, data, Qt::LeftButton, modifiers);
	QApplication::sendEvent(target, &enter);
	if (!enter.isAccepted())
		return false;
	QDropEvent drop(QPointF(5, 5), Qt::CopyAction, data, Qt::LeftButton, modifiers);
	QApplication::sendEvent(target, &drop);
	return drop.isAccepted();
}

/// A swatch that does not open the shared selector on a click, and a dialog of the test's own
struct SFixture
{
	CColorSwatch Swatch;
	CSignalLog Log;
	CColorSelectorDialog Dialog;

	SFixture()
	{
		Swatch.setLabel(QStringLiteral("Ambient"));
		Swatch.setColor(QColor(63, 63, 63));
		Swatch.setOpensSelectorOnClick(false);
		Swatch.resize(60, 16);
		connectAll(&Swatch, &Log);
	}

	/// What the user does: select the text of a spinner of the dialog, type a number and press Enter
	void typeInto(int spinnerIndex, const QString &text)
	{
		QLineEdit *edit = Dialog.spinner(spinnerIndex)->lineEdit();
		edit->selectAll();
		typeText(edit, text);
		keyClick(edit, Qt::Key_Return);
	}
};

} // namespace

TEST(CUTMtlColorSwatch, setColorIsSilentButForTheViewNotification)
{
	CColorSwatch swatch;
	CSignalLog log;
	connectAll(&swatch, &log);
	int notified = 0;
	QObject::connect(&swatch, &CColorSwatch::colorChanged, [&notified](const QColor &) { ++notified; });

	swatch.setColor(QColor(10, 20, 30, 99));
	EXPECT_EQ(QColor(10, 20, 30), swatch.color());
	EXPECT_EQ(255, swatch.color().alpha()) << "a swatch is opaque";
	EXPECT_EQ(1, notified);
	swatch.setColor(QColor(10, 20, 30));
	EXPECT_EQ(1, notified) << "the same colour is no change";
	EXPECT_TRUE(log.lines.isEmpty()) << qPrintable(log.joined());
}

TEST(CUTMtlColorSwatch, clickEmitsClickedAndOpensTheSharedSelector)
{
	QWidget window;
	CColorSwatch *swatch = new CColorSwatch(&window);
	swatch->setGeometry(10, 10, 60, 16);
	swatch->setLabel(QStringLiteral("Diffuse"));
	swatch->setColor(QColor(127, 127, 127));
	int clicks = 0;
	QObject::connect(swatch, &CColorSwatch::clicked, [&clicks]() { ++clicks; });

	mousePress(swatch, QPoint(5, 5));
	mouseRelease(swatch, QPoint(5, 5));
	EXPECT_EQ(1, clicks);
	CColorSelectorDialog *dialog = CColorSelectorDialog::shared(&window);
	EXPECT_EQ(swatch, dialog->target());
	EXPECT_TRUE(dialog->isVisible());
	EXPECT_EQ(QStringLiteral("Color Selector: Diffuse"), dialog->windowTitle());
	EXPECT_EQ(dialog, CColorSelectorDialog::shared(&window)) << "one dialog, reused";
	dialog->close();
	EXPECT_EQ(nullptr, dialog->target());
}

TEST(CUTMtlColorSwatch, aReleaseOutsideIsNoClick)
{
	CColorSwatch swatch;
	swatch.setOpensSelectorOnClick(false);
	swatch.resize(60, 16);
	int clicks = 0;
	QObject::connect(&swatch, &CColorSwatch::clicked, [&clicks]() { ++clicks; });
	mousePress(&swatch, QPoint(5, 5));
	mouseRelease(&swatch, QPoint(200, 5));
	EXPECT_EQ(0, clicks);
}

TEST(CUTMtlColorSwatch, dropCopiesTheColour)
{
	CColorSwatch source;
	CColorSwatch target;
	source.setColor(QColor(255, 0, 0));
	target.setColor(QColor(0, 0, 255));
	CSignalLog log;
	connectAll(&target, &log);
	CSignalLog sourceLog;
	connectAll(&source, &sourceLog);
	QStringList order;
	QObject::connect(&target, &CColorSwatch::dropStarted, [&order](CColorSwatch *, bool swap) { order << (swap ? QStringLiteral("started-swap") : QStringLiteral("started")); });
	QObject::connect(&target, &CColorSwatch::valueEdited, [&order](const QColor &) { order << QStringLiteral("edited"); });
	QObject::connect(&target, &CColorSwatch::dropFinished, [&order]() { order << QStringLiteral("finished"); });

	std::unique_ptr<QMimeData> data(source.createDragData());
	EXPECT_TRUE(dropOn(&target, data.get(), Qt::NoModifier));
	EXPECT_EQ(QColor(255, 0, 0), target.color());
	EXPECT_EQ(QColor(255, 0, 0), source.color());
	EXPECT_EQ(QStringLiteral("edited(#ff0000)"), log.joined()) << "a drop is a single change";
	EXPECT_TRUE(sourceLog.lines.isEmpty());
	EXPECT_EQ(QStringList() << QStringLiteral("started") << QStringLiteral("edited") << QStringLiteral("finished"), order);
}

TEST(CUTMtlColorSwatch, dropWithShiftSwapsTheColours)
{
	CColorSwatch source;
	CColorSwatch target;
	source.setColor(QColor(255, 0, 0));
	target.setColor(QColor(0, 0, 255));
	CSignalLog log;
	connectAll(&target, &log);
	CSignalLog sourceLog;
	connectAll(&source, &sourceLog);

	std::unique_ptr<QMimeData> data(source.createDragData());
	EXPECT_TRUE(dropOn(&target, data.get(), Qt::ShiftModifier));

	EXPECT_EQ(QColor(255, 0, 0), target.color());
	EXPECT_EQ(QColor(0, 0, 255), source.color());
	EXPECT_EQ(QStringLiteral("edited(#ff0000)"), log.joined());
	EXPECT_EQ(QStringLiteral("edited(#0000ff)"), sourceLog.joined());
}

TEST(CUTMtlColorSwatch, dropOfAColourFromElsewhereIsCopied)
{
	CColorSwatch target;
	target.setColor(QColor(0, 0, 255));
	CSignalLog log;
	connectAll(&target, &log);

	QMimeData data;
	data.setColorData(QColor(1, 2, 3));
	EXPECT_TRUE(dropOn(&target, &data, Qt::ShiftModifier));
	EXPECT_EQ(QColor(1, 2, 3), target.color());
	EXPECT_EQ(QStringLiteral("edited(#010203)"), log.joined());
}

TEST(CUTMtlColorSwatch, dropOfSomethingElseIsRefused)
{
	CColorSwatch target;
	target.setColor(QColor(0, 0, 255));
	QMimeData data;
	data.setText(QStringLiteral("not a colour"));
	EXPECT_FALSE(dropOn(&target, &data, Qt::NoModifier)) << "the target does not accept the drag";
	EXPECT_EQ(QColor(0, 0, 255), target.color());
}

TEST(CUTMtlColorSwatch, dropOnItselfChangesNothing)
{
	CColorSwatch swatch;
	swatch.setColor(QColor(5, 6, 7));
	CSignalLog log;
	connectAll(&swatch, &log);
	std::unique_ptr<QMimeData> data(swatch.createDragData());
	dropOn(&swatch, data.get(), Qt::ShiftModifier);
	EXPECT_TRUE(log.lines.isEmpty());
	EXPECT_EQ(QColor(5, 6, 7), swatch.color());
}

TEST(CUTMtlColorSwatch, aDisabledSwatchTakesNoDrop)
{
	CColorSwatch source;
	CColorSwatch target;
	source.setColor(QColor(255, 0, 0));
	target.setEnabled(false);
	std::unique_ptr<QMimeData> data(source.createDragData());
	EXPECT_FALSE(dropOn(&target, data.get(), Qt::NoModifier));
	EXPECT_NE(QColor(255, 0, 0), target.color());
}

TEST(CUTMtlColorSelector, editStartsTheSessionAndNamesTheDialog)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);
	EXPECT_EQ(QStringLiteral("start"), f.Log.joined());
	EXPECT_EQ(&f.Swatch, f.Dialog.target());
	EXPECT_EQ(QStringLiteral("Color Selector: Ambient"), f.Dialog.windowTitle());
	EXPECT_EQ(QColor(63, 63, 63), f.Dialog.color());
	EXPECT_EQ(QColor(63, 63, 63), f.Dialog.originalColor());
	EXPECT_EQ(63, int(f.Dialog.spinner(0)->value()));
	EXPECT_EQ(63, int(f.Dialog.spinner(5)->value()));
	EXPECT_EQ(QColor(63, 63, 63), f.Dialog.compare()->newColor());
	EXPECT_EQ(QColor(63, 63, 63), f.Dialog.compare()->originalColor());
	EXPECT_TRUE(f.Swatch.isBeingEdited());
}

TEST(CUTMtlColorSelector, changesReachTheSwatchLiveAndCloseEndsTheSession)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);
	f.typeInto(0, QStringLiteral("200"));
	EXPECT_EQ(QColor(200, 63, 63), f.Swatch.color());
	f.typeInto(2, QStringLiteral("10"));
	EXPECT_EQ(QColor(200, 63, 10), f.Swatch.color());
	EXPECT_EQ(QStringLiteral("start changing(#c83f3f) changing(#c83f0a)"), f.Log.joined());

	f.Dialog.closeButton()->click();
	EXPECT_EQ(QStringLiteral("start changing(#c83f3f) changing(#c83f0a) finish(true)"), f.Log.joined());
	EXPECT_FALSE(f.Dialog.isVisible());
	EXPECT_EQ(nullptr, f.Dialog.target());
	EXPECT_EQ(QColor(200, 63, 10), f.Swatch.color()) << "Close keeps the colour";
	EXPECT_FALSE(f.Swatch.isBeingEdited());
}

TEST(CUTMtlColorSelector, enterInASpinnerDoesNotCloseTheDialog)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);
	f.typeInto(1, QStringLiteral("100"));
	EXPECT_TRUE(f.Dialog.isVisible());
	EXPECT_EQ(0, f.Log.lines.count(QStringLiteral("finish(true)")));
}

TEST(CUTMtlColorSelector, resetPutsTheOpeningColourBack)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);
	f.typeInto(0, QStringLiteral("200"));
	f.typeInto(1, QStringLiteral("100"));
	f.Log.clear();

	f.Dialog.resetButton()->click();
	EXPECT_EQ(QColor(63, 63, 63), f.Swatch.color());
	EXPECT_EQ(QColor(63, 63, 63), f.Dialog.color());
	EXPECT_EQ(QStringLiteral("changing(#3f3f3f)"), f.Log.joined()) << "a change inside the session; the session goes on";
	EXPECT_TRUE(f.Dialog.isVisible());
	EXPECT_EQ(63, int(f.Dialog.spinner(0)->value()));
	EXPECT_EQ(63, int(f.Dialog.spinner(1)->value()));
}

TEST(CUTMtlColorSelector, clickingTheOriginalSwatchRestoresIt)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);
	f.typeInto(2, QStringLiteral("250"));
	EXPECT_EQ(QColor(63, 63, 250), f.Swatch.color());
	CColorCompare *compare = f.Dialog.compare();
	EXPECT_EQ(QColor(63, 63, 250), compare->newColor());
	EXPECT_EQ(QColor(63, 63, 63), compare->originalColor());

	// the new colour half does nothing, the original half restores
	mousePress(compare, compare->newRect().center());
	EXPECT_EQ(QColor(63, 63, 250), f.Swatch.color());
	mousePress(compare, compare->originalRect().center());
	EXPECT_EQ(QColor(63, 63, 63), f.Swatch.color());
	EXPECT_EQ(QColor(63, 63, 63), compare->newColor());
}

TEST(CUTMtlColorSelector, anotherSwatchRetargetsTheDialog)
{
	SFixture f;
	CColorSwatch other;
	other.setLabel(QStringLiteral("Diffuse"));
	other.setColor(QColor(127, 127, 127));
	CSignalLog otherLog;
	connectAll(&other, &otherLog);

	f.Dialog.edit(&f.Swatch);
	f.typeInto(0, QStringLiteral("10"));
	f.Dialog.edit(&other);

	EXPECT_EQ(QStringLiteral("start changing(#0a3f3f) finish(true)"), f.Log.joined()) << "the first swatch ends its gesture";
	EXPECT_EQ(QStringLiteral("start"), otherLog.joined());
	EXPECT_EQ(&other, f.Dialog.target());
	EXPECT_EQ(QStringLiteral("Color Selector: Diffuse"), f.Dialog.windowTitle());
	EXPECT_EQ(QColor(127, 127, 127), f.Dialog.color());
	EXPECT_EQ(127, int(f.Dialog.spinner(0)->value()));

	// edits now go to the other swatch only
	f.Log.clear();
	f.typeInto(1, QStringLiteral("0"));
	EXPECT_EQ(QColor(127, 0, 127), other.color());
	EXPECT_EQ(QColor(10, 63, 63), f.Swatch.color());
	EXPECT_TRUE(f.Log.lines.isEmpty());

	// Reset returns to the colour of the swatch the dialog was pointed at last
	f.Dialog.resetButton()->click();
	EXPECT_EQ(QColor(127, 127, 127), other.color());
	EXPECT_EQ(QColor(10, 63, 63), f.Swatch.color());
}

TEST(CUTMtlColorSelector, pointingAtTheSameSwatchAgainKeepsTheSession)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);
	f.typeInto(0, QStringLiteral("10"));
	f.Log.clear();
	f.Dialog.edit(&f.Swatch);
	EXPECT_TRUE(f.Log.lines.isEmpty());
	EXPECT_EQ(QColor(63, 63, 63), f.Dialog.originalColor()) << "the original is the colour of the session's start";
}

TEST(CUTMtlColorSelector, aSecondSessionOfTheSameSwatchStartsFromItsColourNow)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);
	f.typeInto(0, QStringLiteral("10"));
	f.Dialog.closeButton()->click();
	f.Log.clear();

	f.Dialog.edit(&f.Swatch);
	EXPECT_EQ(QStringLiteral("start"), f.Log.joined());
	EXPECT_EQ(QColor(10, 63, 63), f.Dialog.originalColor());
}

TEST(CUTMtlColorSelector, theDialogFollowsAColourSetFromOutside)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);
	CSignalLog dialogLog;
	QObject::connect(&f.Dialog, &CColorSelectorDialog::colorChanged, &dialogLog, &CSignalLog::changingColor);
	f.Log.clear();

	f.Swatch.setColor(QColor(1, 2, 3)); // an undo, say
	EXPECT_EQ(QColor(1, 2, 3), f.Dialog.color());
	EXPECT_EQ(1, int(f.Dialog.spinner(0)->value()));
	EXPECT_EQ(3, int(f.Dialog.spinner(2)->value()));
	EXPECT_EQ(QColor(63, 63, 63), f.Dialog.originalColor());
	EXPECT_TRUE(f.Log.lines.isEmpty()) << "the swatch's edit signals are for the user's changes";
	EXPECT_EQ(QStringLiteral("changing(#010203)"), dialogLog.joined());
}

TEST(CUTMtlColorSelector, aDestroyedSwatchClosesTheDialog)
{
	CColorSelectorDialog dialog;
	CColorSwatch *swatch = new CColorSwatch;
	swatch->setColor(QColor(9, 9, 9));
	dialog.edit(swatch);
	ASSERT_TRUE(dialog.isVisible());
	delete swatch;
	EXPECT_FALSE(dialog.isVisible());
	EXPECT_EQ(nullptr, dialog.target());
}

TEST(CUTMtlColorSelector, hueBlacknessFieldSetsHueAndBlackness)
{
	SFixture f;
	f.Swatch.setColor(QColor(0, 0, 0));
	f.Dialog.edit(&f.Swatch);
	CColorField *field = f.Dialog.field();

	mousePress(field, field->positionOf(85, 0));
	EXPECT_EQ(QColor(0, 255, 0), f.Dialog.color()) << "hue 85, no blackness, no whiteness";
	EXPECT_EQ(85, int(f.Dialog.spinner(3)->value()));
	EXPECT_EQ(255, int(f.Dialog.spinner(4)->value()));
	EXPECT_EQ(255, int(f.Dialog.spinner(5)->value()));

	const QPoint there = field->positionOf(170, 128);
	int hue = 0;
	int blackness = 0;
	field->valuesAt(there, hue, blackness); // a pixel is a little more than one step of the value
	mouseMove(field, there);
	EXPECT_EQ(hue, f.Dialog.model().hbw().H);
	EXPECT_EQ(blackness, f.Dialog.model().hbw().B);
	const ColorMath::SRgb expected = ColorMath::hbwToRgb(ColorMath::SHbw { hue, blackness, 0 });
	EXPECT_EQ(QColor(expected.R, expected.G, expected.B), f.Dialog.color());
	mouseRelease(field, there);
	EXPECT_TRUE(f.Swatch.isBeingEdited()) << "the field's gesture is part of the dialog's session";
}

TEST(CUTMtlColorSelector, whitenessStripLightensTheColour)
{
	SFixture f;
	f.Swatch.setColor(QColor(0, 255, 0));
	f.Dialog.edit(&f.Swatch);
	CGradientSlider *strip = f.Dialog.whitenessStrip();
	EXPECT_EQ(0, strip->value());

	mousePress(strip, QPoint(strip->width() / 2, strip->positionOf(255)));
	mouseRelease(strip, QPoint(strip->width() / 2, strip->positionOf(255)));
	EXPECT_EQ(255, strip->value());
	EXPECT_EQ(QColor(255, 255, 255), f.Dialog.color()) << "top of the strip is white";
	EXPECT_EQ(QColor(255, 255, 255), f.Swatch.color());

	mousePress(strip, QPoint(strip->width() / 2, strip->positionOf(0)));
	mouseRelease(strip, QPoint(strip->width() / 2, strip->positionOf(0)));
	EXPECT_EQ(QColor(0, 255, 0), f.Dialog.color());
}

TEST(CUTMtlColorSelector, escapeInTheFieldPutsTheCrossHairBack)
{
	SFixture f;
	f.Swatch.setColor(QColor(0, 255, 0));
	f.Dialog.edit(&f.Swatch);
	CColorField *field = f.Dialog.field();
	const int hue = field->hue();
	const int blackness = field->blackness();

	mousePress(field, field->positionOf(200, 100));
	EXPECT_NE(hue, field->hue());
	keyClick(field, Qt::Key_Escape);
	EXPECT_EQ(hue, field->hue());
	EXPECT_EQ(blackness, field->blackness());
	EXPECT_EQ(QColor(0, 255, 0), f.Dialog.color());
	EXPECT_FALSE(field->isInteracting());
}

TEST(CUTMtlColorSelector, slidersSetTheirChannels)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);

	CGradientSlider *red = f.Dialog.slider(0);
	mousePress(red, QPoint(red->positionOf(255), 2));
	const QPoint at100 = QPoint(red->positionOf(100), 2);
	const int expectedRed = red->valueAt(at100); // a pixel is a little more than one step of the value
	mouseMove(red, at100);
	mouseRelease(red, at100);
	EXPECT_EQ(expectedRed, f.Dialog.model().rgb().R);
	EXPECT_EQ(expectedRed, int(f.Dialog.spinner(0)->value()));
	EXPECT_NEAR(100, expectedRed, 1);

	CGradientSlider *value = f.Dialog.slider(5);
	mousePress(value, QPoint(value->positionOf(0), 2));
	mouseRelease(value, QPoint(value->positionOf(0), 2));
	EXPECT_EQ(QColor(0, 0, 0), f.Dialog.color());
	EXPECT_EQ(0, int(f.Dialog.spinner(5)->value()));
	EXPECT_EQ(QColor(0, 0, 0), f.Swatch.color());
}

TEST(CUTMtlColorSelector, hueSpinnerKeepsTheHueOfAGrey)
{
	SFixture f;
	f.Swatch.setColor(QColor(100, 100, 100));
	f.Dialog.edit(&f.Swatch);
	f.typeInto(3, QStringLiteral("120"));
	EXPECT_EQ(120, int(f.Dialog.spinner(3)->value())) << "a grey has no hue, but the one typed stays";
	f.typeInto(4, QStringLiteral("255"));
	EXPECT_EQ(120, int(f.Dialog.spinner(3)->value()));
	const ColorMath::SRgb expected = ColorMath::hsvToRgb(ColorMath::SHsv { 120, 255, 100 });
	EXPECT_EQ(QColor(expected.R, expected.G, expected.B), f.Dialog.color());
}

TEST(CUTMtlColorSelector, stripsShowWhatTheSliderMakes)
{
	SFixture f;
	f.Swatch.setColor(QColor(50, 100, 150));
	f.Dialog.edit(&f.Swatch);
	const ColorMath::SHsv hsv = f.Dialog.model().hsv();
	const ColorMath::SHbw hbw = f.Dialog.model().hbw();

	EXPECT_EQ(qRgb(0, 100, 150), f.Dialog.slider(0)->gradient()[0]);
	EXPECT_EQ(qRgb(255, 100, 150), f.Dialog.slider(0)->gradient()[255]);
	EXPECT_EQ(qRgb(50, 0, 150), f.Dialog.slider(1)->gradient()[0]);
	EXPECT_EQ(qRgb(50, 255, 150), f.Dialog.slider(1)->gradient()[255]);
	EXPECT_EQ(qRgb(50, 100, 0), f.Dialog.slider(2)->gradient()[0]);
	EXPECT_EQ(qRgb(50, 100, 255), f.Dialog.slider(2)->gradient()[255]);

	const ColorMath::SRgb now = ColorMath::hsvToRgb(hsv);
	EXPECT_EQ(qRgb(now.R, now.G, now.B), f.Dialog.slider(3)->gradient()[hsv.H]) << "the strip passes through the colour";
	EXPECT_EQ(qRgb(150, 150, 150), f.Dialog.slider(4)->gradient()[0]) << "no saturation is the grey of the value";
	EXPECT_EQ(qRgb(0, 0, 0), f.Dialog.slider(5)->gradient()[0]);
	const ColorMath::SRgb bright = ColorMath::hsvToRgb(ColorMath::SHsv { hsv.H, hsv.S, 255 });
	EXPECT_EQ(qRgb(bright.R, bright.G, bright.B), f.Dialog.slider(5)->gradient()[255]);

	const ColorMath::SRgb white = ColorMath::hbwToRgb(ColorMath::SHbw { hbw.H, hbw.B, 255 });
	EXPECT_EQ(qRgb(white.R, white.G, white.B), f.Dialog.whitenessStrip()->gradient()[255]);

	// the field is drawn with the whiteness of the colour: the cross hair sits on the colour itself
	const QImage image = f.Dialog.field()->fieldImage();
	const QPoint at = f.Dialog.field()->positionOf(hbw.H, hbw.B) - f.Dialog.field()->fieldRect().topLeft();
	const QColor under = QColor(image.pixel(at));
	EXPECT_NEAR(under.red(), 50, 6);
	EXPECT_NEAR(under.green(), 100, 6);
	EXPECT_NEAR(under.blue(), 150, 6);
}

TEST(CUTMtlColorSelector, setColorFromOutsideReachesTheSwatch)
{
	SFixture f;
	f.Dialog.edit(&f.Swatch);
	f.Log.clear();
	f.Dialog.setColor(QColor(9, 8, 7));
	EXPECT_EQ(QColor(9, 8, 7), f.Swatch.color());
	EXPECT_EQ(QStringLiteral("changing(#090807)"), f.Log.joined());
}

TEST(CUTMtlColorSelector, reviewImages)
{
	CColorSwatch swatch;
	swatch.setLabel(QStringLiteral("Diffuse"));
	swatch.setColor(QColor(200, 120, 60));
	CColorSelectorDialog dialog;
	dialog.edit(&swatch);
	dialog.setColor(QColor(60, 140, 200));
	QCoreApplication::processEvents();
	saveWidget(&dialog, QStringLiteral("color_selector"));

	QWidget row;
	row.setFixedSize(200, 40);
	const QColor colors[3] = { QColor(63, 63, 63), QColor(127, 127, 127), QColor(255, 0, 0) };
	for (int i = 0; i < 3; ++i)
	{
		CColorSwatch *sw = new CColorSwatch(&row);
		sw->setColor(colors[i]);
		sw->setGeometry(10 + i * 62, 10, 56, 16);
	}
	row.show();
	QCoreApplication::processEvents();
	saveWidget(&row, QStringLiteral("swatches"));
	EXPECT_FALSE(row.grab().isNull());
}
