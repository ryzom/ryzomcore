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

class QColor;
class QPalette;

enum TTheme
{
	ThemeSystem = 0,
	ThemeLight,
	ThemeDark
};

/// The Fusion style, unless QT_STYLE_OVERRIDE names another; call once after QApplication exists.
void applyStyle();

/// Sets the palette of the theme on the application. The system palette is the one the application
/// had on the first call.
void applyTheme(TTheme theme);

/// How serious a message is, for its colour.
enum TMessageTone
{
	ToneInformation,
	ToneWarning,
	ToneError
};

/// The colour of a message of a tone on a palette, the one set of the window: the colours of the lines of the log of those
/// levels (NLQT::logTypeColor, the tools' console, as servdash's console derives them for a light and a dark palette).
QColor messageColour(const QPalette &palette, TMessageTone tone);

#endif // NL_MATERIAL_EDITOR_THEME_H
