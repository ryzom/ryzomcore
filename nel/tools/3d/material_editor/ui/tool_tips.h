/**
 * \file tool_tips.h
 * \brief The tooltips of the window, wrapped where their text is longer than a line.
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

#ifndef NL_MATERIAL_EDITOR_TOOL_TIPS_H
#define NL_MATERIAL_EDITOR_TOOL_TIPS_H

#include <QObject>
#include <QString>

/// The text to give QToolTip::showText for a tooltip: a plain text with a line longer than ToolTipLine characters as rich
/// text, which Qt wraps (it shows a plain text on lines as wide as the screen); another text as it is.
QString wrappedToolTip(const QString &text);
/// The characters of a line a plain tooltip is shown with as it is.
const int ToolTipLine = 90;

/**
 * Shows the long tooltips of the application wrapped (wrappedToolTip): those of the widgets, of the entries of a menu, of
 * the tabs of a tab bar and of the rows of a list or a tree. The tooltips themselves stay the plain texts they were given,
 * which is what the control endpoint reads. A short tooltip, and one that a widget shows by itself, are Qt's as before.
 */
class CToolTipWrapper : public QObject
{
	Q_OBJECT

public:
	/// Installed on the application, once.
	static void install();

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	explicit CToolTipWrapper(QObject *parent);
};

#endif // NL_MATERIAL_EDITOR_TOOL_TIPS_H
