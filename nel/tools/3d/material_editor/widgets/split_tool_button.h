/**
 * \file split_tool_button.h
 * \brief A tool button with an action on its face and a menu under its arrow, whose arrow stays usable while the action is disabled.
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

#ifndef MTLED_SPLIT_TOOL_BUTTON_H
#define MTLED_SPLIT_TOOL_BUTTON_H

#include <QToolButton>

namespace NLMTLUI {

/// A tool button with its default action on its face and a menu under its arrow (QToolButton::MenuButtonPopup). A
/// QToolButton is disabled with its default action, and then the menu under its arrow cannot be opened either,
/// although the menu may hold the very check that makes the action available again. With setMenuReachable(true) the
/// button stays enabled while its action is disabled: the face is drawn as that of a disabled button and takes no
/// press of any kind (a click, the Space key, click() and animateClick(), the press action of the accessible interface),
/// the arrow opens the menu.
class CSplitToolButton : public QToolButton
{
public:
	explicit CSplitToolButton(QWidget *parent = nullptr);

	/// Whether the menu can be opened while the default action is disabled. False by default: the button is disabled
	/// with its action, as a QToolButton is.
	void setMenuReachable(bool reachable);
	bool menuReachable() const { return m_MenuReachable; }
	/// The default action is disabled while the button is enabled for its menu: the face takes no press.
	bool faceDisabled() const;
	/// The part of the button that opens the menu (the arrow), in the coordinates of the button.
	QRect menuArrowRect() const;

protected:
	void actionEvent(QActionEvent *event) override;
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void keyReleaseEvent(QKeyEvent *event) override;
	void nextCheckState() override;

private:
	void applyEnabled();

	bool m_MenuReachable = false;
};

} // namespace NLMTLUI

#endif // MTLED_SPLIT_TOOL_BUTTON_H
