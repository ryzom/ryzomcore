/**
 * \file paint_util.h
 * \brief Drawing helpers of the legacy look that several widgets share.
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

#ifndef MTLED_PAINT_UTIL_H
#define MTLED_PAINT_UTIL_H

#include <QPainter>
#include <QPalette>
#include <QRect>

namespace NLMTLUI {

/// A one pixel sunken frame around the rectangle (outside of it): the shadow line along the top and the left, the
/// highlight line along the bottom and the right
inline void drawSunkenFrame(QPainter &painter, const QRect &inner, const QPalette &palette)
{
	const QRect frame = inner.adjusted(-1, -1, 1, 1);
	painter.setPen(palette.color(QPalette::Mid));
	painter.drawLine(frame.topLeft(), frame.topRight());
	painter.drawLine(frame.topLeft(), frame.bottomLeft());
	painter.setPen(palette.color(QPalette::Light));
	painter.drawLine(frame.bottomLeft(), frame.bottomRight());
	painter.drawLine(frame.topRight(), frame.bottomRight());
}

} // namespace NLMTLUI

#endif // MTLED_PAINT_UTIL_H
