/**
 * \file nav_cube_control.h
 * \brief The navigation cube in the view: its picture, the pointer on it, and the turns of the view it makes.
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

#ifndef NL_MATERIAL_EDITOR_NAV_CUBE_CONTROL_H
#define NL_MATERIAL_EDITOR_NAV_CUBE_CONTROL_H

#include "viewport/nav_cube.h"

#include <QElapsedTimer>
#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QString>

#include <nel/misc/matrix.h>
#include <nel/misc/vector.h>

class CViewportCore;
class QPalette;

/**
 * The navigation cube of a view (nav_cube.h). It is painted from code with QPainter into a picture of its box, and the
 * axes into a picture of theirs, which the core draws over the frames that go to the screen (CViewportCore::setOverlay):
 * they are part of the view the user looks at, never of a picture of the scene (CViewportCore::render without the
 * overlays, view.screenshot), and they work the same with every driver. The cube with its home button and the axes are
 * switched on and off apart, and each is shown where the view is large enough for it (CNavCubeLayout). A picture is painted
 * again only when the camera turns, the view changes size, the pointer moves onto another part of the cube, the palette or
 * the display scale changes.
 *
 * The pointer: a press of the left button on a face, an edge, a corner or the home button belongs to the cube (it neither
 * selects nor pans, and it does not take the keyboard focus); a press anywhere else, every other button and the wheel go
 * to the view as before. A press that does not move farther than DragSlop is a click on its release, which turns the view
 * to what it was on; past the slop it orbits the view about its target, as a drag of the cube under the pointer would
 * turn it, the pitch held between straight down and straight up: one step of the view history, through the
 * navigation's host gesture.
 *
 * A turn keeps the target the navigation orbits (the framed selection, or wherever the view was panned to) and its
 * distance, and moves the camera there in TurnMilliseconds, eased at both ends, the world's up staying up on the way
 * (NavCube::interpolate); it is one step of the view history. Home turns to the first view of a scene, the three-quarter
 * view framing everything (CViewportCore::homeView), target and distance included. A turn moves on before each frame;
 * any other navigation during it (a drag, the wheel, a framing, the view history) ends it where it is.
 */
class CNavCubeControl
{
public:
	/// How long a turn takes, in milliseconds (setTurnMilliseconds: the view makes it 0 on the offscreen platform, where
	/// nobody sees the window).
	static const int TurnMilliseconds = 300;
	/// How far a press moves before it orbits, in pixels at a display scale of 100 %.
	static const float DragSlop;
	/// How far the pointer moves for the view to turn by a radian, in halves of the cube's side.
	static const float OrbitRadius;

	explicit CNavCubeControl(CViewportCore &core);

	/// Shown or not (View > Navigation Cube): the cube with its home button; hidden, it takes no pointer and draws nothing,
	/// and the turns still work.
	void setShown(bool shown);
	bool shown() const { return m_Shown; }
	/// The axes at the bottom left of the view, shown or not (View > Axes), whether or not the cube is.
	void setAxesShown(bool shown);
	bool axesShown() const { return m_AxesShown; }
	void setTurnMilliseconds(int milliseconds) { m_TurnMilliseconds = milliseconds > 0 ? milliseconds : 0; }
	int turnMilliseconds() const { return m_TurnMilliseconds; }

	// The pointer, in device pixels of the view from its top left.
	/// The pointer moved without a button held; true when it is now over another part of the cube.
	bool hover(const QPointF &pixel);
	/// The pointer left the view.
	void leave();
	/// A press of the left button: true when it is on the cube, which takes it.
	bool press(const QPointF &pixel);
	bool pressed() const { return m_Pressed; }
	/// The pointer moved while the press is held: past the slop, the view orbits.
	void move(const QPointF &pixel);
	bool dragging() const { return m_Dragging; }
	/// The release of the press: a click on what it pressed when it did not orbit (it never moved past the slop), even if the
	/// cube turned under the pointer meanwhile.
	void release(const QPointF &pixel);
	/// The press ends without a click (the view lost the focus, the button was released out of the view's sight).
	void cancel();
	/// What a point of the view is on, with the cube as the last frame drew it (nothing while the cube is hidden).
	SCubeHit hitAt(const QPointF &pixel) const;
	/// What the pointer is on.
	const SCubeHit &hovered() const { return m_Hover; }

	/// Turns the view to a view of the cube, keeping its target and its distance: animated, or at once.
	void turnTo(const SCubeView &view, bool animated = true);
	/// Turns the view to its first view: the three-quarter view on the whole scene.
	void turnHome(bool animated = true);
	bool turning() const { return m_Turning; }
	/// Ends a turn where it is.
	void stopTurn() { m_Turning = false; }

