/**
 * \file theme.h
 * \brief The light, dark and system palettes of the Fusion style, as in the service dashboard.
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

#ifndef NL_MATERIAL_EDITOR_THEME_H
#define NL_MATERIAL_EDITOR_THEME_H

enum TTheme
{
	ThemeSystem = 0,
	ThemeLight,
	ThemeDark
};

/// The Fusion style, unless QT_STYLE_OVERRIDE names another; call once after QApplication exists.
void applyStyle();

/// Sets the palette of the theme on the application. The System theme is the palette of the platform
/// as the application had it on the first call; on Windows with the Fusion style it is the style's own
/// palette for the colour scheme of the system, which follows a change of that scheme (Qt 6.5 or later).
void applyTheme(TTheme theme);

#endif // NL_MATERIAL_EDITOR_THEME_H
