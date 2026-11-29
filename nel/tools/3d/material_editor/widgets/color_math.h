/**
 * \file color_math.h
 * \brief The colour maths of the colour selector as pure functions: RGB, HSV in 0..255 and hue / blackness / whiteness.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
 *
 * Every component is an integer from 0 to 255, as the legacy colour selector shows them.
 *
 *  - Hue runs over the whole range: 0 is red, 85 green, 170 blue, and 255 is the red of 0 again (it is the end of a
 *    hue strip). The angle of a hue is H * 360 / 255, so the primary colours are exact.
 *  - HSV is the usual model: V is the largest of R, G, B; S is (V - smallest) / V.
 *  - HBW (hue, blackness, whiteness) is the model of the field of the selector. The colour is the pure colour of the
 *    hue, mixed with white by W and with black by B: RGB = pure * (1 - w - b) + w, with w = W / 255 and
 *    b = B / 255; when w + b exceeds 1 both are scaled down to sum to 1 (a grey). From an RGB triple the inverse is
 *    exact: B = 255 - largest, W = smallest.
 *
 * A grey has no hue, and black has no saturation. The conversions take the previous hue as a hint and return it for
 * such colours, and CColorModel keeps the hue and saturation of the last edit, so the cross hair and the sliders
 * do not jump to zero when a colour passes through grey or black.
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

#ifndef MTLED_COLOR_MATH_H
#define MTLED_COLOR_MATH_H

namespace NLMTLUI {
namespace ColorMath {

struct SRgb
{
	int R = 0;
	int G = 0;
	int B = 0;
};

struct SHsv
{
	int H = 0;
	int S = 0;
	int V = 0;
};

/// Hue, blackness, whiteness
struct SHbw
{
	int H = 0;
	int B = 0;
	int W = 0;
};

inline bool operator==(const SRgb &a, const SRgb &b) { return a.R == b.R && a.G == b.G && a.B == b.B; }
inline bool operator!=(const SRgb &a, const SRgb &b) { return !(a == b); }
inline bool operator==(const SHsv &a, const SHsv &b) { return a.H == b.H && a.S == b.S && a.V == b.V; }
inline bool operator==(const SHbw &a, const SHbw &b) { return a.H == b.H && a.B == b.B && a.W == b.W; }

/// \return the value limited to 0..255
int clamp255(int value);

/// \param hueHint the hue returned for a colour that has none (a grey)
SHsv rgbToHsv(const SRgb &rgb, int hueHint = 0);
SRgb hsvToRgb(const SHsv &hsv);

/// \param hueHint the hue returned for a colour that has none (a grey)
SHbw rgbToHbw(const SRgb &rgb, int hueHint = 0);
SRgb hbwToRgb(const SHbw &hbw);

/// The colour of a pure hue (full saturation and value) as RGB
SRgb pureHue(int hue);

/// The three views of one colour, kept consistent whichever of them the user edits. The model keeps what the user
/// last set in the model he edited (a hue he dragged to stays that hue when the colour becomes grey), and derives the
/// other models from the RGB colour.
class CColorModel
{
public:
	CColorModel() = default;

	SRgb rgb() const { return m_Rgb; }
	SHsv hsv() const { return m_Hsv; }
	SHbw hbw() const { return m_Hbw; }

	/// A colour from outside (a swatch, Reset): hue and saturation stay what they were where the colour has none
	void setRgb(const SRgb &rgb);
	void setHsv(const SHsv &hsv);
	void setHbw(const SHbw &hbw);

	/// One channel of the RGB model: 0 red, 1 green, 2 blue
	void setRgbChannel(int channel, int value);
	/// One component of the HSV model: 0 hue, 1 saturation, 2 value
	void setHsvComponent(int component, int value);

private:
	SRgb m_Rgb;
	SHsv m_Hsv;
	SHbw m_Hbw;
};

} // namespace ColorMath
} // namespace NLMTLUI

#endif // MTLED_COLOR_MATH_H
