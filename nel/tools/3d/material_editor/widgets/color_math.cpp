/**
 * \file color_math.cpp
 * \brief The colour maths of the colour selector as pure functions: RGB, HSV in 0..255 and hue / blackness / whiteness.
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

#include "widgets/color_math.h"

#include <algorithm>
#include <cmath>

namespace NLMTLUI {
namespace ColorMath {

namespace {

int roundTo255(double unit)
{
	return clamp255(int(std::floor(unit * 255.0 + 0.5)));
}

/// The colour of hue h at saturation s and value v, all as fractions
void hsvToUnit(int hue, double s, double v, double &r, double &g, double &b)
{
	const double sector = clamp255(hue) * 6.0 / 255.0;
	const int index = int(std::floor(sector)) % 6;
	const double f = sector - std::floor(sector);
	const double p = v * (1.0 - s);
	const double q = v * (1.0 - s * f);
	const double t = v * (1.0 - s * (1.0 - f));
	switch (index)
	{
	case 0:
		r = v;
		g = t;
		b = p;
		break;
	case 1:
		r = q;
		g = v;
		b = p;
		break;
	case 2:
		r = p;
		g = v;
		b = t;
		break;
	case 3:
		r = p;
		g = q;
		b = v;
		break;
	case 4:
		r = t;
		g = p;
		b = v;
		break;
	default:
		r = v;
		g = p;
		b = q;
		break;
	}
}

} // namespace

int clamp255(int value)
{
	return std::max(0, std::min(255, value));
}

SHsv rgbToHsv(const SRgb &rgb, int hueHint)
{
	const int r = clamp255(rgb.R);
	const int g = clamp255(rgb.G);
	const int b = clamp255(rgb.B);
	const int high = std::max(r, std::max(g, b));
	const int low = std::min(r, std::min(g, b));
	const int delta = high - low;

	SHsv hsv;
	hsv.V = high;
	hsv.S = high == 0 ? 0 : int(std::floor(delta * 255.0 / high + 0.5));
	if (delta == 0)
	{
		hsv.H = clamp255(hueHint);
		return hsv;
	}

	double sector; // 0 .. 6
	if (high == r)
		sector = double(g - b) / delta;
	else if (high == g)
		sector = 2.0 + double(b - r) / delta;
	else
		sector = 4.0 + double(r - g) / delta;
	if (sector < 0.0)
		sector += 6.0;
	hsv.H = int(std::floor(sector * 255.0 / 6.0 + 0.5));
	if (hsv.H >= 255)
		hsv.H = 0; // 255 is the red of 0 again
	return hsv;
}

SRgb hsvToRgb(const SHsv &hsv)
{
	double r, g, b;
	hsvToUnit(hsv.H, clamp255(hsv.S) / 255.0, clamp255(hsv.V) / 255.0, r, g, b);
	SRgb rgb;
	rgb.R = roundTo255(r);
	rgb.G = roundTo255(g);
	rgb.B = roundTo255(b);
	return rgb;
}

SRgb pureHue(int hue)
{
	SHsv hsv;
	hsv.H = hue;
	hsv.S = 255;
	hsv.V = 255;
	return hsvToRgb(hsv);
}

SHbw rgbToHbw(const SRgb &rgb, int hueHint)
{
	SHbw hbw;
	hbw.H = rgbToHsv(rgb, hueHint).H;
	hbw.B = 255 - std::max(clamp255(rgb.R), std::max(clamp255(rgb.G), clamp255(rgb.B)));
	hbw.W = std::min(clamp255(rgb.R), std::min(clamp255(rgb.G), clamp255(rgb.B)));
	return hbw;
}

SRgb hbwToRgb(const SHbw &hbw)
{
	double w = clamp255(hbw.W) / 255.0;
	double b = clamp255(hbw.B) / 255.0;
	if (w + b > 1.0)
	{
		const double sum = w + b;
		w /= sum;
		b /= sum;
	}
	double pure[3];
	hsvToUnit(hbw.H, 1.0, 1.0, pure[0], pure[1], pure[2]);
	const double scale = 1.0 - w - b;
	SRgb rgb;
	rgb.R = roundTo255(pure[0] * scale + w);
	rgb.G = roundTo255(pure[1] * scale + w);
	rgb.B = roundTo255(pure[2] * scale + w);
	return rgb;
}

void CColorModel::setRgb(const SRgb &rgb)
{
	m_Rgb.R = clamp255(rgb.R);
	m_Rgb.G = clamp255(rgb.G);
	m_Rgb.B = clamp255(rgb.B);

	const SHsv previous = m_Hsv;
	m_Hsv = rgbToHsv(m_Rgb, previous.H);
	if (m_Hsv.V == 0)
		m_Hsv.S = previous.S; // black has no saturation: keep the last one for when the value rises again
	m_Hbw = rgbToHbw(m_Rgb, m_Hsv.H);
}

void CColorModel::setHsv(const SHsv &hsv)
{
	m_Hsv.H = clamp255(hsv.H);
	m_Hsv.S = clamp255(hsv.S);
	m_Hsv.V = clamp255(hsv.V);
	m_Rgb = hsvToRgb(m_Hsv);
	m_Hbw = rgbToHbw(m_Rgb, m_Hsv.H);
	m_Hbw.H = m_Hsv.H;
}

void CColorModel::setHbw(const SHbw &hbw)
{
	m_Hbw.H = clamp255(hbw.H);
	m_Hbw.B = clamp255(hbw.B);
	m_Hbw.W = clamp255(hbw.W);
	m_Rgb = hbwToRgb(m_Hbw);

	const SHsv previous = m_Hsv;
	m_Hsv = rgbToHsv(m_Rgb, m_Hbw.H);
	m_Hsv.H = m_Hbw.H;
	if (m_Hsv.V == 0)
		m_Hsv.S = previous.S;
}

void CColorModel::setRgbChannel(int channel, int value)
{
	SRgb rgb = m_Rgb;
	if (channel == 0)
		rgb.R = value;
	else if (channel == 1)
		rgb.G = value;
	else
		rgb.B = value;
	setRgb(rgb);
}

void CColorModel::setHsvComponent(int component, int value)
{
	SHsv hsv = m_Hsv;
	if (component == 0)
		hsv.H = value;
	else if (component == 1)
		hsv.S = value;
	else
		hsv.V = value;
	setHsv(hsv);
}

} // namespace ColorMath
} // namespace NLMTLUI
