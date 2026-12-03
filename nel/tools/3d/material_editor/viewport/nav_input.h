/**
 * \file nav_input.h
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

#ifndef NL_MATERIAL_EDITOR_NAV_INPUT_H
#define NL_MATERIAL_EDITOR_NAV_INPUT_H

#include <nel/misc/types_nl.h>

#include <QPoint>
#include <QPointF>
#include <QSizeF>
#include <Qt>

namespace NL3D {
class CNavMouseListener;
}

/**
 * The navigation listener classifies a drag from the held buttons and modifiers carried in the mouse
 * event, which in the Zone Painter come from the driver's event emitter. Inside a Qt window the
 * emitter does not see the keyboard, so the modifier state is taken from Qt here and the events are
 * built as the emitter builds them: a move carries every held button, a press or release only the
 * button that changed, both with the held modifiers; the position is a fraction of the view with
 * the origin at the bottom left. Wheel zoom steps toward the view target, one step per detent.
 *
 * The bindings are therefore the Zone Painter's: middle drag pans, Ctrl+middle pans faster,
 * Shift+middle pans along one axis, Alt+middle orbits, Ctrl+Alt+middle dollies, the wheel zooms,
 * Z frames, Shift+Z and Shift+Y step back and forth through the view history. The right button is
 * never navigation; the left one only as the navigation sample has it (nel/samples/3d/navigation):
 * a press without modifiers on empty space (the caller knows what is under it) pans the view once
 * it moves farther than PanSlop, through the listener's host gesture, and is a click otherwise; on
 * a laptop touchpad without a middle button it is the only pan there is.
 */
class CNavInput
{
public:
	/// What a key does to the view.
	enum TKeyAction
	{
		KeyNone = 0,
		KeyFrame, ///< Z
		KeyViewUndo, ///< Shift+Z
		KeyViewRedo ///< Shift+Y
	};

	explicit CNavInput(NL3D::CNavMouseListener &listener);

	/// The NeL mask (NLMISC::TMouseButton bits) of buttons and modifiers.
	static uint32 buttonMask(Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers);
	/// A position in the view as the emitter gives it: 0..1 from left to right and from bottom to top.
	static void viewPosition(const QPointF &position, const QSizeF &size, float &x, float &y);
	/// The action of a key with exactly these modifiers (keypad and group switch do not count).
	static TKeyAction keyAction(int key, Qt::KeyboardModifiers modifiers);
	/// The wheel steps of a wheel event: its vertical angle; with Alt held, the platform of Windows
	/// reports a vertical wheel as horizontal, so the horizontal angle when there is no vertical one.
	static int wheelDelta(const QPoint &angleDelta, Qt::KeyboardModifiers modifiers);

	/// `button` is the one that changed, `buttons` all held after the change.
	void mousePress(const QPointF &position, const QSizeF &size, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
	void mouseRelease(const QPointF &position, const QSizeF &size, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
	void mouseMove(const QPointF &position, const QSizeF &size, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers);
	/// `angleDelta` in eighths of a degree as Qt gives it (120 per detent), positive away from the user.
	void wheel(const QPointF &position, const QSizeF &size, int angleDelta, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers);
	/// Applies the view history actions; KeyFrame is for the caller, who knows what to frame. Returns
	/// the action of the key.
	TKeyAction key(int key, Qt::KeyboardModifiers modifiers);

	/// How far a left press on empty space moves before it pans instead of clicking, as a fraction of the view on each
	/// axis (the sample's kPanSlop).
	static const float PanSlop;
	/// A left press on empty space: a pan of the view once it moves farther than PanSlop (CNavMouseListener::beginHostGesture,
	/// panBetween, endHostGesture), else a click.
	void beginEmptyPress(const QPointF &position, const QSizeF &size);
	bool emptyPress() const { return m_EmptyPress; }
	bool emptyPressPans() const { return m_EmptyPans; }
	/// The pointer moved while that press is held.
	void emptyPressMove(const QPointF &position, const QSizeF &size);
	/// Its release: true when it was a click (it never moved farther than the slop); a pan ends.
	bool endEmptyPress();
	/// It ends without a release (the view lost the focus): a pan ends, there is no click.
	void cancelEmptyPress();

private:
	NL3D::CNavMouseListener &m_Listener;
	bool m_EmptyPress = false;
	bool m_EmptyPans = false;
	float m_PressX = 0.f;
	float m_PressY = 0.f;
};

#endif // NL_MATERIAL_EDITOR_NAV_INPUT_H
