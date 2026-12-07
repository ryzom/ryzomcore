/**
 * \file split_tool_button.cpp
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

#include "widgets/split_tool_button.h"

#include "widgets/qt_compat.h"

#include <QAction>
#include <QActionEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QStylePainter>

namespace NLMTLUI {

CSplitToolButton::CSplitToolButton(QWidget *parent)
    : QToolButton(parent)
{
	setPopupMode(QToolButton::MenuButtonPopup);
}

void CSplitToolButton::setMenuReachable(bool reachable)
{
	if (m_MenuReachable == reachable)
		return;
	m_MenuReachable = reachable;
	applyEnabled();
	update();
}

bool CSplitToolButton::faceDisabled() const
{
	return isEnabled() && defaultAction() && !defaultAction()->isEnabled();
}

QRect CSplitToolButton::menuArrowRect() const
{
	QStyleOptionToolButton option;
	initStyleOption(&option);
	return style()->subControlRect(QStyle::CC_ToolButton, &option, QStyle::SC_ToolButtonMenu, this);
}

void CSplitToolButton::applyEnabled()
{
	const QAction *action = defaultAction();
	if (!action)
		return;
	setEnabled(action->isEnabled() || (m_MenuReachable && menu()));
}

void CSplitToolButton::actionEvent(QActionEvent *event)
{
	// (QToolButton takes the enabled state of its default action at every change of the action)
	QToolButton::actionEvent(event);
	if (event->type() == QEvent::ActionChanged && event->action() == defaultAction())
		applyEnabled();
}

void CSplitToolButton::mousePressEvent(QMouseEvent *event)
{
	// the face of a button whose action is disabled takes no click; the arrow opens the menu
	if (faceDisabled() && !menuArrowRect().contains(eventPos(event)))
	{
		event->accept();
		return;
	}
	QToolButton::mousePressEvent(event);
}

void CSplitToolButton::keyPressEvent(QKeyEvent *event)
{
	// the keys that press a button do nothing on a face that takes no press: it is not drawn pressed either
	if (faceDisabled() && (event->key() == Qt::Key_Space || event->key() == Qt::Key_Select))
	{
		event->ignore();
		return;
	}
	QToolButton::keyPressEvent(event);
}

void CSplitToolButton::keyReleaseEvent(QKeyEvent *event)
{
	if (faceDisabled() && (event->key() == Qt::Key_Space || event->key() == Qt::Key_Select))
	{
		event->ignore();
		return;
	}
	QToolButton::keyReleaseEvent(event);
}

void CSplitToolButton::nextCheckState()
{
	// Every press of the face ends here, whatever made it (the mouse, a key, click(), animateClick(), the press action of
	// the accessible interface), and a QToolButton triggers its default action from here without asking whether the action
	// is enabled. Qt 6 ignores the trigger of an action that setEnabled(false) disabled; Qt 5.15 does not, and neither
	// ignores the one of an action that is disabled otherwise (an action that is not visible)
	if (faceDisabled())
		return;
	QToolButton::nextCheckState();
}

void CSplitToolButton::paintEvent(QPaintEvent *event)
{
	if (!faceDisabled())
	{
		QToolButton::paintEvent(event);
		return;
	}
	QStylePainter painter(this);
	QStyleOptionToolButton option;
	initStyleOption(&option);
	const QRect arrow = style()->subControlRect(QStyle::CC_ToolButton, &option, QStyle::SC_ToolButtonMenu, this);
	// the face as that of a disabled button
	QStyleOptionToolButton face = option;
	face.state &= ~(QStyle::State_Enabled | QStyle::State_MouseOver | QStyle::State_Sunken | QStyle::State_Raised | QStyle::State_HasFocus);
	face.activeSubControls = QStyle::SC_None;
	painter.save();
	painter.setClipRegion(QRegion(rect()) - QRegion(arrow));
	painter.drawComplexControl(QStyle::CC_ToolButton, face);
	painter.restore();
	// the arrow as it is
	QStyleOptionToolButton menuPart = option;
	menuPart.activeSubControls &= ~QStyle::SubControls(QStyle::SC_ToolButton);
	painter.setClipRect(arrow);
	painter.drawComplexControl(QStyle::CC_ToolButton, menuPart);
}

} // namespace NLMTLUI
