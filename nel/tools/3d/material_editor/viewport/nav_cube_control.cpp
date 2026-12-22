/**
 * \file nav_cube_control.cpp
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

// before the NeL headers, which bring the X11 ones on Linux
#include <QFont>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPalette>
#include <QPen>
#include <QPolygonF>
#include <QTransform>

#include "viewport/nav_cube_control.h"
#include "viewport/viewport_core.h"

#include <nel/3d/nav_mouse_listener.h>

#include <algorithm>
#include <cmath>

const int CNavCubeControl::TurnMilliseconds;

namespace {

/// The axes red, green and blue, as the gizmo of the Zone Painter draws them.
const QColor s_AxisColours[3] = { QColor(255, 70, 70), QColor(70, 230, 70), QColor(90, 140, 255) };
const char *s_AxisLetters[3] = { "X", "Y", "Z" };
/// The labels of the faces, in the order of the layout's faces.
const char *s_FaceLabels[6] = { "FRONT", "BACK", "LEFT", "RIGHT", "TOP", "BOTTOM" };

/// A shade of a colour, as the icons are painted (icons.cpp): lightness and saturation moved by percentages.
QColor shaded(const QColor &base, int lightness, int saturation = 0)
{
	int h, s, l, a;
	base.getHsl(&h, &s, &l, &a);
	s = qBound(0, s + saturation * 255 / 100, 255);
	l = qBound(0, l + lightness * 255 / 100, 255);
	return QColor::fromHsl(h, s, l, a);
}

struct SLook
{
	QColor Face;
	QColor Label;
	QColor Edge;
	QColor Highlight;
	QColor HighlightText;
};

SLook lookOf(const QPalette &palette)
{
	SLook look;
	const bool dark = palette.color(QPalette::Window).lightness() < 128;
	look.Face = dark ? QColor(0x5E, 0x69, 0x78) : QColor(0xD6, 0xDC, 0xE4);
	look.Label = dark ? QColor(0xEE, 0xF1, 0xF5) : QColor(0x33, 0x44, 0x5A);
	look.Edge = dark ? QColor(0x16, 0x1A, 0x20) : QColor(0x45, 0x50, 0x5E);
	look.Highlight = palette.color(QPalette::Highlight);
	look.HighlightText = palette.color(QPalette::HighlightedText);
	return look;
}

QPointF pointOf(const NLMISC::CVector2f &p)
{
	return QPointF(p.x, p.y);
}

/// The corners of a face on the screen, in order around it.
QPolygonF facePolygon(const CNavCubeLayout::SFace &face)
{
	QPolygonF polygon;
	const float corners[4][2] = { { -1.f, -1.f }, { 1.f, -1.f }, { 1.f, 1.f }, { -1.f, 1.f } };
	for (const float *corner : corners)
	{
		const NLMISC::CVector2f p = face.Origin + face.AxisU * corner[0] + face.AxisV * corner[1];
		polygon << QPointF(p.x, p.y);
	}
	return polygon;
}

/// The painting coordinates of a face: x along its right, y down its up, the face from -half to half each way.
QTransform faceTransform(const CNavCubeLayout::SFace &face, float half)
{
	return QTransform(face.AxisU.x / half, face.AxisU.y / half, -face.AxisV.x / half, -face.AxisV.y / half, face.Origin.x, face.Origin.y);
}

QFont labelFont(float half)
{
	QFont font;
	font.setBold(true);
	font.setPixelSize(CNavCubeControl::labelPixelSize(half));
	return font;
}

void paintFace(QPainter &painter, const CNavCubeLayout &layout, uint index, const SLook &look, const QFont &font, const SCubeHit &hover, bool pressed,
    const QTransform &base)
{
	const CNavCubeLayout::SFace &face = layout.face(index);
	const float half = layout.halfSide();
	const float unit = layout.unit();
	// lit from the top left, toward the viewer: the light's direction in the camera's axes (right, toward the viewer, up)
	const NLMISC::CMatrix &rotation = layout.rotation();
	const NLMISC::CVector normal = face.Normal.side();
	const float right = normal * rotation.getI(), up = normal * rotation.getK(), toward = face.Facing;
	const float lit = std::max(0.f, -0.38f * right + 0.70f * up + 0.60f * toward);
	const QColor colour = shaded(look.Face, (int)(-14.f + 20.f * lit));

	painter.setTransform(faceTransform(face, half) * base);
	const QRectF square(-half, -half, 2.f * half, 2.f * half);
	// the glossy fill: pale at the top, a shade darker through the middle, brighter at the bottom
	QLinearGradient fill(QPointF(0.0, -half), QPointF(0.0, half));
	fill.setColorAt(0.0, shaded(colour, 9));
	fill.setColorAt(0.45, shaded(colour, -2));
	fill.setColorAt(0.55, shaded(colour, 0, 8));
	fill.setColorAt(1.0, shaded(colour, 4, 12));
	painter.setPen(Qt::NoPen);
	painter.setBrush(fill);
	painter.drawRect(square);

	// the part a click turns to, or the part held down
	float u0, v0, u1, v1;
	if (hover.Kind == SCubeHit::View && CNavCubeLayout::facePartOf(face, hover.Target, u0, v0, u1, v1))
	{
		QColor highlight = look.Highlight;
		highlight.setAlphaF(pressed ? 0.9f : 0.6f);
		painter.setBrush(highlight);
		painter.drawRect(QRectF(QPointF(u0 * half, -v1 * half), QPointF(u1 * half, -v0 * half)));
	}

	// the inner highlight, a unit inside the edge
	QColor inner = shaded(colour, 22, 6);
	inner.setAlphaF(0.75f);
	painter.setBrush(Qt::NoBrush);
	painter.setPen(QPen(inner, unit, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
	const qreal inset = 1.5 * unit;
	painter.drawRect(square.adjusted(inset, inset, -inset, -inset));

	// the label, upright in the face's straight view
	painter.setFont(font);
	painter.setPen(look.Label);
	painter.drawText(square, Qt::AlignCenter, QString::fromLatin1(s_FaceLabels[index]));
}

/// The axes of the world, turned as the cube: the one farthest from the viewer first, an axis that points nearly straight
/// away dimmed, a letter past the end of each (beside the origin for an axis seen end on).
void drawAxes(QPainter &painter, const CNavCubeLayout &layout)
{
	const float unit = layout.axesUnit();
	QFont font;
	font.setBold(true);
	font.setPixelSize(std::max(4, (int)std::floor(10.5f * unit + 0.5f)));
	const QFontMetricsF metrics(font);
	uint order[3] = { 0, 1, 2 };
	std::sort(order, order + 3, [&layout](uint a, uint b) { return layout.axisDepth(a) > layout.axisDepth(b); });
	const QPointF origin = pointOf(layout.axesOrigin());
	const QColor halo(0x10, 0x12, 0x16, 150);
	for (uint axis : order)
	{
		const QPointF tip = pointOf(layout.axisTip(axis));
		QColor colour = s_AxisColours[axis];
		QColor shadow = halo;
		// nearly straight away from the viewer (within some 40 degrees)
		if (layout.axisDepth(axis) > 0.75f)
		{
			colour.setAlphaF(0.6f);
			shadow.setAlphaF(0.35f);
		}
		painter.setBrush(Qt::NoBrush);
		painter.setPen(QPen(shadow, 3.6 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.drawLine(origin, tip);
		painter.setPen(QPen(colour, 2.0 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.drawLine(origin, tip);

		const QPointF along = tip - origin;
		const qreal length = std::sqrt(along.x() * along.x() + along.y() * along.y());
		QPointF centre;
		if (length > 0.3 * CNavCubeLayout::AxisLength * unit)
			centre = tip + along / length * (6.5 * unit);
		else
			centre = origin + (length > 1e-3 ? along / length : QPointF(0.7071, -0.7071)) * (8.0 * unit);
		const QString letter = QString::fromLatin1(s_AxisLetters[axis]);
		const QRectF box = metrics.tightBoundingRect(letter);
		QPainterPath text;
		text.addText(centre - box.center(), font, letter);
		painter.setPen(QPen(shadow, 2.4 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.drawPath(text);
		painter.setPen(Qt::NoPen);
		painter.setBrush(colour);
		painter.drawPath(text);
	}
}

void paintHome(QPainter &painter, const CNavCubeLayout &layout, const SLook &look, const SCubeHit &hover, bool pressed)
{
	const float unit = layout.unit();
	const QPointF centre = pointOf(layout.homeCentre());
	const qreal radius = layout.homeRadius();
	const bool lit = hover.Kind == SCubeHit::Home;
	QColor base = look.Face;
	if (lit)
		base = pressed ? shaded(look.Highlight, -8) : look.Highlight;
	QLinearGradient fill(centre - QPointF(0.0, radius), centre + QPointF(0.0, radius));
	fill.setColorAt(0.0, shaded(base, 14));
	fill.setColorAt(0.45, shaded(base, -2));
	fill.setColorAt(0.55, shaded(base, 0, 10));
	fill.setColorAt(1.0, shaded(base, 6, 15));
	painter.setPen(Qt::NoPen);
	painter.setBrush(fill);
	painter.drawEllipse(centre, radius, radius);
	QColor inner = shaded(base, 24, 8);
	inner.setAlphaF(0.8f);
	painter.setBrush(Qt::NoBrush);
	painter.setPen(QPen(inner, unit));
	painter.drawEllipse(centre, radius - 1.5 * unit, radius - 1.5 * unit);
	QLinearGradient edge(centre - QPointF(0.0, radius), centre + QPointF(0.0, radius));
	edge.setColorAt(0.0, shaded(look.Edge, 18));
	edge.setColorAt(1.0, look.Edge);
	painter.setPen(QPen(QBrush(edge), unit));
	painter.drawEllipse(centre, radius - 0.5 * unit, radius - 0.5 * unit);

	// a house: a roof over a body with a door
	const qreal s = radius / 11.0;
	QPainterPath house;
	house.moveTo(centre + QPointF(0.0, -6.2 * s));
	house.lineTo(centre + QPointF(6.4 * s, -0.4 * s));
	house.lineTo(centre + QPointF(4.4 * s, -0.4 * s));
	house.lineTo(centre + QPointF(4.4 * s, 5.4 * s));
	house.lineTo(centre + QPointF(-4.4 * s, 5.4 * s));
	house.lineTo(centre + QPointF(-4.4 * s, -0.4 * s));
	house.lineTo(centre + QPointF(-6.4 * s, -0.4 * s));
	house.closeSubpath();
	QPainterPath door;
	door.addRect(QRectF(centre + QPointF(-1.3 * s, 1.6 * s), centre + QPointF(1.3 * s, 5.4 * s)));
	painter.setPen(Qt::NoPen);
	painter.setBrush(lit ? look.HighlightText : look.Label);
	painter.drawPath(house.subtracted(door));
}

bool sameMatrix(const NLMISC::CMatrix &a, const NLMISC::CMatrix &b)
{
	return a.getPos() == b.getPos() && a.getI() == b.getI() && a.getJ() == b.getJ() && a.getK() == b.getK();
}

} // namespace

const float CNavCubeControl::DragSlop = 4.f;
const float CNavCubeControl::OrbitRadius = 1.5f;

CNavCubeControl::CNavCubeControl(CViewportCore &core)
    : m_Core(core)
{
}

void CNavCubeControl::setShown(bool shown)
{
	if (shown == m_Shown)
		return;
	m_Shown = shown;
	if (!shown)
	{
		cancel();
		leave();
		m_Core.clearOverlay(CViewportCore::OverlayCube);
		m_PictureValid = false;
	}
}

void CNavCubeControl::setAxesShown(bool shown)
{
	if (shown == m_AxesShown)
		return;
	m_AxesShown = shown;
	if (!shown)
	{
		m_Core.clearOverlay(CViewportCore::OverlayAxes);
		m_AxesValid = false;
	}
}

void CNavCubeControl::updateLayout()
{
	m_Layout.place((float)m_Core.width(), (float)m_Core.height(), m_Core.displayScale());
	m_Layout.setRotation(m_Core.navigation().getViewMatrix());
}

SCubeHit CNavCubeControl::hitAt(const QPointF &pixel) const
{
	if (!m_Shown)
		return SCubeHit();
	return m_Layout.hit(NLMISC::CVector2f((float)pixel.x(), (float)pixel.y()));
}

void CNavCubeControl::updateHover()
{
	m_Hover = m_HasPointer ? hitAt(m_Pointer) : SCubeHit();
}

bool CNavCubeControl::hover(const QPointF &pixel)
{
	const SCubeHit before = m_Hover;
	m_HasPointer = true;
	m_Pointer = pixel;
	updateLayout();
	updateHover();
	return m_Hover != before;
}

void CNavCubeControl::leave()
{
	m_HasPointer = false;
	m_Hover = SCubeHit();
}

bool CNavCubeControl::press(const QPointF &pixel)
{
	updateLayout();
	const SCubeHit hit = hitAt(pixel);
	if (hit.Kind == SCubeHit::None)
		return false;
	m_Pressed = true;
	m_Dragging = false;
	m_PressHit = hit;
	m_PressPoint = m_LastPoint = pixel;
	m_HasPointer = true;
	m_Pointer = pixel;
	m_Hover = hit;
	return true;
}

void CNavCubeControl::move(const QPointF &pixel)
{
	if (!m_Pressed)
		return;
	m_HasPointer = true;
	m_Pointer = pixel;
	if (!m_Dragging)
	{
		const QPointF moved = pixel - m_PressPoint;
		const qreal slop = DragSlop * m_Layout.unit();
		updateHover();
		if (moved.x() * moved.x() + moved.y() * moved.y() <= slop * slop)
			return;
		// an orbit from here: the user turns the view, a turn under way ends where it is
		m_Dragging = true;
		stopTurn();
		m_Core.navigation().beginHostGesture();
		m_LastPoint = m_PressPoint;
	}
	orbitBy(pixel - m_LastPoint);
	m_LastPoint = pixel;
}

void CNavCubeControl::orbitBy(const QPointF &delta)
{
	NL3D::CNavMouseListener &navigation = m_Core.navigation();
	SCubeOrientation orientation = NavCube::orientationOf(navigation.getViewMatrix());
	const float radius = std::max(1.f, OrbitRadius * m_Layout.halfSide());
	const float halfPi = (float)NLMISC::Pi * 0.5f;
	// the cube follows the pointer: right turns it to the right (the camera goes round to the left), down tips its top
	// toward the viewer (the camera goes up)
	orientation.Heading -= (float)delta.x() / radius;
	orientation.Pitch = std::max(-halfPi, std::min(halfPi, orientation.Pitch - (float)delta.y() / radius));
	const NLMISC::CVector pivot = navigation.target();
	navigation.setMatrix(NavCube::cameraAt(NavCube::rotationOf(orientation), pivot, navigation.targetDistance()));
	navigation.setTarget(pivot);
	m_Core.updateFrustum();
}

void CNavCubeControl::release(const QPointF &pixel)
{
	if (!m_Pressed)
		return;
	const bool dragged = m_Dragging;
	const SCubeHit pressedHit = m_PressHit;
	m_Pressed = false;
	m_Dragging = false;
	if (dragged)
	{
		m_Core.navigation().endHostGesture();
	}
	else
	{
		// within the slop of the press: a click on what was pressed, whatever the cube turned under a pointer held still
		if (pressedHit.Kind == SCubeHit::Home)
			turnHome();
		else
			turnTo(pressedHit.Target);
	}
	m_HasPointer = true;
	m_Pointer = pixel;
	updateHover();
}

void CNavCubeControl::cancel()
{
	if (m_Dragging)
		m_Core.navigation().endHostGesture();
	m_Pressed = false;
	m_Dragging = false;
}

bool CNavCubeControl::turnHoldsCamera() const
{
	// the listener counts every move of its own (a drag, the wheel, a framing, the view history, even one back to the same
	// place); the turn's are not counted, and a camera set from outside is told by the matrix
	const NL3D::CNavMouseListener &navigation = m_Core.navigation();
	return navigation.viewSerial() == m_LastSerial && sameMatrix(navigation.getViewMatrix(), m_LastSet);
}

void CNavCubeControl::turnTo(const SCubeView &view, bool animated)
{
	if (!view.valid())
		return;
	NL3D::CNavMouseListener &navigation = m_Core.navigation();
	startTurn(NavCube::viewRotation(view), navigation.target(), navigation.targetDistance(), animated);
}

void CNavCubeControl::turnHome(bool animated)
{
	NLMISC::CMatrix camera;
	NLMISC::CVector target;
	m_Core.homeView(camera, target);
	NLMISC::CMatrix rotation;
	rotation.identity();
	rotation.setRot(camera.getI(), camera.getJ(), camera.getK(), true);
	startTurn(rotation, target, (target - camera.getPos()) * camera.getJ(), animated);
}

void CNavCubeControl::startTurn(const NLMISC::CMatrix &rotation, const NLMISC::CVector &pivot, float distance, bool animated)
{
	NL3D::CNavMouseListener &navigation = m_Core.navigation();
	// a turn that another navigation took over is over
	if (m_Turning && !turnHoldsCamera())
		m_Turning = false;
	// a turn to where the view is is none, and no step of the view history
	const NLMISC::CMatrix &camera = navigation.getViewMatrix();
	const float tolerance = 1e-5f * std::max(1.f, distance);
	if (!m_Turning && (camera.getI() - rotation.getI()).norm() < 1e-5f && (camera.getJ() - rotation.getJ()).norm() < 1e-5f
	    && (camera.getK() - rotation.getK()).norm() < 1e-5f && (navigation.target() - pivot).norm() < tolerance
	    && fabsf(navigation.targetDistance() - distance) < tolerance)
		return;
	// one step of the view history for a turn, whatever turns follow it before it ends
	if (!m_Turning)
		navigation.pushViewState();
	m_From = NavCube::orientationOf(navigation.getViewMatrix());
	m_To = NavCube::orientationOf(rotation);
	m_ToRotation = rotation;
	m_FromPivot = navigation.target();
	m_ToPivot = pivot;
	m_FromDistance = std::max(navigation.targetDistance(), 1e-6f);
	m_ToDistance = std::max(distance, 1e-6f);
	m_TurnDuration = animated ? m_TurnMilliseconds : 0;
	if (m_TurnDuration <= 0)
	{
		m_Turning = false;
		applyTurn(1.f);
		return;
	}
	m_Turning = true;
	m_TurnClock.start();
	// the camera as it is now is the turn's: a navigation before the next frame ends the turn
	m_LastSet = navigation.getViewMatrix();
	m_LastSerial = navigation.viewSerial();
}

void CNavCubeControl::applyTurn(float t)
{
	NL3D::CNavMouseListener &navigation = m_Core.navigation();
	const float eased = NavCube::ease(t);
	const NLMISC::CMatrix rotation = t >= 1.f ? m_ToRotation : NavCube::rotationOf(NavCube::interpolate(m_From, m_To, eased));
	const NLMISC::CVector pivot = t >= 1.f ? m_ToPivot : m_FromPivot + (m_ToPivot - m_FromPivot) * eased;
	// the distance changes by the same ratio each step (a home turn from far away or close up)
	const float distance = t >= 1.f ? m_ToDistance : m_FromDistance * powf(m_ToDistance / m_FromDistance, eased);
	navigation.setMatrix(NavCube::cameraAt(rotation, pivot, distance));
	navigation.setTarget(pivot);
	m_LastSet = navigation.getViewMatrix();
	m_LastSerial = navigation.viewSerial();
	m_Core.updateFrustum();
}

void CNavCubeControl::step()
{
	if (!m_Turning)
		return;
	if (!turnHoldsCamera())
	{
		m_Turning = false;
		return;
	}
	const float t = m_TurnDuration > 0 ? (float)m_TurnClock.elapsed() / (float)m_TurnDuration : 1.f;
	applyTurn(std::min(t, 1.f));
	if (t >= 1.f)
		m_Turning = false;
}

void CNavCubeControl::beforeFrame(const QPalette &palette)
{
	step();
	// painted again and handed to the core where they changed
	refresh(palette);
}

QImage CNavCubeControl::picture(const QPalette &palette, QPoint &place)
{
	refresh(palette);
	if (!m_PictureValid)
		return QImage();
	place = QPoint((int)m_PictureLeft, (int)m_PictureTop);
	return m_Picture;
}

QImage CNavCubeControl::axesPicture(const QPalette &palette, QPoint &place)
{
	refresh(palette);
	if (!m_AxesValid)
		return QImage();
	place = QPoint((int)m_AxesLeft, (int)m_AxesTop);
	return m_AxesPicture;
}

void CNavCubeControl::refresh(const QPalette &palette)
{
	updateLayout();
	refreshCube(palette);
	refreshAxes();
}

void CNavCubeControl::refreshAxes()
{
	if (!m_AxesShown || !m_Layout.axesShown())
	{
		if (m_AxesValid)
			m_Core.clearOverlay(CViewportCore::OverlayAxes);
		m_AxesValid = false;
		return;
	}
	// turned as the camera in their corner of the view
	const bool same = m_AxesValid && sameMatrix(m_AxesRotation, m_Layout.rotation()) && m_AxesLeft == m_Layout.axesLeft() && m_AxesTop == m_Layout.axesTop()
	    && m_AxesSize == m_Layout.axesSize();
	if (same)
		return;
	m_AxesPicture = paintAxes(m_Layout);
	m_AxesValid = true;
	m_AxesRotation = m_Layout.rotation();
	m_AxesLeft = m_Layout.axesLeft();
	m_AxesTop = m_Layout.axesTop();
	m_AxesSize = m_Layout.axesSize();
	const QImage rgba = m_AxesPicture.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
	m_Core.setOverlay(CViewportCore::OverlayAxes, rgba.constBits(), (uint32)rgba.width(), (uint32)rgba.height(), (uint32)rgba.bytesPerLine(), (sint32)m_AxesLeft,
	    (sint32)m_AxesTop);
}

void CNavCubeControl::refreshCube(const QPalette &palette)
{
	if (!m_Shown || !m_Layout.shown())
	{
		if (m_PictureValid)
			m_Core.clearOverlay(CViewportCore::OverlayCube);
		m_PictureValid = false;
		return;
	}
	updateHover();
	// what is shown lit: the part pressed while the press is a click, else the part under the pointer; nothing while the
	// view orbits
	SCubeHit shownHit;
	bool pressed = false;
	if (m_Pressed && !m_Dragging)
	{
		shownHit = m_PressHit;
		pressed = true;
	}
	else if (!m_Pressed)
	{
		shownHit = m_Hover;
	}
	const bool same = m_PictureValid && sameMatrix(m_PictureRotation, m_Layout.rotation()) && m_PictureLeft == m_Layout.left() && m_PictureTop == m_Layout.top()
	    && m_PictureSize == m_Layout.size() && m_PictureHit == shownHit && m_PicturePressed == pressed && m_PicturePalette == palette.cacheKey();
	if (same)
		return;
	m_Picture = paint(m_Layout, shownHit, pressed, palette);
	m_PictureValid = true;
	m_PictureRotation = m_Layout.rotation();
	m_PictureLeft = m_Layout.left();
	m_PictureTop = m_Layout.top();
	m_PictureSize = m_Layout.size();
	m_PictureHit = shownHit;
	m_PicturePressed = pressed;
	m_PicturePalette = palette.cacheKey();
	// to the core, which draws it over the frames that go to the screen
	const QImage rgba = m_Picture.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
	m_Core.setOverlay(CViewportCore::OverlayCube, rgba.constBits(), (uint32)rgba.width(), (uint32)rgba.height(), (uint32)rgba.bytesPerLine(), (sint32)m_PictureLeft,
	    (sint32)m_PictureTop);
}

QImage CNavCubeControl::paint(const CNavCubeLayout &layout, const SCubeHit &hover, bool pressed, const QPalette &palette)
{
	const int size = (int)layout.size();
	if (size <= 0)
		return QImage();
	QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setRenderHint(QPainter::TextAntialiasing);
	const QTransform base = QTransform::fromTranslate(-layout.left(), -layout.top());
	const SLook look = lookOf(palette);
	const QFont font = labelFont(layout.halfSide());

	// the faces turned to the camera, which do not overlap
	QPainterPath silhouette;
	for (uint f = 0; f < CNavCubeLayout::faceCount(); ++f)
	{
		if (layout.face(f).Facing <= 0.002f)
			continue;
		paintFace(painter, layout, f, look, font, hover, pressed, base);
		QPainterPath polygon;
		polygon.addPolygon(facePolygon(layout.face(f)));
		polygon.closeSubpath();
		silhouette = silhouette.united(polygon);
	}
	painter.setTransform(base);
	const float unit = layout.unit();
	// the edges between the faces, then the outer edge, from the face's colour at the top to a dark shade at the bottom
	painter.setBrush(Qt::NoBrush);
	QColor between = look.Edge;
	between.setAlphaF(0.55f);
	painter.setPen(QPen(between, 0.9 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	for (uint f = 0; f < CNavCubeLayout::faceCount(); ++f)
	{
		if (layout.face(f).Facing > 0.002f)
			painter.drawPolygon(facePolygon(layout.face(f)));
	}
	const QRectF bounds = silhouette.boundingRect();
	QLinearGradient edge(QPointF(0.0, bounds.top()), QPointF(0.0, bounds.bottom()));
	edge.setColorAt(0.0, shaded(look.Edge, 22));
	edge.setColorAt(1.0, look.Edge);
	painter.setPen(QPen(QBrush(edge), 1.2 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	painter.drawPath(silhouette.simplified());

	paintHome(painter, layout, look, hover, pressed);
	painter.end();
	return image;
}

QImage CNavCubeControl::paintAxes(const CNavCubeLayout &layout, int border)
{
	const int size = (int)layout.axesSize();
	if (size <= 0)
		return QImage();
	border = std::max(0, border);
	QImage image(size + 2 * border, size + 2 * border, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setRenderHint(QPainter::TextAntialiasing);
	painter.setTransform(QTransform::fromTranslate(border - layout.axesLeft(), border - layout.axesTop()));
	drawAxes(painter, layout);
	painter.end();
	return image;
}

int CNavCubeControl::labelPixelSize(float halfSide)
{
	QFont font;
	font.setBold(true);
	font.setPixelSize(100);
	const QFontMetricsF metrics(font);
	qreal widest = 1.0;
	for (const char *label : s_FaceLabels)
		widest = std::max(widest, metrics.horizontalAdvance(QString::fromLatin1(label)));
	return std::max(4, (int)std::floor(100.0 * (1.6 * halfSide) / widest));
}

QString CNavCubeControl::toolTip(const SCubeHit &hit)
{
	if (hit.Kind == SCubeHit::Home)
		return "Home view: the whole scene from above the front left (Home)";
	if (hit.Kind != SCubeHit::View)
		return QString();
	QString label = QString::fromStdString(NavCube::viewLabel(hit.Target));
	if (!label.isEmpty())
		label[0] = label[0].toLower();
	return QString("Turn to the %1 view; drag to orbit").arg(label);
}
