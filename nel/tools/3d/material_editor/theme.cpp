/**
 * \file theme.cpp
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

#include "theme.h"

#include <QApplication>
#include <QGuiApplication>
#include <QPalette>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

void applyStyle()
{
	// Fusion draws the same frames on every platform, where the Windows 11 style leaves text edits
	// without edges; QT_STYLE_OVERRIDE still wins. Qt 6.12 or later: the Fusion of older versions
	// drops one pixel lines at a fractional display scale.
	if (qEnvironmentVariableIsEmpty("QT_STYLE_OVERRIDE"))
		QApplication::setStyle(QStyleFactory::create("Fusion"));
}

namespace {

TTheme s_Theme = ThemeSystem;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
bool s_SettingScheme = false;
#endif

/// Whether the System theme is the style's own palette, not the one of the platform. On Windows in
/// dark mode the platform gives check boxes and radio buttons palettes of their own, with the accent
/// colour as their base, and Fusion fills an unchecked box with the base. Those palettes stay in use
/// until the application is given a palette.
bool systemThemeIsStylePalette()
{
#ifdef Q_OS_WIN
	return QApplication::style()->inherits("QFusionStyle");
#else
	return false;
#endif
}

} // namespace

void applyTheme(TTheme theme)
{
	// The palette makes the theme, so it works without a platform theme (the offscreen platform, a
	// bare Linux session). The colour scheme hint goes along where Qt has it, which also switches
	// the Windows title bar; it is set before the palette, because the style's palette follows it.
	static const QPalette s_PlatformPalette = QApplication::palette();
	s_Theme = theme;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
	Qt::ColorScheme scheme = Qt::ColorScheme::Unknown;
	if (theme == ThemeLight)
		scheme = Qt::ColorScheme::Light;
	else if (theme == ThemeDark)
		scheme = Qt::ColorScheme::Dark;
	s_SettingScheme = true;
	QGuiApplication::styleHints()->setColorScheme(scheme);
	s_SettingScheme = false;
#endif
	QPalette palette = s_PlatformPalette;
	if (theme == ThemeLight)
	{
		// the light Fusion palette by hand: the style's own follows the platform's colour scheme, so
		// on a system in dark mode it would be dark as well
		palette = QPalette(QColor(239, 239, 239));
		palette.setColor(QPalette::WindowText, Qt::black);
		palette.setColor(QPalette::Base, Qt::white);
		palette.setColor(QPalette::AlternateBase, QColor(247, 247, 247));
		palette.setColor(QPalette::ToolTipBase, QColor(255, 255, 220));
		palette.setColor(QPalette::ToolTipText, Qt::black);
		palette.setColor(QPalette::Text, Qt::black);
		palette.setColor(QPalette::ButtonText, Qt::black);
		palette.setColor(QPalette::BrightText, Qt::white);
		palette.setColor(QPalette::Link, QColor(0, 0, 255));
		palette.setColor(QPalette::Highlight, QColor(48, 140, 198));
		palette.setColor(QPalette::HighlightedText, Qt::white);
		palette.setColor(QPalette::PlaceholderText, QColor(128, 128, 128));
		palette.setColor(QPalette::Disabled, QPalette::Text, QColor(190, 190, 190));
		palette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(190, 190, 190));
		palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(190, 190, 190));
	}
	else if (theme == ThemeDark)
	{
		// the usual dark Fusion palette; the shades of the frames and buttons follow from the window colour
		palette = QPalette(QColor(53, 53, 53));
		palette.setColor(QPalette::WindowText, Qt::white);
		palette.setColor(QPalette::Base, QColor(35, 35, 35));
		palette.setColor(QPalette::AlternateBase, QColor(53, 53, 53));
		palette.setColor(QPalette::ToolTipBase, QColor(25, 25, 25));
		palette.setColor(QPalette::ToolTipText, Qt::white);
		palette.setColor(QPalette::Text, Qt::white);
		palette.setColor(QPalette::ButtonText, Qt::white);
		palette.setColor(QPalette::BrightText, Qt::red);
		palette.setColor(QPalette::Link, QColor(42, 130, 218));
		palette.setColor(QPalette::Highlight, QColor(42, 130, 218));
		palette.setColor(QPalette::HighlightedText, Qt::white);
		palette.setColor(QPalette::PlaceholderText, QColor(140, 140, 140));
		palette.setColor(QPalette::Disabled, QPalette::Text, QColor(127, 127, 127));
		palette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(127, 127, 127));
		palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(127, 127, 127));
		palette.setColor(QPalette::Disabled, QPalette::HighlightedText, QColor(127, 127, 127));
	}
	else if (systemThemeIsStylePalette())
	{
		// the style's palette for the colour scheme of the system
		palette = QApplication::style()->standardPalette();
	}
	QApplication::setPalette(palette);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
	// The style's palette is set again when the system changes its colour scheme while the tool runs;
	// the palette of the platform follows by itself.
	static bool s_Following = false;
	if (!s_Following)
	{
		s_Following = true;
		QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, qApp, [](Qt::ColorScheme) {
			if (s_Theme == ThemeSystem && !s_SettingScheme && systemThemeIsStylePalette())
				QApplication::setPalette(QApplication::style()->standardPalette());
		});
	}
#endif
}
