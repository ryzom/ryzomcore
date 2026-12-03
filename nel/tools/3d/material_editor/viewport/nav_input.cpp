/**
 * \file nav_input.cpp
 * \brief Qt mouse, wheel and key input turned into the events of NL3D::CNavMouseListener, with the
 * Zone Painter's bindings.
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

#include "viewport/nav_input.h"

#include <nel/misc/events.h>

#include <nel/3d/nav_mouse_listener.h>

#include <cstdlib>

namespace {

uint32 modifierMask(Qt::KeyboardModifiers modifiers)
{
	uint32 mask = 0;
	if (modifiers & Qt::ControlModifier)
		mask |= NLMISC::ctrlButton;
	if (modifiers & Qt::ShiftModifier)
		mask |= NLMISC::shiftButton;
	if (modifiers & Qt::AltModifier)
		mask |= NLMISC::altButton;
	return mask;
}

uint32 changedButtonMask(Qt::MouseButton button)
{
	switch (button)
	{
	case Qt::LeftButton:
		return NLMISC::leftButton;
	case Qt::MiddleButton:
		return NLMISC::middleButton;
	case Qt::RightButton:
		return NLMISC::rightButton;
	default:
		return 0;
	}
}

} // namespace

CNavInput::CNavInput(NL3D::CNavMouseListener &listener)
    : m_Listener(listener)
{
}

uint32 CNavInput::buttonMask(Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
{
	uint32 mask = modifierMask(modifiers);
	if (buttons & Qt::LeftButton)
		mask |= NLMISC::leftButton;
	if (buttons & Qt::MiddleButton)
		mask |= NLMISC::middleButton;
	if (buttons & Qt::RightButton)
		mask |= NLMISC::rightButton;
	return mask;
}

void CNavInput::viewPosition(const QPointF &position, const QSizeF &size, float &x, float &y)
{
	x = size.width() > 0 ? (float)(position.x() / size.width()) : 0.f;
	y = size.height() > 0 ? 1.f - (float)(position.y() / size.height()) : 0.f;
}

CNavInput::TKeyAction CNavInput::keyAction(int key, Qt::KeyboardModifiers modifiers)
{
	// exact modifier match, as the Zone Painter's key table: Shift+Z is not Z, Ctrl+Z is neither
	const Qt::KeyboardModifiers held = modifiers & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
	if (key == Qt::Key_Z && held == Qt::NoModifier)
		return KeyFrame;
	if (key == Qt::Key_Z && held == Qt::ShiftModifier)
		return KeyViewUndo;
	if (key == Qt::Key_Y && held == Qt::ShiftModifier)
		return KeyViewRedo;
	return KeyNone;
}

void CNavInput::mousePress(const QPointF &position, const QSizeF &size, Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
{
	float x, y;
	viewPosition(position, size, x, y);
	const NLMISC::TMouseButton mask = (NLMISC::TMouseButton)(changedButtonMask(button) | modifierMask(modifiers));
	m_Listener(NLMISC::CEventMouseDown(x, y, mask, nullptr));
}

void CNavInput::mouseRelease(const QPointF &position, const QSizeF &size, Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
{
	float x, y;
	viewPosition(position, size, x, y);
	const NLMISC::TMouseButton mask = (NLMISC::TMouseButton)(changedButtonMask(button) | modifierMask(modifiers));
	m_Listener(NLMISC::CEventMouseUp(x, y, mask, nullptr));
}

void CNavInput::mouseMove(const QPointF &position, const QSizeF &size, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
{
	float x, y;
	viewPosition(position, size, x, y);
	m_Listener(NLMISC::CEventMouseMove(x, y, (NLMISC::TMouseButton)buttonMask(buttons, modifiers), nullptr));
}

int CNavInput::wheelDelta(const QPoint &angleDelta, Qt::KeyboardModifiers modifiers)
{
	if (angleDelta.y() == 0 && (modifiers & Qt::AltModifier))
		return angleDelta.x();
	return angleDelta.y();
}

void CNavInput::wheel(const QPointF &position, const QSizeF &size, int angleDelta, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
{
	if (angleDelta == 0)
		return;
	float x, y;
	viewPosition(position, size, x, y);
	// a detent is 120; a touchpad gives less per event, which zooms in proportion
	const float steps = (float)std::abs(angleDelta) / 120.f;
	m_Listener(NLMISC::CEventMouseWheel(x, y, (NLMISC::TMouseButton)buttonMask(buttons, modifiers), angleDelta > 0, nullptr, steps));
}

const float CNavInput::PanSlop = 0.006f;

void CNavInput::beginEmptyPress(const QPointF &position, const QSizeF &size)
{
	cancelEmptyPress();
	viewPosition(position, size, m_PressX, m_PressY);
	m_EmptyPress = true;
	m_EmptyPans = false;
}

void CNavInput::emptyPressMove(const QPointF &position, const QSizeF &size)
{
	if (!m_EmptyPress)
		return;
	float x, y;
	viewPosition(position, size, x, y);
	if (!m_EmptyPans)
	{
		const float dx = x - m_PressX, dy = y - m_PressY;
		if (dx * dx + dy * dy <= PanSlop * PanSlop)
			return;
		m_EmptyPans = true;
		m_Listener.beginHostGesture();
	}
	// the world point under the last position stays under the pointer
	m_Listener.panBetween(m_PressX, m_PressY, x, y);
	m_PressX = x;
	m_PressY = y;
}

bool CNavInput::endEmptyPress()
{
	if (!m_EmptyPress)
		return false;
	const bool click = !m_EmptyPans;
	cancelEmptyPress();
	return click;
}

void CNavInput::cancelEmptyPress()
{
	if (m_EmptyPans)
		m_Listener.endHostGesture();
	m_EmptyPress = false;
	m_EmptyPans = false;
}

CNavInput::TKeyAction CNavInput::key(int key, Qt::KeyboardModifiers modifiers)
{
	const TKeyAction action = keyAction(key, modifiers);
	if (action == KeyViewUndo)
		m_Listener.viewUndo();
	else if (action == KeyViewRedo)
		m_Listener.viewRedo();
	return action;
}