	/// Before a frame that goes to the screen: the turn moves on, the cube and the axes follow the camera, and their pictures
	/// are handed to the core when they changed (none of what is hidden or the view is too small for).
	void beforeFrame(const QPalette &palette);
	/// The picture of the cube's box (the cube and the home button) as the view shows it now, and the place of its top left
	/// corner in device pixels of the view; a null image while it is not shown. Both pictures are brought up to date.
	QImage picture(const QPalette &palette, QPoint &place);
	/// The picture of the box of the axes at the bottom left of the view, and its place; a null image while they are not
	/// shown. Both pictures are brought up to date.
	QImage axesPicture(const QPalette &palette, QPoint &place);
	/// The cube in the corner of the view as it is now, turned as its camera (each frame does it).
	void updateLayout();
	const CNavCubeLayout &layout() const { return m_Layout; }

	/// Paints the cube of a layout into a picture of its box (premultiplied ARGB, transparent around the cube): the faces
	/// in the glossy style of the tool's icons, lit from the top left and labelled, the part a click would turn to (hover)
	/// or the part held down (pressed) in the highlight colour, the home button. Light faces with dark labels on a light
	/// palette, darker faces with light labels on a dark one.
	static QImage paint(const CNavCubeLayout &layout, const SCubeHit &hover, bool pressed, const QPalette &palette);
	/// Paints the axes of a layout, turned as the cube, into a picture of their box (premultiplied ARGB, transparent
	/// around them), with border more pixels on each side (for a check that nothing of them is cut off); a null image where
	/// the view is too small for them.
	static QImage paintAxes(const CNavCubeLayout &layout, int border = 0);
	/// What a click does on a part of the cube, for its tooltip; empty for nothing.
	static QString toolTip(const SCubeHit &hit);
	/// The pixel size of the bold labels of the faces for half a side of the cube in device pixels: the longest label
	/// (BOTTOM) fits four fifths of a face.
	static int labelPixelSize(float halfSide);

private:
	void updateHover();
	/// The layout as the view is now, the pictures painted again where they changed and handed to the core, or taken from
	/// it while the cube, or the axes, are not shown.
	void refresh(const QPalette &palette);
	void refreshCube(const QPalette &palette);
	void refreshAxes();
	void step();
	void startTurn(const NLMISC::CMatrix &rotation, const NLMISC::CVector &pivot, float distance, bool animated);
	void applyTurn(float t);
	/// The navigation's camera is the one the turn set last.
	bool turnHoldsCamera() const;
	void orbitBy(const QPointF &delta);

	CViewportCore &m_Core;
	CNavCubeLayout m_Layout;
	bool m_Shown = true;
	bool m_AxesShown = true;
	int m_TurnMilliseconds = TurnMilliseconds;

	bool m_HasPointer = false;
	QPointF m_Pointer;
	SCubeHit m_Hover;
	bool m_Pressed = false;
	bool m_Dragging = false;
	SCubeHit m_PressHit;
	QPointF m_PressPoint;
	QPointF m_LastPoint;

	bool m_Turning = false;
	QElapsedTimer m_TurnClock;
	int m_TurnDuration = 0;
	SCubeOrientation m_From;
	SCubeOrientation m_To;
	NLMISC::CMatrix m_ToRotation;
	NLMISC::CVector m_FromPivot;
	NLMISC::CVector m_ToPivot;
	float m_FromDistance = 1.f;
	float m_ToDistance = 1.f;
	/// The camera the turn set last, and the listener's count of its own moves then.
	NLMISC::CMatrix m_LastSet;
	uint32 m_LastSerial = 0;

	/// What the pictures handed to the core were painted from.
	QImage m_Picture;
	bool m_PictureValid = false;
	NLMISC::CMatrix m_PictureRotation;
	float m_PictureLeft = 0.f;
	float m_PictureTop = 0.f;
	float m_PictureSize = 0.f;
	SCubeHit m_PictureHit;
	bool m_PicturePressed = false;
	qint64 m_PicturePalette = 0;
	QImage m_AxesPicture;
	bool m_AxesValid = false;
	NLMISC::CMatrix m_AxesRotation;
	float m_AxesLeft = 0.f;
	float m_AxesTop = 0.f;
	float m_AxesSize = 0.f;
};

#endif // NL_MATERIAL_EDITOR_NAV_CUBE_CONTROL_H
