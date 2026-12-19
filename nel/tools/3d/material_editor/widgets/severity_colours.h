/**
 * \file severity_colours.h
 * \brief The colours of the editor's own severities (an error, a warning, a note of a load, a material or an export), for a light
 * and a dark palette: the window has one red and one amber for them.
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

#ifndef MTLED_SEVERITY_COLOURS_H
#define MTLED_SEVERITY_COLOURS_H

#include <QColor>
#include <QPalette>

namespace NLMTLUI {

/// A severity of the editor. None is a level of NeL's log: none is fatal, and the editor writes its errors and its warnings
/// into NeL's log at the warning level (the Console tab colours NeL's levels with the log's own colours).
enum class TSeverity
{
	Note,
	Warning,
	Error
};

/**
 * The colour of a severity on a palette (light or dark by its base): errors red, warnings amber, notes in the text colour. As text
 * each reads at 4.5:1 or more on the base and the window colour of the editor's themes. Lightness parts them as well as hue, so
 * that a reader who does not tell red from green still tells them apart: on a light palette the text is the darkest, then the
 * red, then the amber; on a dark one the red is the darkest, then the amber, then the text.
 */
QColor severityColour(const QPalette &palette, TSeverity severity);

} // namespace NLMTLUI

#endif // MTLED_SEVERITY_COLOURS_H
