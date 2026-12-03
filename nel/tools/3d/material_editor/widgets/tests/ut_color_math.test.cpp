/**
 * \file ut_color_math.test.cpp
 * \brief Tests of the colour maths of the colour selector: known values and round trips.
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

#include <algorithm>
#include <cstdlib>

#include "widgets/color_math.h"

using namespace NLMTLUI::ColorMath;

namespace {

SRgb rgb(int r, int g, int b)
{
	SRgb result;
	result.R = r;
	result.G = g;
	result.B = b;
	return result;
}

SHsv hsv(int h, int s, int v)
{
	SHsv result;
	result.H = h;
	result.S = s;
	result.V = v;
	return result;
}

SHbw hbw(int h, int b, int w)
{
	SHbw result;
	result.H = h;
	result.B = b;
	result.W = w;
	return result;
}

int largestDifference(const SRgb &a, const SRgb &b)
{
	return std::max(std::abs(a.R - b.R), std::max(std::abs(a.G - b.G), std::abs(a.B - b.B)));
}

} // namespace

TEST(CUTMtlColorMath, clampLimitsToTheByteRange)
{
	EXPECT_EQ(0, clamp255(-5));
	EXPECT_EQ(0, clamp255(0));
	EXPECT_EQ(200, clamp255(200));
	EXPECT_EQ(255, clamp255(255));
	EXPECT_EQ(255, clamp255(1000));
}

TEST(CUTMtlColorMath, hsvOfThePrimaryAndSecondaryColours)
{
	EXPECT_TRUE(rgbToHsv(rgb(255, 0, 0)) == hsv(0, 255, 255));
	EXPECT_TRUE(rgbToHsv(rgb(0, 255, 0)) == hsv(85, 255, 255));
	EXPECT_TRUE(rgbToHsv(rgb(0, 0, 255)) == hsv(170, 255, 255));
	// the secondary hues are on the half: 42.5 and 127.5 round up, 212.5 too
	EXPECT_EQ(43, rgbToHsv(rgb(255, 255, 0)).H);
	EXPECT_EQ(128, rgbToHsv(rgb(0, 255, 255)).H);
	EXPECT_EQ(213, rgbToHsv(rgb(255, 0, 255)).H);
}

TEST(CUTMtlColorMath, hsvToRgbOfKnownColours)
{
	EXPECT_TRUE(hsvToRgb(hsv(0, 255, 255)) == rgb(255, 0, 0));
	EXPECT_TRUE(hsvToRgb(hsv(85, 255, 255)) == rgb(0, 255, 0));
	EXPECT_TRUE(hsvToRgb(hsv(170, 255, 255)) == rgb(0, 0, 255));
	EXPECT_TRUE(hsvToRgb(hsv(255, 255, 255)) == rgb(255, 0, 0)) << "255 is the red of 0 again";
	EXPECT_TRUE(hsvToRgb(hsv(123, 0, 77)) == rgb(77, 77, 77)) << "no saturation is a grey whatever the hue";
	EXPECT_TRUE(hsvToRgb(hsv(123, 200, 0)) == rgb(0, 0, 0)) << "no value is black";
	EXPECT_TRUE(hsvToRgb(hsv(0, 128, 255)) == rgb(255, 127, 127));
}

TEST(CUTMtlColorMath, hsvOfGreyReturnsTheHueHint)
{
	EXPECT_EQ(0, rgbToHsv(rgb(90, 90, 90)).H);
	EXPECT_EQ(77, rgbToHsv(rgb(90, 90, 90), 77).H);
	EXPECT_EQ(0, rgbToHsv(rgb(90, 90, 90), 77).S);
	EXPECT_EQ(90, rgbToHsv(rgb(90, 90, 90), 77).V);
	EXPECT_EQ(77, rgbToHsv(rgb(0, 0, 0), 77).H);
	// a coloured value ignores the hint
	EXPECT_EQ(0, rgbToHsv(rgb(255, 0, 0), 77).H);
}

TEST(CUTMtlColorMath, greysRoundTripExactly)
{
	for (int value = 0; value < 256; ++value)
	{
		const SRgb grey = rgb(value, value, value);
		EXPECT_TRUE(hsvToRgb(rgbToHsv(grey)) == grey) << value;
		EXPECT_TRUE(hbwToRgb(rgbToHbw(grey)) == grey) << value;
	}
}

TEST(CUTMtlColorMath, rgbHsvRgbStaysWithinTheQuantisation)
{
	// hue and saturation are 8 bit: a colour comes back within a few levels, never exactly for every colour
	int worst = 0;
	for (int r = 0; r < 256; r += 5)
		for (int g = 0; g < 256; g += 5)
			for (int b = 0; b < 256; b += 5)
			{
				const SRgb source = rgb(r, g, b);
				worst = std::max(worst, largestDifference(source, hsvToRgb(rgbToHsv(source))));
			}
	EXPECT_LE(worst, 3);
}

TEST(CUTMtlColorMath, hbwOfKnownColours)
{
	EXPECT_TRUE(rgbToHbw(rgb(255, 0, 0)) == hbw(0, 0, 0));
	EXPECT_TRUE(rgbToHbw(rgb(255, 255, 255)) == hbw(0, 0, 255));
	EXPECT_TRUE(rgbToHbw(rgb(0, 0, 0)) == hbw(0, 255, 0));
	EXPECT_TRUE(rgbToHbw(rgb(200, 100, 50)) == hbw(rgbToHsv(rgb(200, 100, 50)).H, 55, 50));
	EXPECT_EQ(33, rgbToHbw(rgb(0, 0, 0), 33).H);
}

TEST(CUTMtlColorMath, hbwToRgbOfKnownColours)
{
	EXPECT_TRUE(hbwToRgb(hbw(0, 0, 0)) == rgb(255, 0, 0));
	EXPECT_TRUE(hbwToRgb(hbw(85, 0, 0)) == rgb(0, 255, 0));
	EXPECT_TRUE(hbwToRgb(hbw(170, 0, 0)) == rgb(0, 0, 255));
	EXPECT_TRUE(hbwToRgb(hbw(100, 0, 255)) == rgb(255, 255, 255));
	EXPECT_TRUE(hbwToRgb(hbw(100, 255, 0)) == rgb(0, 0, 0));
	EXPECT_TRUE(hbwToRgb(hbw(0, 0, 128)) == rgb(255, 128, 128)) << "half white on red";
	EXPECT_TRUE(hbwToRgb(hbw(0, 128, 0)) == rgb(127, 0, 0)) << "half black on red";
	EXPECT_TRUE(hbwToRgb(hbw(0, 128, 128)) == rgb(128, 128, 128)) << "equal white and black are a grey";
	// white and black above 1 together are scaled down to a grey: 200 and 200 weigh the same as 128 and 128
	EXPECT_TRUE(hbwToRgb(hbw(0, 200, 200)) == rgb(128, 128, 128));
	// unequal ones keep their ratio: 255 white and 85 black are three quarters white
	EXPECT_TRUE(hbwToRgb(hbw(0, 85, 255)) == rgb(191, 191, 191));
}

TEST(CUTMtlColorMath, pureHueIsTheFullColour)
{
	EXPECT_TRUE(pureHue(0) == rgb(255, 0, 0));
	EXPECT_TRUE(pureHue(85) == rgb(0, 255, 0));
	EXPECT_TRUE(pureHue(170) == rgb(0, 0, 255));
	EXPECT_TRUE(pureHue(255) == rgb(255, 0, 0));
}

TEST(CUTMtlColorMath, rgbHbwRgbStaysWithinTheHueQuantisation)
{
	// blackness and whiteness are exact; only the hue is quantised, and it moves the middle channel: a hue step is
	// 360 / 255 degrees, which is up to 3 levels of a channel that spans the whole range
	int worst = 0;
	for (int r = 0; r < 256; r += 5)
		for (int g = 0; g < 256; g += 5)
			for (int b = 0; b < 256; b += 5)
			{
				const SRgb source = rgb(r, g, b);
				worst = std::max(worst, largestDifference(source, hbwToRgb(rgbToHbw(source))));
			}
	EXPECT_LE(worst, 3);
}

TEST(CUTMtlColorMath, modelKeepsTheHueOfAGrey)
{
	CColorModel model;
	model.setHsv(hsv(100, 200, 180));
	EXPECT_EQ(100, model.hsv().H);

	// the user lowers the saturation to nothing: the colour is a grey and the hue stays where it was
	model.setHsv(hsv(100, 0, 180));
	EXPECT_TRUE(model.rgb() == rgb(180, 180, 180));
	EXPECT_EQ(100, model.hsv().H);
	EXPECT_EQ(100, model.hbw().H);

	// an RGB edit that leaves a grey keeps the hue too
	model.setRgb(rgb(120, 120, 120));
	EXPECT_EQ(100, model.hsv().H);
	EXPECT_EQ(100, model.hbw().H);

	// and when saturation returns it is the same hue
	model.setHsv(hsv(model.hsv().H, 255, model.hsv().V));
	EXPECT_EQ(100, model.hsv().H);
}

TEST(CUTMtlColorMath, modelKeepsTheSaturationOfBlack)
{
	CColorModel model;
	model.setHsv(hsv(40, 180, 200));
	model.setHsv(hsv(40, 180, 0));
	EXPECT_TRUE(model.rgb() == rgb(0, 0, 0));
	EXPECT_EQ(180, model.hsv().S);

	model.setRgb(rgb(0, 0, 0));
	EXPECT_EQ(180, model.hsv().S) << "black has no saturation of its own";
	EXPECT_EQ(40, model.hsv().H);
}

TEST(CUTMtlColorMath, modelViewsAgreeAfterEveryEdit)
{
	CColorModel model;

	model.setRgb(rgb(200, 100, 50));
	EXPECT_TRUE(model.rgb() == rgb(200, 100, 50));
	EXPECT_LE(largestDifference(model.rgb(), hsvToRgb(model.hsv())), 3);
	EXPECT_LE(largestDifference(model.rgb(), hbwToRgb(model.hbw())), 3);
	EXPECT_EQ(model.hsv().H, model.hbw().H);

	model.setHsv(hsv(30, 128, 220));
	EXPECT_TRUE(model.rgb() == hsvToRgb(hsv(30, 128, 220)));
	EXPECT_EQ(30, model.hsv().H);
	EXPECT_EQ(30, model.hbw().H);
	EXPECT_LE(largestDifference(model.rgb(), hbwToRgb(model.hbw())), 3);

	model.setHbw(hbw(200, 40, 60));
	EXPECT_TRUE(model.rgb() == hbwToRgb(hbw(200, 40, 60)));
	EXPECT_EQ(200, model.hbw().H);
	EXPECT_EQ(40, model.hbw().B) << "what the user set in the model he edits stays";
	EXPECT_EQ(60, model.hbw().W);
	EXPECT_EQ(200, model.hsv().H);
	EXPECT_LE(largestDifference(model.rgb(), hsvToRgb(model.hsv())), 3);

	model.setRgbChannel(1, 255);
	EXPECT_EQ(255, model.rgb().G);
	model.setHsvComponent(2, 0);
	EXPECT_TRUE(model.rgb() == rgb(0, 0, 0));
}

TEST(CUTMtlColorMath, modelClampsItsInput)
{
	CColorModel model;
	model.setRgb(rgb(-5, 300, 128));
	EXPECT_TRUE(model.rgb() == rgb(0, 255, 128));
	model.setHsv(hsv(-1, 999, 7));
	EXPECT_EQ(0, model.hsv().H);
	EXPECT_EQ(255, model.hsv().S);
	model.setHbw(hbw(256, -3, 400));
	EXPECT_EQ(255, model.hbw().H);
	EXPECT_EQ(0, model.hbw().B);
	EXPECT_EQ(255, model.hbw().W);
}
