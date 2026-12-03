/**
 * \file severity_colours.cpp
 * \brief The colours of the editor's own severities.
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

namespace NLMTLUI {

QColor severityColour(const QPalette &palette, TSeverity severity)
{
	// light palette (white base, window #EFEFEF): red #861B13 8.4:1 on the window, amber #985F16 4.6:1; dark palette (base #232323,
	// window #353535): red #EB8175 4.6:1 on the window, amber #FFBE4D 7.4:1. Red against amber 1.83, 2.03, 1.73:1 on light and
	// 1.60, 1.71, 1.55:1 on dark (normal vision, protanopia, deuteranopia), each also apart from the text colour
	const bool dark = palette.color(QPalette::Base).lightness() < 128;
	switch (severity)
	{
	case TSeverity::Error: return dark ? QColor(0xEB, 0x81, 0x75) : QColor(0x86, 0x1B, 0x13);
	case TSeverity::Warning: return dark ? QColor(0xFF, 0xBE, 0x4D) : QColor(0x98, 0x5F, 0x16);
	default: return palette.color(QPalette::Text);
	}
}

} // namespace NLMTLUI
