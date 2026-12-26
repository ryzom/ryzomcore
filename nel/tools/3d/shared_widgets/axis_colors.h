/**
 * \file axis_colors.h
 * \brief The colors of the axes X, Y and Z in the views of the tools
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#ifndef NLQT_AXIS_COLORS_H
#define NLQT_AXIS_COLORS_H

#include <nel/misc/types_nl.h>
#include <nel/misc/rgba.h>

/// The axes X, Y and Z in red, green and blue, as the modelling programs draw them: the gizmo of the Zone Painter, the
/// navigation axes of the material editor's view and the axes on an instance there. (No Qt in this header: the painter has none.)
static const NLMISC::CRGBA AxisColors[3] = { NLMISC::CRGBA(255, 70, 70), NLMISC::CRGBA(70, 230, 70), NLMISC::CRGBA(90, 140, 255) };

#endif /* #ifndef NLQT_AXIS_COLORS_H */

/* end of file */
