/**
 * \file ut_derived_palette.test.cpp
 * \brief Tests of setDerivedPalette: a widget's own colours follow the palette of the application.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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
#include <QLabel>
#include <QPalette>
#include <QVBoxLayout>

#include "test_support.h"
#include "widgets/derived_palette.h"

using namespace NLMTLUI;

namespace {

/// Puts the palette of the application back when the test ends.
struct SPaletteGuard
{
	SPaletteGuard()
	    : Before(QApplication::palette())
	{
	}
	~SPaletteGuard()
	{
		QApplication::setPalette(Before);
		QCoreApplication::processEvents();
	}
	QPalette Before;
};

QPalette paletteOf(const QColor &window, const QColor &text)
{
	QPalette palette;
	palette.setColor(QPalette::Window, window);
	palette.setColor(QPalette::WindowText, text);
	palette.setColor(QPalette::Base, window.lighter(120));
	palette.setColor(QPalette::Text, text);
	return palette;
}

} // namespace

// A colour of a widget's own that is made from the palette of the application is made again when that palette changes;
// the colours it does not set stay the inherited ones, for the widget and for what is in it
TEST(CUTMtlDerivedPalette, theOwnColoursFollowThePaletteOfTheApplication)
{
	SPaletteGuard guard;
	const QColor lightWindow(240, 240, 240), lightText(10, 10, 10), darkWindow(50, 50, 50), darkText(230, 230, 230);
	QApplication::setPalette(paletteOf(lightWindow, lightText));
	QCoreApplication::processEvents();

	QWidget host;
	QVBoxLayout *layout = new QVBoxLayout(&host);
	QWidget *panel = new QWidget(&host);
	layout->addWidget(panel);
	QLabel *inside = new QLabel("text", panel);
	int made = 0;
	setDerivedPalette(panel, [&made](const QPalette &inherited, QPalette &own) {
		++made;
		own.setColor(QPalette::Window, inherited.color(QPalette::Window).darker(150));
	});
	EXPECT_EQ(made, 1);
	EXPECT_EQ(panel->palette().color(QPalette::Window), lightWindow.darker(150));
	EXPECT_EQ(panel->palette().color(QPalette::WindowText), lightText) << "a colour it does not set is the inherited one";
	EXPECT_EQ(inside->palette().color(QPalette::Window), lightWindow.darker(150)) << "what is in the widget takes its colours";

	// another palette of the application: made again from it
	QApplication::setPalette(paletteOf(darkWindow, darkText));
	QCoreApplication::processEvents();
	EXPECT_GE(made, 2);
	EXPECT_EQ(panel->palette().color(QPalette::Window), darkWindow.darker(150));
	EXPECT_EQ(panel->palette().color(QPalette::WindowText), darkText);
	EXPECT_EQ(inside->palette().color(QPalette::Window), darkWindow.darker(150));
	EXPECT_EQ(inside->palette().color(QPalette::WindowText), darkText);
	EXPECT_EQ(host.palette().color(QPalette::Window), darkWindow) << "the widget around it has none of its colours";

	// a second call replaces the first
	setDerivedPalette(panel, [](const QPalette &inherited, QPalette &own) { own.setColor(QPalette::WindowText, inherited.color(QPalette::Window)); });
	EXPECT_EQ(panel->palette().color(QPalette::Window), darkWindow) << "the colour of the first call is the inherited one again";
	EXPECT_EQ(panel->palette().color(QPalette::WindowText), darkWindow);
	QApplication::setPalette(paletteOf(lightWindow, lightText));
	QCoreApplication::processEvents();
	EXPECT_EQ(panel->palette().color(QPalette::WindowText), lightWindow);
	EXPECT_EQ(panel->palette().color(QPalette::Window), lightWindow);

	// no function: no colour of its own
	setDerivedPalette(panel, TDerivePalette());
	EXPECT_EQ(panel->palette().color(QPalette::WindowText), lightText);
	QApplication::setPalette(paletteOf(darkWindow, darkText));
	QCoreApplication::processEvents();
	EXPECT_EQ(panel->palette().color(QPalette::WindowText), darkText);
}
