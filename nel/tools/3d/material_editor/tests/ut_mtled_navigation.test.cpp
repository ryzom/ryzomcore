/**
 * \file ut_mtled_navigation.test.cpp
 * \brief Qt mouse, wheel and key events on the view move the camera as the Zone Painter's do: each
 * binding through the widget against the navigation listener fed as the driver's event emitter
 * feeds it in the Zone Painter.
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

#include <QApplication>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include "viewport/nav_input.h"
#include "viewport/viewport_widget.h"

#include <nel/misc/aabbox.h>
#include <nel/misc/events.h>

#include <nel/3d/nav_mouse_listener.h>

#include <gtest/gtest.h>

#include <cmath>

namespace {

const int s_Width = 800;
const int s_Height = 600;

/// The editor's path (Qt events into the widget) and the Zone Painter's (NeL events into a
/// listener of its own, built as the Windows event emitter builds them), from the same view.
class CNavPair
{
public:
	CNavPair()
	{
		m_Widget.resize(s_Width, s_Height);
		m_Widget.core().resize(s_Width, s_Height);
		m_Widget.core().setTestObjectVisible(true);
		m_Widget.core().resetView();
		NL3D::CNavMouseListener &editor = m_Widget.core().navigation();
		m_Reference.setMatrix(editor.getViewMatrix());
		m_Reference.setFrustrum(m_Widget.core().frustum());
		m_Reference.setMinFrameRadius(editor.minFrameRadius());
		m_Reference.setMinTargetDistance(editor.minTargetDistance());
		m_Reference.setTarget(editor.target());
	}

	CViewportWidget &widget() { return m_Widget; }
	NL3D::CNavMouseListener &editor() { return m_Widget.core().navigation(); }
	NL3D::CNavMouseListener &reference() { return m_Reference; }

	// --- the editor's path
	void qtMouse(QEvent::Type type, const QPointF &position, Qt::MouseButton button, Qt::MouseButtons held, Qt::KeyboardModifiers modifiers)
	{
		QMouseEvent event(type, position, position, button, held, modifiers);
		QApplication::sendEvent(&m_Widget, &event);
	}
	void qtWheel(const QPointF &position, int delta, Qt::KeyboardModifiers modifiers)
	{
		QWheelEvent event(position, position, QPoint(), QPoint(0, delta), Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
		QApplication::sendEvent(&m_Widget, &event);
	}
	bool qtKey(int key, Qt::KeyboardModifiers modifiers)
	{
		QKeyEvent event(QEvent::KeyPress, key, modifiers);
		QApplication::sendEvent(&m_Widget, &event);
		return event.isAccepted();
	}

	// --- the Zone Painter's path: x and y as fractions, from the bottom left
	static float nelX(const QPointF &position) { return (float)position.x() / (float)s_Width; }
	static float nelY(const QPointF &position) { return 1.f - (float)position.y() / (float)s_Height; }
	void nelDown(const QPointF &position, uint32 mask) { m_Reference(NLMISC::CEventMouseDown(nelX(position), nelY(position), (NLMISC::TMouseButton)mask, nullptr)); }
	void nelUp(const QPointF &position, uint32 mask) { m_Reference(NLMISC::CEventMouseUp(nelX(position), nelY(position), (NLMISC::TMouseButton)mask, nullptr)); }
	void nelMove(const QPointF &position, uint32 mask) { m_Reference(NLMISC::CEventMouseMove(nelX(position), nelY(position), (NLMISC::TMouseButton)mask, nullptr)); }

	/// A drag on both paths: press, two moves, release. hostPan: the reference takes it as the navigation sample takes a
	/// left drag from empty space (the listener's host gesture), not as events of its own.
	void drag(Qt::MouseButton button, Qt::KeyboardModifiers modifiers, uint32 nelButton, uint32 nelModifiers, const QPointF &from, const QPointF &to,
	    bool hostPan = false)
	{
		const QPointF middle = (from + to) * 0.5;
		qtMouse(QEvent::MouseButtonPress, from, button, button, modifiers);
		qtMouse(QEvent::MouseMove, middle, Qt::NoButton, button, modifiers);
		qtMouse(QEvent::MouseMove, to, Qt::NoButton, button, modifiers);
		qtMouse(QEvent::MouseButtonRelease, to, button, Qt::NoButton, modifiers);
		if (hostPan)
		{
			m_Reference.beginHostGesture();
			m_Reference.panBetween(nelX(from), nelY(from), nelX(middle), nelY(middle));
			m_Reference.panBetween(nelX(middle), nelY(middle), nelX(to), nelY(to));
			m_Reference.endHostGesture();
			return;
		}
		nelDown(from, nelButton | nelModifiers);
		nelMove(middle, nelButton | nelModifiers);
		nelMove(to, nelButton | nelModifiers);
		nelUp(to, nelButton | nelModifiers);
	}

private:
	CViewportWidget m_Widget;
	NL3D::CNavMouseListener m_Reference;
};

bool sameMatrix(const NLMISC::CMatrix &a, const NLMISC::CMatrix &b, float tolerance)
{
	float left[16], right[16];
	a.get(left);
	b.get(right);
	for (int i = 0; i < 16; ++i)
	{
		if (std::fabs(left[i] - right[i]) > tolerance)
			return false;
	}
	return true;
}

bool sameRotation(const NLMISC::CMatrix &a, const NLMISC::CMatrix &b)
{
	return (a.getI() - b.getI()).norm() < 1e-5f && (a.getJ() - b.getJ()).norm() < 1e-5f && (a.getK() - b.getK()).norm() < 1e-5f;
}

enum TExpect
{
	ExpectPan,
	ExpectFastPan,
	ExpectAxisPan,
	ExpectOrbit,
	ExpectDolly,
	/// A pan as the navigation sample's left drag from empty space.
	ExpectHostPan,
	ExpectNothing
};

struct SBinding
{
	const char *Name;
	Qt::MouseButton Button;
	Qt::KeyboardModifiers Modifiers;
	uint32 NelButton;
	uint32 NelModifiers;
	TExpect Expect;
};

const SBinding s_Bindings[] = {
	{ "middle: pan", Qt::MiddleButton, Qt::NoModifier, NLMISC::middleButton, 0, ExpectPan },
	{ "ctrl+middle: fast pan", Qt::MiddleButton, Qt::ControlModifier, NLMISC::middleButton, NLMISC::ctrlButton, ExpectFastPan },
	{ "shift+middle: pan along one axis", Qt::MiddleButton, Qt::ShiftModifier, NLMISC::middleButton, NLMISC::shiftButton, ExpectAxisPan },
	{ "alt+middle: orbit", Qt::MiddleButton, Qt::AltModifier, NLMISC::middleButton, NLMISC::altButton, ExpectOrbit },
	{ "ctrl+alt+middle: dolly", Qt::MiddleButton, Qt::ControlModifier | Qt::AltModifier, NLMISC::middleButton,
	    NLMISC::ctrlButton | NLMISC::altButton, ExpectDolly },
	{ "left from empty space: pan, as the navigation sample", Qt::LeftButton, Qt::NoModifier, NLMISC::leftButton, 0, ExpectHostPan },
	{ "right: not navigation", Qt::RightButton, Qt::NoModifier, NLMISC::rightButton, 0, ExpectNothing },
	{ "ctrl+left: not navigation", Qt::LeftButton, Qt::ControlModifier, NLMISC::leftButton, NLMISC::ctrlButton, ExpectNothing },
	{ "alt+left: not navigation", Qt::LeftButton, Qt::AltModifier, NLMISC::leftButton, NLMISC::altButton, ExpectNothing },
	{ "shift+right: not navigation", Qt::RightButton, Qt::ShiftModifier, NLMISC::rightButton, NLMISC::shiftButton, ExpectNothing },
	{ "ctrl+shift+middle: not a binding", Qt::MiddleButton, Qt::ControlModifier | Qt::ShiftModifier, NLMISC::middleButton,
	    NLMISC::ctrlButton | NLMISC::shiftButton, ExpectNothing },
};

const QPointF s_From(400, 300);
const QPointF s_To(480, 280);

} // namespace

TEST(CUTMtledNavigation, bindingsAsTheZonePainter)
{
	// the plain pan, to measure the fast one against
	NLMISC::CVector plainPan;
	{
		CNavPair pair;
		const NLMISC::CVector before = pair.editor().getViewMatrix().getPos();
		pair.drag(Qt::MiddleButton, Qt::NoModifier, NLMISC::middleButton, 0, s_From, s_To);
		plainPan = pair.editor().getViewMatrix().getPos() - before;
	}
	ASSERT_GT(plainPan.norm(), 1e-4f);

	for (const SBinding &binding : s_Bindings)
	{
		SCOPED_TRACE(binding.Name);
		CNavPair pair;
		const NLMISC::CMatrix before = pair.editor().getViewMatrix();
		const NLMISC::CVector targetBefore = pair.editor().target();
		const float distanceBefore = pair.editor().targetDistance();

		pair.drag(binding.Button, binding.Modifiers, binding.NelButton, binding.NelModifiers, s_From, s_To, binding.Expect == ExpectHostPan);

		const NLMISC::CMatrix after = pair.editor().getViewMatrix();
		// the same camera as the Zone Painter's
		EXPECT_TRUE(sameMatrix(after, pair.reference().getViewMatrix(), 1e-6f));
		EXPECT_LT((pair.editor().target() - pair.reference().target()).norm(), 1e-6f);
		EXPECT_NEAR(pair.editor().targetDistance(), pair.reference().targetDistance(), 1e-6f);

		const NLMISC::CVector moved = after.getPos() - before.getPos();
		switch (binding.Expect)
		{
		case ExpectPan:
		case ExpectHostPan:
			EXPECT_TRUE(sameRotation(after, before));
			EXPECT_GT(moved.norm(), 1e-4f);
			EXPECT_NEAR(pair.editor().targetDistance(), distanceBefore, 1e-4f);
			break;
		case ExpectFastPan:
			EXPECT_TRUE(sameRotation(after, before));
			EXPECT_LT((moved - plainPan * 3.f).norm(), plainPan.norm() * 1e-3f);
			break;
		case ExpectAxisPan:
			// the drag goes mostly to the right: along the camera's right axis only
			EXPECT_TRUE(sameRotation(after, before));
			EXPECT_GT(std::fabs(moved * before.getI()), 1e-4f);
			EXPECT_LT(std::fabs(moved * before.getK()), 1e-6f);
			EXPECT_LT(std::fabs(moved * before.getJ()), 1e-6f);
			break;
		case ExpectOrbit:
			EXPECT_FALSE(sameRotation(after, before));
			EXPECT_LT((pair.editor().target() - targetBefore).norm(), 1e-4f);
			EXPECT_NEAR((pair.editor().target() - after.getPos()).norm(), (targetBefore - before.getPos()).norm(), 1e-4f);
			break;
		case ExpectDolly:
			EXPECT_TRUE(sameRotation(after, before));
			EXPECT_LT((pair.editor().target() - targetBefore).norm(), 1e-5f);
			EXPECT_GT(std::fabs(pair.editor().targetDistance() - distanceBefore), 1e-4f);
			break;
		case ExpectNothing:
			EXPECT_TRUE(sameMatrix(after, before, 0.f));
			break;
		}
	}
}

TEST(CUTMtledNavigation, twoButtonsAreNoDrag)
{
	CNavPair pair;
	const NLMISC::CMatrix before = pair.editor().getViewMatrix();
	pair.qtMouse(QEvent::MouseButtonPress, s_From, Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier);
	pair.qtMouse(QEvent::MouseButtonPress, s_From, Qt::LeftButton, Qt::MiddleButton | Qt::LeftButton, Qt::NoModifier);
	pair.qtMouse(QEvent::MouseMove, s_To, Qt::NoButton, Qt::MiddleButton | Qt::LeftButton, Qt::NoModifier);
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), before, 0.f));
	// hovering moves nothing either
	pair.qtMouse(QEvent::MouseMove, s_From, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), before, 0.f));
}

TEST(CUTMtledNavigation, wheelStepsTowardTheTarget)
{
	struct SStep
	{
		int Delta;
		Qt::KeyboardModifiers Modifiers;
		float Factor;
	};
	// a detent is a tenth of the distance in, a tenth out; half a detent half of that; modifiers
	// change nothing
	const SStep steps[] = {
		{ 120, Qt::NoModifier, 0.9f },
		{ -120, Qt::NoModifier, 1.1f },
		{ 60, Qt::NoModifier, 0.95f },
		{ 240, Qt::NoModifier, 0.8f },
		{ 120, Qt::ControlModifier, 0.9f },
	};
	for (const SStep &step : steps)
	{
		SCOPED_TRACE(step.Delta);
		CNavPair pair;
		const float before = pair.editor().targetDistance();
		const NLMISC::CVector target = pair.editor().target();
		pair.qtWheel(QPointF(100, 100), step.Delta, step.Modifiers);
		pair.reference()(NLMISC::CEventMouseWheel(0.f, 0.f, (NLMISC::TMouseButton)0, step.Delta > 0, nullptr, std::abs(step.Delta) / 120.f));
		EXPECT_NEAR(pair.editor().targetDistance(), before * step.Factor, before * 1e-4f);
		EXPECT_LT((pair.editor().target() - target).norm(), 1e-5f);
		EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), pair.reference().getViewMatrix(), 1e-6f));
	}
}

TEST(CUTMtledNavigation, altWheelZoomsAsTheWheel)
{
	// With Alt held, the platform turns the vertical wheel into a horizontal one: its x is the step
	EXPECT_EQ(120, CNavInput::wheelDelta(QPoint(0, 120), Qt::NoModifier));
	EXPECT_EQ(-120, CNavInput::wheelDelta(QPoint(-120, 0), Qt::AltModifier));
	EXPECT_EQ(120, CNavInput::wheelDelta(QPoint(120, 0), Qt::AltModifier | Qt::ControlModifier));
	EXPECT_EQ(60, CNavInput::wheelDelta(QPoint(30, 60), Qt::AltModifier)) << "a vertical step is the step, Alt or not";
	EXPECT_EQ(0, CNavInput::wheelDelta(QPoint(120, 0), Qt::NoModifier)) << "a horizontal scroll without Alt is no zoom";
}

TEST(CUTMtledNavigation, keysFrameAndStepThroughTheViews)
{
	CNavPair pair;
	NLMISC::CAABBox bounds;
	ASSERT_TRUE(pair.widget().core().sceneBounds(bounds));

	// pan away, then Z frames the scene keeping the direction, as frameBox does in the Zone Painter
	pair.drag(Qt::MiddleButton, Qt::NoModifier, NLMISC::middleButton, 0, s_From, s_To);
	const NLMISC::CMatrix panned = pair.editor().getViewMatrix();
	EXPECT_TRUE(pair.qtKey(Qt::Key_Z, Qt::NoModifier));
	pair.reference().frameBox(bounds);
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), pair.reference().getViewMatrix(), 1e-6f));
	EXPECT_LT((pair.editor().target() - bounds.getCenter()).norm(), 1e-5f);
	// a model of a metre is framed at twice its radius, not at the landscape's minimum
	EXPECT_NEAR(pair.editor().targetDistance(), bounds.getRadius() * 2.f, 1e-4f);
	EXPECT_LT(bounds.getRadius(), 2.f);
	const NLMISC::CMatrix framed = pair.editor().getViewMatrix();

	// Shift+Z: back to the panned view; Shift+Y: forward to the framed one
	EXPECT_TRUE(pair.qtKey(Qt::Key_Z, Qt::ShiftModifier));
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), panned, 0.f));
	EXPECT_TRUE(pair.qtKey(Qt::Key_Y, Qt::ShiftModifier));
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), framed, 0.f));

	// Ctrl+Z is the edit undo, not the view's: the view leaves it to the window
	EXPECT_FALSE(pair.qtKey(Qt::Key_Z, Qt::ControlModifier));
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), framed, 0.f));
	// plain Y is nothing
	EXPECT_FALSE(pair.qtKey(Qt::Key_Y, Qt::NoModifier));
	// the keypad flag does not change a key
	EXPECT_EQ(CNavInput::keyAction(Qt::Key_Z, Qt::KeypadModifier), CNavInput::KeyFrame);
	EXPECT_EQ(CNavInput::keyAction(Qt::Key_Z, Qt::ShiftModifier | Qt::AltModifier), CNavInput::KeyNone);
}

TEST(CUTMtledNavigation, dragIsOneStepOfTheViewHistory)
{
	CNavPair pair;
	const NLMISC::CMatrix before = pair.editor().getViewMatrix();
	pair.drag(Qt::MiddleButton, Qt::AltModifier, NLMISC::middleButton, NLMISC::altButton, s_From, s_To);
	EXPECT_FALSE(sameMatrix(pair.editor().getViewMatrix(), before, 1e-6f));
	EXPECT_TRUE(pair.qtKey(Qt::Key_Z, Qt::ShiftModifier));
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), before, 0.f));
}

TEST(CUTMtledNavigation, eventMasks)
{
	// a move carries every held button and the modifiers, as the emitter makes it
	EXPECT_EQ(CNavInput::buttonMask(Qt::MiddleButton | Qt::LeftButton, Qt::AltModifier),
	    (uint32)(NLMISC::middleButton | NLMISC::leftButton | NLMISC::altButton));
	EXPECT_EQ(CNavInput::buttonMask(Qt::NoButton, Qt::ControlModifier | Qt::ShiftModifier | Qt::KeypadModifier),
	    (uint32)(NLMISC::ctrlButton | NLMISC::shiftButton));
	float x = 0.f, y = 0.f;
	CNavInput::viewPosition(QPointF(200, 150), QSizeF(800, 600), x, y);
	EXPECT_FLOAT_EQ(x, 0.25f);
	EXPECT_FLOAT_EQ(y, 0.75f);
}

TEST(CUTMtledNavigation, aLeftPressOnEmptySpacePansOrClicks)
{
	// a move within the slop is no pan, and the release is a click there; past the slop it pans, and is no click
	CNavPair pair;
	int clicks = 0;
	QPoint clickedAt;
	QObject::connect(&pair.widget(), &CViewportWidget::clicked, [&clicks, &clickedAt](const QPoint &pixel, Qt::KeyboardModifiers) {
		++clicks;
		clickedAt = pixel;
	});
	const NLMISC::CMatrix before = pair.editor().getViewMatrix();
	const QPointF within(s_From.x() + s_Width * CNavInput::PanSlop * 0.5, s_From.y());
	pair.qtMouse(QEvent::MouseButtonPress, s_From, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
	pair.qtMouse(QEvent::MouseMove, within, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
	EXPECT_FALSE(pair.widget().isPanningFromEmptySpace());
	EXPECT_FALSE(pair.editor().isNavigating());
	EXPECT_EQ(clicks, 0) << "not on the press";
	pair.qtMouse(QEvent::MouseButtonRelease, within, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
	EXPECT_EQ(clicks, 1) << "a click on its release";
	const qreal ratio = pair.widget().devicePixelRatioF();
	EXPECT_EQ(clickedAt, QPoint(qRound(s_From.x() * ratio), qRound(s_From.y() * ratio))) << "at the place of the press, where nothing was";
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), before, 0.f));
	// past the slop
	pair.qtMouse(QEvent::MouseButtonPress, s_From, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
	pair.qtMouse(QEvent::MouseMove, s_To, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
	EXPECT_TRUE(pair.widget().isPanningFromEmptySpace());
	EXPECT_TRUE(pair.editor().isNavigating()) << "the host gesture of the listener";
	EXPECT_FALSE(sameMatrix(pair.editor().getViewMatrix(), before, 1e-6f));
	pair.qtMouse(QEvent::MouseButtonRelease, s_To, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
	EXPECT_FALSE(pair.editor().isNavigating());
	EXPECT_EQ(clicks, 1) << "a pan is no click";
	// one step of the view history
	EXPECT_TRUE(pair.qtKey(Qt::Key_Z, Qt::ShiftModifier));
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), before, 0.f));
}

TEST(CUTMtledNavigation, aPressTheHandlerTakesIsNoPan)
{
	// on something (the handler took it): no pan, no click; with modifiers: no pan either
	CNavPair pair;
	int clicks = 0, presses = 0;
	QObject::connect(&pair.widget(), &CViewportWidget::clicked, [&clicks](const QPoint &, Qt::KeyboardModifiers) { ++clicks; });
	pair.widget().setPressHandler([&presses](const QPoint &, Qt::KeyboardModifiers) {
		++presses;
		return true;
	});
	const NLMISC::CMatrix before = pair.editor().getViewMatrix();
	pair.drag(Qt::LeftButton, Qt::NoModifier, NLMISC::leftButton, 0, s_From, s_To);
	EXPECT_EQ(presses, 1);
	EXPECT_EQ(clicks, 0);
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), before, 0.f)) << "a drag that starts on something does not pan";
	pair.widget().setPressHandler([&presses](const QPoint &, Qt::KeyboardModifiers) {
		++presses;
		return false;
	});
	pair.drag(Qt::LeftButton, Qt::ControlModifier, NLMISC::leftButton, NLMISC::ctrlButton, s_From, s_To);
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), before, 0.f)) << "a modified press is left to the selection";
	pair.widget().setPressHandler(CViewportWidget::TPressHandler());
}

TEST(CUTMtledNavigation, zEscapeAndTheFocus)
{
	CNavPair pair;
	// Z with a receiver: the receiver frames (the selection, else everything); the view does not
	int frames = 0, escapes = 0;
	QObject::connect(&pair.widget(), &CViewportWidget::frameRequested, [&frames]() { ++frames; });
	QObject::connect(&pair.widget(), &CViewportWidget::escapePressed, [&escapes]() { ++escapes; });
	pair.drag(Qt::MiddleButton, Qt::NoModifier, NLMISC::middleButton, 0, s_From, s_To);
	const NLMISC::CMatrix panned = pair.editor().getViewMatrix();
	EXPECT_TRUE(pair.qtKey(Qt::Key_Z, Qt::NoModifier));
	EXPECT_EQ(frames, 1);
	EXPECT_TRUE(sameMatrix(pair.editor().getViewMatrix(), panned, 0.f));
	EXPECT_TRUE(pair.qtKey(Qt::Key_Escape, Qt::NoModifier));
	EXPECT_EQ(escapes, 1);
	EXPECT_FALSE(pair.qtKey(Qt::Key_Escape, Qt::ShiftModifier));
	// the focus goes while a pan from empty space runs: the pan ends, there is no click
	int clicks = 0;
	QObject::connect(&pair.widget(), &CViewportWidget::clicked, [&clicks](const QPoint &, Qt::KeyboardModifiers) { ++clicks; });
	pair.qtMouse(QEvent::MouseButtonPress, s_From, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
	pair.qtMouse(QEvent::MouseMove, s_To, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
	ASSERT_TRUE(pair.editor().isNavigating());
	QFocusEvent out(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
	QApplication::sendEvent(&pair.widget(), &out);
	EXPECT_FALSE(pair.editor().isNavigating());
	EXPECT_FALSE(pair.widget().isPanningFromEmptySpace());
	pair.qtMouse(QEvent::MouseButtonRelease, s_To, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
	EXPECT_EQ(clicks, 0);
}
