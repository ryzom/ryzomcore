/**
 * \file ut_severity_colours.test.cpp
 * \brief The colours of the editor's severities: red errors, amber warnings, notes in the text colour, for the light and the dark
 * palette; readable as text on the base and the window colour, apart from each other and from the text by lightness as well
 * as by hue, also for a reader who does not tell red from green.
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

#include "widgets/severity_colours.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using NLMTLUI::severityColour;
using NLMTLUI::TSeverity;

namespace {

double linear(int channel)
{
	const double c = channel / 255.0;
	return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double luminance(const QColor &c)
{
	return 0.2126 * linear(c.red()) + 0.7152 * linear(c.green()) + 0.0722 * linear(c.blue());
}

/// The WCAG contrast ratio
double contrast(const QColor &a, const QColor &b)
{
	const double la = luminance(a), lb = luminance(b);
	return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

/// A colour as a reader with protanopia (protan) or deuteranopia sees it (Machado et al. 2009, severity 1.0, on linear RGB)
QColor seenAs(const QColor &c, bool protan)
{
	static const double p[3][3] = { { 0.152286, 1.052583, -0.204868 }, { 0.114503, 0.786281, 0.099216 }, { -0.003882, -0.048116, 1.051998 } };
	static const double d[3][3] = { { 0.367322, 0.860646, -0.227968 }, { 0.280085, 0.672501, 0.047413 }, { -0.011820, 0.042940, 0.968881 } };
	const double(*m)[3] = protan ? p : d;
	const double v[3] = { linear(c.red()), linear(c.green()), linear(c.blue()) };
	int out[3];
	for (int i = 0; i < 3; ++i)
	{
		const double x = std::min(1.0, std::max(0.0, m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2]));
		out[i] = (int)std::lround(255.0 * (x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055));
	}
	return QColor(out[0], out[1], out[2]);
}

QPalette palette(const QColor &window, const QColor &base, const QColor &text)
{
	QPalette p(window);
	p.setColor(QPalette::Base, base);
	p.setColor(QPalette::Text, text);
	return p;
}

/// The editor's light and dark themes (theme.cpp)
QPalette lightTheme()
{
	return palette(QColor(239, 239, 239), Qt::white, Qt::black);
}

QPalette darkTheme()
{
	return palette(QColor(53, 53, 53), QColor(35, 35, 35), Qt::white);
}

void checkPalette(const QPalette &p, const char *name)
{
	SCOPED_TRACE(name);
	const QColor red = severityColour(p, TSeverity::Error);
	const QColor amber = severityColour(p, TSeverity::Warning);
	const QColor text = severityColour(p, TSeverity::Note);
	EXPECT_EQ(text, p.color(QPalette::Text));
	// readable as text on the base (the Messages tab) and the window colour (the Material panel)
	for (const QColor &background : { p.color(QPalette::Base), p.color(QPalette::Window) })
	{
		EXPECT_GE(contrast(red, background), 4.5) << red.name().toStdString() << " on " << background.name().toStdString();
		EXPECT_GE(contrast(amber, background), 4.5) << amber.name().toStdString() << " on " << background.name().toStdString();
	}
	// apart from each other and from the text by lightness, as everyone sees them
	for (int vision = 0; vision < 3; ++vision)
	{
		const auto seen = [vision](const QColor &c) { return vision == 0 ? c : seenAs(c, vision == 1); };
		SCOPED_TRACE(vision == 0 ? "normal vision" : (vision == 1 ? "protanopia" : "deuteranopia"));
		EXPECT_GE(contrast(seen(red), seen(amber)), 1.5);
		EXPECT_GE(contrast(seen(amber), seen(text)), 1.5);
		EXPECT_GE(contrast(seen(red), seen(text)), 1.5);
	}
	// a red and an amber by hue
	EXPECT_TRUE(red.hslHue() <= 10 || red.hslHue() >= 350) << red.hslHue();
	EXPECT_GE(amber.hslHue(), 30);
	EXPECT_LE(amber.hslHue(), 45);
}

} // namespace

TEST(UTSeverityColours, aRedAndAnAmberForTheLightAndTheDarkPalette)
{
	EXPECT_EQ(severityColour(lightTheme(), TSeverity::Error), QColor(0x86, 0x1B, 0x13));
	EXPECT_EQ(severityColour(lightTheme(), TSeverity::Warning), QColor(0x98, 0x5F, 0x16));
	EXPECT_EQ(severityColour(darkTheme(), TSeverity::Error), QColor(0xEB, 0x81, 0x75));
	EXPECT_EQ(severityColour(darkTheme(), TSeverity::Warning), QColor(0xFF, 0xBE, 0x4D));
	checkPalette(lightTheme(), "light");
	checkPalette(darkTheme(), "dark");
	// lightness orders them: on light the text, the red, the amber; on dark the red, the amber, the text
	EXPECT_LT(luminance(severityColour(lightTheme(), TSeverity::Error)), luminance(severityColour(lightTheme(), TSeverity::Warning)));
	EXPECT_LT(luminance(severityColour(darkTheme(), TSeverity::Error)), luminance(severityColour(darkTheme(), TSeverity::Warning)));
	// the panoply preview's palette (Base 48, 48, 48) takes the dark ones
	EXPECT_EQ(severityColour(palette(QColor(64, 64, 64), QColor(48, 48, 48), Qt::white), TSeverity::Warning), QColor(0xFF, 0xBE, 0x4D));
}
