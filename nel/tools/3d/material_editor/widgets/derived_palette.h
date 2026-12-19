/**
 * \file derived_palette.h
 * \brief Colours of a widget's own that are made from the palette it inherits, and made again when that palette changes.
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

#ifndef MTLED_DERIVED_PALETTE_H
#define MTLED_DERIVED_PALETTE_H

#include <QPalette>

#include <functional>

class QWidget;

namespace NLMTLUI {

/// What makes the colours of a widget's own: `inherited` is the palette of the application as it is now, `own` takes the
/// colours (only the ones set are the widget's own: the others stay the inherited ones).
typedef std::function<void(const QPalette &inherited, QPalette &own)> TDerivePalette;

/// Gives a widget colours of its own made from the palette of the application (a shade of its window colour, a mark in
/// the colour of a severity), and makes them again whenever that palette changes: a colour worked out once, where the
/// widget is made, stays the one of the theme of that moment when another theme is chosen. A second call for a widget
/// replaces what the first one gave it; an empty function takes the widget's own colours away.
void setDerivedPalette(QWidget *widget, const TDerivePalette &derive);

} // namespace NLMTLUI

#endif // MTLED_DERIVED_PALETTE_H
