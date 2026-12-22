/**
 * \file icons.cpp
 * \brief The icons of the editor, painted from code in the glossy style of the service dashboard.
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

#include "icons.h"

#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRadialGradient>

#include <cmath>

namespace {

/// The blue of the Fugue control icons.
const QColor s_ControlBlue(0x43, 0x91, 0xCD);
const QColor s_Slate(0x3C, 0x50, 0x6A);
const QColor s_RevertOrange(0xD9, 0x82, 0x2B);
const QColor s_DiskBlue(0x3F, 0x6F, 0xB5);
const QColor s_Metal(0xC4, 0xCB, 0xD4);
const QColor s_Paper(0xF0, 0xF2, 0xF5);
const QColor s_BulbYellow(0xF2, 0xC2, 0x30);
const QColor s_FolderYellow(0xE8, 0xB5, 0x3A);
const QColor s_CubeBlue(0x5B, 0x86, 0xC2);
const QColor s_DirtyOrange(0xE0, 0x90, 0x10);
const QColor s_FailedRed(0xD0, 0x30, 0x30);
const QColor s_MaterialGreen(0x2F, 0xA3, 0x7A);

/// The sizes every toolbar and list icon is painted at.
const int s_IconSizes[] = { 16, 20, 24, 32, 48 };

typedef QPixmap (*TPaint)(int size);

/// A shade of a base colour: lightness and saturation moved by the given percentages.
QColor shade(const QColor &base, int lightness, int saturation = 0)
{
	int h, s, l, a;
	base.getHsl(&h, &s, &l, &a);
	s = qBound(0, s + saturation * 255 / 100, 255);
	l = qBound(0, l + lightness * 255 / 100, 255);
	return QColor::fromHsl(h, s, l, a);
}

/// Paints a shape the way the Fugue icons are drawn: a glossy fill that is pale at the top, a shade
/// darker through the middle and bright and saturated at the bottom; a one pixel highlight ring
/// just inside the edge; and a one pixel outer edge that runs from the base colour at the top to a
/// dark shade at the bottom, which keeps the small icons sharp against the background.
void paintGlossy(QPainter &painter, const QPainterPath &shape, const QColor &base, qreal unit)
{
	const QRectF bounds = shape.boundingRect();
	const QPointF top(bounds.center().x(), bounds.top());
	const QPointF bottom(bounds.center().x(), bounds.bottom());

	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);

	QLinearGradient fill(top, bottom);
	fill.setColorAt(0.0, shade(base, 15));
	fill.setColorAt(0.45, shade(base, -2));
	fill.setColorAt(0.55, shade(base, 0, 15));
	fill.setColorAt(1.0, shade(base, 8, 20));
	painter.setBrush(fill);
	painter.drawPath(shape);

	// the inner highlight ring, one unit inside the edge
	QPainterPathStroker inner;
	inner.setWidth(unit);
	QLinearGradient ring(top, bottom);
	ring.setColorAt(0.0, shade(base, 28, 10));
	ring.setColorAt(0.5, shade(base, 14, 10));
	ring.setColorAt(1.0, shade(base, 10, 25));
	painter.setBrush(ring);
	QPainterPathStroker insetStroker;
	insetStroker.setWidth(unit * 2);
	QPainterPath insetArea = shape.subtracted(insetStroker.createStroke(shape));
	painter.drawPath(inner.createStroke(insetArea).intersected(shape));

	// the outer edge
	QPainterPathStroker edge;
	edge.setWidth(unit);
	QLinearGradient edgeColor(top, bottom);
	QColor edgeTop = shade(base, 2);
	edgeTop.setAlphaF(0.85f);
	QColor edgeBottom = shade(base, -22);
	edgeBottom.setAlphaF(0.9f);
	edgeColor.setColorAt(0.0, edgeTop);
	edgeColor.setColorAt(1.0, edgeBottom);
	painter.setBrush(edgeColor);
	painter.drawPath(edge.createStroke(shape).intersected(shape));
}

QPixmap blank(int size)
{
	QPixmap pixmap(size, size);
	pixmap.fill(Qt::transparent);
	return pixmap;
}

QIcon iconOf(TPaint paint)
{
	QIcon icon;
	for (int size : s_IconSizes)
		icon.addPixmap(paint(size));
	return icon;
}

/// A curved band along a circle with an arrow head at its end; angles in degrees, counter clockwise
/// from three o'clock, a negative sweep runs clockwise.
QPainterPath arcArrow(const QPointF &centre, qreal radius, qreal startDegrees, qreal sweepDegrees, qreal width, qreal headLength,
    qreal headWidth)
{
	const QRectF circle(centre.x() - radius, centre.y() - radius, radius * 2, radius * 2);
	QPainterPath arc;
	arc.arcMoveTo(circle, startDegrees);
	arc.arcTo(circle, startDegrees, sweepDegrees);
	QPainterPathStroker stroker;
	stroker.setWidth(width);
	stroker.setCapStyle(Qt::FlatCap);
	QPainterPath band = stroker.createStroke(arc);

	const qreal end = (startDegrees + sweepDegrees) * 3.14159265358979323846 / 180.0;
	const QPointF tip(centre.x() + radius * std::cos(end), centre.y() - radius * std::sin(end));
	const qreal sense = sweepDegrees >= 0 ? 1.0 : -1.0;
	const QPointF along(-sense * std::sin(end), -sense * std::cos(end));
	const QPointF across(std::cos(end), -std::sin(end));
	QPainterPath head;
	head.moveTo(tip + along * headLength);
	head.lineTo(tip - along * (0.2 * headLength) + across * (headWidth * 0.5));
	head.lineTo(tip - along * (0.2 * headLength) - across * (headWidth * 0.5));
	head.closeSubpath();
	return band.united(head).simplified();
}

QPixmap paintUndoArrow(int size, bool mirror)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	if (mirror)
	{
		painter.translate(size, 0);
		painter.scale(-1, 1);
	}
	const QPainterPath shape = arcArrow(QPointF(8.8 * unit, 9.8 * unit), 4.6 * unit, -35, 215, 2.8 * unit, 3.8 * unit, 6.2 * unit);
	paintGlossy(painter, shape, s_ControlBlue, unit);
	return pixmap;
}

QPixmap paintUndo(int size)
{
	return paintUndoArrow(size, false);
}

QPixmap paintRedo(int size)
{
	return paintUndoArrow(size, true);
}

QPixmap paintRevert(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	const QPainterPath shape = arcArrow(QPointF(8 * unit, 8.6 * unit), 4.8 * unit, 125, -305, 2.6 * unit, 3.6 * unit, 6 * unit);
	paintGlossy(painter, shape, s_RevertOrange, unit);
	return pixmap;
}

/// A floppy disk in a square of the given side, at the given place; the place and the side in pixels, the parts of the
/// disk in thirteenths of the side, the outlines by the icon unit.
void paintDisk(QPainter &painter, qreal x, qreal y, qreal side, qreal unit)
{
	// a thirteenth of the side, in pixels (the side already has the size of the icon in it)
	const qreal s = side / 13.0;
	QPainterPath body;
	body.addRoundedRect(QRectF(x, y, side, side), 1.2 * s, 1.2 * s);
	paintGlossy(painter, body, s_DiskBlue, unit);

	QPainterPath shutter;
	shutter.addRect(QRectF(x + 3 * s, y + 0.6 * s, 7 * s, 4.2 * s));
	paintGlossy(painter, shutter, s_Metal, unit * 0.7);
	painter.setBrush(shade(s_DiskBlue, -20));
	painter.drawRect(QRectF(x + 7.6 * s, y + 1.4 * s, 1.5 * s, 2.6 * s));

	QPainterPath label;
	label.addRoundedRect(QRectF(x + 2 * s, y + 6.6 * s, 9 * s, 5.6 * s), 0.6 * s, 0.6 * s);
	paintGlossy(painter, label, s_Paper, unit * 0.7);
	painter.setBrush(QColor(0x9A, 0xA6, 0xB8));
	painter.drawRect(QRectF(x + 3.2 * s, y + 8.2 * s, 6.6 * s, 0.7 * s));
	painter.drawRect(QRectF(x + 3.2 * s, y + 10.0 * s, 6.6 * s, 0.7 * s));
}

QPixmap paintSave(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	paintDisk(painter, 1.5 * unit, 1.5 * unit, 13 * unit, unit);
	return pixmap;
}

QPixmap paintSaveAll(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	paintDisk(painter, 0.5 * unit, 0.5 * unit, 10 * unit, unit);
	paintDisk(painter, 5.5 * unit, 5.5 * unit, 10 * unit, unit);
	return pixmap;
}

QPixmap paintFrame(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	// four corner brackets around a box
	QPainterPath brackets;
	const qreal arm = 4.2 * unit, bar = 1.7 * unit, lo = 0.8 * unit, hi = 15.2 * unit;
	brackets.addRect(QRectF(lo, lo, arm, bar));
	brackets.addRect(QRectF(lo, lo, bar, arm));
	brackets.addRect(QRectF(hi - arm, lo, arm, bar));
	brackets.addRect(QRectF(hi - bar, lo, bar, arm));
	brackets.addRect(QRectF(lo, hi - bar, arm, bar));
	brackets.addRect(QRectF(lo, hi - arm, bar, arm));
	brackets.addRect(QRectF(hi - arm, hi - bar, arm, bar));
	brackets.addRect(QRectF(hi - bar, hi - arm, bar, arm));
	paintGlossy(painter, brackets.simplified(), s_Slate, unit * 0.6);
	QPainterPath box;
	box.addRoundedRect(QRectF(4.5 * unit, 4.5 * unit, 7 * unit, 7 * unit), unit, unit);
	paintGlossy(painter, box, s_ControlBlue, unit);
	return pixmap;
}

QPixmap paintBackground(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath panel;
	panel.addRoundedRect(QRectF(1.5 * unit, 1.5 * unit, 13 * unit, 13 * unit), 1.5 * unit, 1.5 * unit);
	paintGlossy(painter, panel, QColor(0x8A, 0x90, 0x98), unit);
	// a checker, as behind a transparent sample
	painter.setClipPath(panel);
	painter.setBrush(QColor(0x40, 0x44, 0x4A, 0xB0));
	const qreal cell = 13 * unit / 4;
	for (int y = 0; y < 4; ++y)
	{
		for (int x = 0; x < 4; ++x)
		{
			if ((x + y) & 1)
				painter.drawRect(QRectF(1.5 * unit + x * cell, 1.5 * unit + y * cell, cell, cell));
		}
	}
	return pixmap;
}

QPixmap paintLighting(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath base;
	base.addRoundedRect(QRectF(5.3 * unit, 10.6 * unit, 5.4 * unit, 4.4 * unit), 0.8 * unit, 0.8 * unit);
	paintGlossy(painter, base, QColor(0x8C, 0x93, 0x9C), unit);
	QPainterPath bulb;
	bulb.addEllipse(QRectF(2.5 * unit, 0.8 * unit, 11 * unit, 11 * unit));
	paintGlossy(painter, bulb, s_BulbYellow, unit);
	return pixmap;
}

QPixmap paintFolder(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath back;
	back.moveTo(1 * unit, 2.5 * unit);
	back.lineTo(6 * unit, 2.5 * unit);
	back.lineTo(7.5 * unit, 4 * unit);
	back.lineTo(15 * unit, 4 * unit);
	back.lineTo(15 * unit, 13.5 * unit);
	back.lineTo(1 * unit, 13.5 * unit);
	back.closeSubpath();
	paintGlossy(painter, back, shade(s_FolderYellow, -8), unit);
	QPainterPath front;
	front.addRoundedRect(QRectF(1 * unit, 6 * unit, 14 * unit, 7.5 * unit), 0.6 * unit, 0.6 * unit);
	paintGlossy(painter, front, s_FolderYellow, unit);
	return pixmap;
}

QPixmap paintCube(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	const QPointF top(8 * unit, 1 * unit), left(1.8 * unit, 4.4 * unit), right(14.2 * unit, 4.4 * unit), centre(8 * unit, 7.8 * unit),
	    leftBottom(1.8 * unit, 11.6 * unit), rightBottom(14.2 * unit, 11.6 * unit), bottom(8 * unit, 15 * unit);
	QPainterPath topFace;
	topFace.moveTo(top);
	topFace.lineTo(right);
	topFace.lineTo(centre);
	topFace.lineTo(left);
	topFace.closeSubpath();
	QPainterPath leftFace;
	leftFace.moveTo(left);
	leftFace.lineTo(centre);
	leftFace.lineTo(bottom);
	leftFace.lineTo(leftBottom);
	leftFace.closeSubpath();
	QPainterPath rightFace;
	rightFace.moveTo(centre);
	rightFace.lineTo(right);
	rightFace.lineTo(rightBottom);
	rightFace.lineTo(bottom);
	rightFace.closeSubpath();
	paintGlossy(painter, leftFace, s_CubeBlue, unit * 0.8);
	paintGlossy(painter, rightFace, shade(s_CubeBlue, -14), unit * 0.8);
	paintGlossy(painter, topFace, shade(s_CubeBlue, 16), unit * 0.8);
	return pixmap;
}

QPixmap paintBadged(int size, const QColor &badge)
{
	QPixmap pixmap = paintCube(size);
	QPainter painter(&pixmap);
	const int side = qMax(6, size * 9 / 16);
	painter.drawPixmap(size - side, size - side, Icons::light(badge, side));
	return pixmap;
}

QPixmap paintDirty(int size)
{
	return paintBadged(size, s_DirtyOrange);
}

QPixmap paintFailed(int size)
{
	return paintBadged(size, s_FailedRed);
}

QPixmap paintLoading(int size)
{
	return paintBadged(size, s_ControlBlue);
}

QPixmap paintPlay(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath triangle;
	triangle.moveTo(3.5 * unit, 1.8 * unit);
	triangle.lineTo(14 * unit, 8 * unit);
	triangle.lineTo(3.5 * unit, 14.2 * unit);
	triangle.closeSubpath();
	paintGlossy(painter, triangle, s_MaterialGreen, unit);
	return pixmap;
}

/// A cube of a colour in a box of the icon, in icon units.
void paintCubeAt(QPainter &painter, const QRectF &box, const QColor &colour, qreal unit)
{
	const qreal x = box.left(), y = box.top(), w = box.width(), h = box.height();
	const QPointF top(x + w * 0.5, y), left(x, y + h * 0.22), right(x + w, y + h * 0.22), centre(x + w * 0.5, y + h * 0.45),
	    leftBottom(x, y + h * 0.78), rightBottom(x + w, y + h * 0.78), bottom(x + w * 0.5, y + h);
	QPainterPath topFace;
	topFace.moveTo(top);
	topFace.lineTo(right);
	topFace.lineTo(centre);
	topFace.lineTo(left);
	topFace.closeSubpath();
	QPainterPath leftFace;
	leftFace.moveTo(left);
	leftFace.lineTo(centre);
	leftFace.lineTo(bottom);
	leftFace.lineTo(leftBottom);
	leftFace.closeSubpath();
	QPainterPath rightFace;
	rightFace.moveTo(centre);
	rightFace.lineTo(right);
	rightFace.lineTo(rightBottom);
	rightFace.lineTo(bottom);
	rightFace.closeSubpath();
	paintGlossy(painter, leftFace, colour, unit * 0.8);
	paintGlossy(painter, rightFace, shade(colour, -14), unit * 0.8);
	paintGlossy(painter, topFace, shade(colour, 16), unit * 0.8);
}

/// The material sample of the application icon, a shaded ball, in a box of the icon.
void paintBall(QPainter &painter, const QRectF &ball, const QColor &colour, qreal unit)
{
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	QRadialGradient shading(ball.topLeft() + QPointF(ball.width() * 0.33, ball.height() * 0.3), ball.width() * 0.75,
	    ball.topLeft() + QPointF(ball.width() * 0.29, ball.height() * 0.27));
	shading.setColorAt(0.0, shade(colour, 32));
	shading.setColorAt(0.45, colour);
	shading.setColorAt(1.0, shade(colour, -24));
	painter.setBrush(shading);
	painter.drawEllipse(ball);
	QRadialGradient highlight(ball.topLeft() + QPointF(ball.width() * 0.3, ball.height() * 0.28), ball.width() * 0.22);
	highlight.setColorAt(0.0, QColor(255, 255, 255, 230));
	highlight.setColorAt(1.0, QColor(255, 255, 255, 0));
	painter.setBrush(highlight);
	painter.drawEllipse(QRectF(ball.left() + ball.width() * 0.1, ball.top() + ball.height() * 0.08, ball.width() * 0.42, ball.height() * 0.42));
	painter.setPen(QPen(shade(colour, -30), qMax(1.0, 0.35 * unit)));
	painter.setBrush(Qt::NoBrush);
	painter.drawEllipse(ball);
}

const QColor s_Bone(0xE6, 0xDA, 0xB4);
const QColor s_HelperGrey(0x9A, 0xA4, 0xAE);
const QColor s_LensBlue(0x3A, 0x7E, 0xC8);
const QColor s_TargetRed(0xD0, 0x3A, 0x30);
const QColor s_FlareGold(0xF0, 0xB0, 0x30);
const QColor s_SplineOrange(0xE0, 0x80, 0x20);
const QColor s_PatchGreen(0x5C, 0xA8, 0x48);

QPixmap paintKindMesh(int size)
{
	return paintCube(size);
}

QPixmap paintKindPatch(int size)
{
	// a curved surface with its patch lines
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath surface;
	surface.moveTo(1.2 * unit, 10.5 * unit);
	surface.cubicTo(4 * unit, 6.5 * unit, 9 * unit, 9.5 * unit, 11.5 * unit, 3.5 * unit);
	surface.lineTo(14.8 * unit, 6.2 * unit);
	surface.cubicTo(12.5 * unit, 12 * unit, 7.5 * unit, 9.5 * unit, 4.5 * unit, 14 * unit);
	surface.closeSubpath();
	paintGlossy(painter, surface, s_PatchGreen, unit);
	painter.setPen(QPen(shade(s_PatchGreen, -25), qMax(1.0, 0.5 * unit)));
	painter.setBrush(Qt::NoBrush);
	painter.drawLine(QPointF(5.4 * unit, 7.9 * unit), QPointF(8.4 * unit, 11.4 * unit));
	painter.drawLine(QPointF(9.2 * unit, 6.6 * unit), QPointF(12.6 * unit, 9.3 * unit));
	return pixmap;
}

QPixmap paintKindShape(int size)
{
	// a spline with its two handles
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath curve;
	curve.moveTo(2.2 * unit, 12.8 * unit);
	curve.cubicTo(2.5 * unit, 4.5 * unit, 13.5 * unit, 11.5 * unit, 13.8 * unit, 3.2 * unit);
	QPainterPathStroker stroker;
	stroker.setWidth(2.4 * unit);
	stroker.setCapStyle(Qt::RoundCap);
	paintGlossy(painter, stroker.createStroke(curve).simplified(), s_SplineOrange, unit * 0.7);
	for (const QPointF &at : { QPointF(2.2 * unit, 12.8 * unit), QPointF(13.8 * unit, 3.2 * unit) })
	{
		QPainterPath handle;
		handle.addRect(QRectF(at.x() - 1.6 * unit, at.y() - 1.6 * unit, 3.2 * unit, 3.2 * unit));
		paintGlossy(painter, handle, s_Slate, unit * 0.6);
	}
	return pixmap;
}

QPixmap paintKindCamera(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath body;
	body.addRoundedRect(QRectF(0.8 * unit, 4.5 * unit, 10.2 * unit, 8 * unit), 1.4 * unit, 1.4 * unit);
	paintGlossy(painter, body, s_Slate, unit);
	QPainterPath cone;
	cone.moveTo(10.6 * unit, 7.2 * unit);
	cone.lineTo(15.2 * unit, 4.8 * unit);
	cone.lineTo(15.2 * unit, 12.2 * unit);
	cone.lineTo(10.6 * unit, 9.8 * unit);
	cone.closeSubpath();
	paintGlossy(painter, cone, shade(s_Slate, 10), unit * 0.8);
	QPainterPath lens;
	lens.addEllipse(QRectF(3 * unit, 6.3 * unit, 4.4 * unit, 4.4 * unit));
	paintGlossy(painter, lens, s_LensBlue, unit * 0.7);
	return pixmap;
}

QPixmap paintKindHelper(int size)
{
	// a dummy: a grey box
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	paintCubeAt(painter, QRectF(2.2 * unit, 2 * unit, 11.6 * unit, 12.4 * unit), s_HelperGrey, unit);
	return pixmap;
}

QPixmap paintKindBone(int size)
{
	// a bone: a shaft between two knobbed ends, along the diagonal
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath bone;
	QPainterPath shaft;
	shaft.moveTo(4.2 * unit, 11.8 * unit);
	shaft.lineTo(11.8 * unit, 4.2 * unit);
	QPainterPathStroker stroker;
	stroker.setWidth(2.6 * unit);
	stroker.setCapStyle(Qt::FlatCap);
	bone = stroker.createStroke(shaft);
	for (const QPointF &at : { QPointF(2.4 * unit, 11.2 * unit), QPointF(4.8 * unit, 13.6 * unit), QPointF(11.2 * unit, 2.4 * unit), QPointF(13.6 * unit, 4.8 * unit) })
	{
		QPainterPath knob;
		knob.addEllipse(at, 2.1 * unit, 2.1 * unit);
		bone = bone.united(knob);
	}
	paintGlossy(painter, bone.simplified(), s_Bone, unit);
	return pixmap;
}

QPixmap paintKindParticles(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	const struct
	{
		qreal X, Y, R;
	} dots[] = { { 4, 11.5, 2.6 }, { 9.5, 12.2, 1.9 }, { 7.4, 6.8, 2.3 }, { 12.6, 6.6, 1.6 }, { 3.6, 4.2, 1.4 }, { 10.2, 2.6, 1.2 } };
	for (const auto &dot : dots)
	{
		QPainterPath shape;
		shape.addEllipse(QPointF(dot.X * unit, dot.Y * unit), dot.R * unit, dot.R * unit);
		paintGlossy(painter, shape, s_FlareGold, unit * 0.6);
	}
	return pixmap;
}

QPixmap paintKindTarget(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath outer;
	outer.addEllipse(QRectF(1 * unit, 1 * unit, 14 * unit, 14 * unit));
	paintGlossy(painter, outer, s_TargetRed, unit);
	QPainterPath ring;
	ring.addEllipse(QRectF(3.6 * unit, 3.6 * unit, 8.8 * unit, 8.8 * unit));
	paintGlossy(painter, ring, s_Paper, unit * 0.7);
	QPainterPath centre;
	centre.addEllipse(QRectF(5.9 * unit, 5.9 * unit, 4.2 * unit, 4.2 * unit));
	paintGlossy(painter, centre, s_TargetRed, unit * 0.6);
	return pixmap;
}

QPixmap paintKindXRef(int size)
{
	// the object of another file: a cube with a link arrow
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	paintCubeAt(painter, QRectF(0.8 * unit, 0.8 * unit, 11 * unit, 11.5 * unit), s_CubeBlue, unit);
	QPainterPath arrow;
	arrow.moveTo(8.2 * unit, 15.2 * unit);
	arrow.lineTo(8.2 * unit, 11.4 * unit);
	arrow.lineTo(6.6 * unit, 11.4 * unit);
	arrow.lineTo(11.4 * unit, 7.2 * unit);
	arrow.lineTo(15.4 * unit, 11.4 * unit);
	arrow.lineTo(13.8 * unit, 11.4 * unit);
	arrow.lineTo(13.8 * unit, 15.2 * unit);
	arrow.closeSubpath();
	paintGlossy(painter, arrow, s_MaterialGreen, unit * 0.7);
	return pixmap;
}

QPixmap paintKindNelObject(int size)
{
	// a NeL object (a flare, a PACS primitive): a four pointed star
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath star;
	const QPointF c(8 * unit, 8 * unit);
	for (int i = 0; i < 8; ++i)
	{
		const qreal angle = i * 3.14159265358979323846 / 4.0 - 3.14159265358979323846 / 2.0;
		const qreal radius = (i % 2 == 0 ? 7.2 : 2.4) * unit;
		const QPointF at(c.x() + radius * std::cos(angle), c.y() + radius * std::sin(angle));
		if (i == 0)
			star.moveTo(at);
		else
			star.lineTo(at);
	}
	star.closeSubpath();
	paintGlossy(painter, star, s_FlareGold, unit);
	return pixmap;
}

QPixmap paintKindPlain(int size)
{
	// a node that holds nothing (a transform of an import): a small diamond
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath diamond;
	diamond.moveTo(8 * unit, 2.5 * unit);
	diamond.lineTo(13.5 * unit, 8 * unit);
	diamond.lineTo(8 * unit, 13.5 * unit);
	diamond.lineTo(2.5 * unit, 8 * unit);
	diamond.closeSubpath();
	paintGlossy(painter, diamond, s_HelperGrey, unit);
	return pixmap;
}

QPixmap paintKindOther(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath shape;
	shape.addRoundedRect(QRectF(3 * unit, 3 * unit, 10 * unit, 10 * unit), 2 * unit, 2 * unit);
	paintGlossy(painter, shape, s_HelperGrey, unit);
	painter.setPen(QPen(shade(s_HelperGrey, -35), qMax(1.0, 0.9 * unit)));
	QFont font;
	font.setPixelSize(qMax(6, (int)(8 * unit)));
	font.setBold(true);
	painter.setFont(font);
	painter.drawText(QRectF(3 * unit, 3 * unit, 10 * unit, 10 * unit), Qt::AlignCenter, "?");
	return pixmap;
}

QPixmap paintPrimitive(int size)
{
	// a triangle of a mesh
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath triangle;
	triangle.moveTo(8 * unit, 2 * unit);
	triangle.lineTo(14.2 * unit, 13.5 * unit);
	triangle.lineTo(1.8 * unit, 13.5 * unit);
	triangle.closeSubpath();
	paintGlossy(painter, triangle, shade(s_CubeBlue, 8), unit);
	return pixmap;
}

QPixmap paintEye(int size, bool open)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath almond;
	almond.moveTo(0.8 * unit, 8 * unit);
	almond.cubicTo(4 * unit, 2.6 * unit, 12 * unit, 2.6 * unit, 15.2 * unit, 8 * unit);
	almond.cubicTo(12 * unit, 13.4 * unit, 4 * unit, 13.4 * unit, 0.8 * unit, 8 * unit);
	almond.closeSubpath();
	paintGlossy(painter, almond, open ? s_Paper : QColor(0xB8, 0xBC, 0xC2), unit);
	QPainterPath iris;
	iris.addEllipse(QRectF(5 * unit, 5 * unit, 6 * unit, 6 * unit));
	paintGlossy(painter, iris, open ? s_LensBlue : QColor(0x8A, 0x90, 0x98), unit * 0.7);
	QPainterPath pupil;
	pupil.addEllipse(QRectF(6.9 * unit, 6.9 * unit, 2.2 * unit, 2.2 * unit));
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(20, 24, 30));
	painter.drawPath(pupil);
	if (!open)
	{
		QPainterPath slash;
		slash.moveTo(2 * unit, 14.4 * unit);
		slash.lineTo(14.4 * unit, 2 * unit);
		QPainterPathStroker stroker;
		stroker.setWidth(2.2 * unit);
		stroker.setCapStyle(Qt::RoundCap);
		paintGlossy(painter, stroker.createStroke(slash), s_FailedRed, unit * 0.6);
	}
	return pixmap;
}

QPixmap paintShown(int size)
{
	return paintEye(size, true);
}

QPixmap paintNotShown(int size)
{
	return paintEye(size, false);
}

QPixmap paintKindFilter(int size)
{
	// a funnel
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath funnel;
	funnel.moveTo(1 * unit, 2 * unit);
	funnel.lineTo(15 * unit, 2 * unit);
	funnel.lineTo(9.6 * unit, 8.6 * unit);
	funnel.lineTo(9.6 * unit, 14.4 * unit);
	funnel.lineTo(6.4 * unit, 12.6 * unit);
	funnel.lineTo(6.4 * unit, 8.6 * unit);
	funnel.closeSubpath();
	paintGlossy(painter, funnel, s_ControlBlue, unit);
	return pixmap;
}

QPixmap paintOpen(int size)
{
	// a folder with a file coming out of it
	QPixmap pixmap = paintFolder(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath sheet;
	sheet.addRoundedRect(QRectF(5.5 * unit, 0.8 * unit, 7.5 * unit, 8 * unit), 0.6 * unit, 0.6 * unit);
	paintGlossy(painter, sheet, s_Paper, unit * 0.7);
	QPainterPath front;
	front.addRoundedRect(QRectF(1 * unit, 7.5 * unit, 14 * unit, 6 * unit), 0.6 * unit, 0.6 * unit);
	paintGlossy(painter, front, s_FolderYellow, unit);
	return pixmap;
}

QPixmap paintCloseScene(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath cross;
	QPainterPath a, b;
	a.moveTo(3.5 * unit, 3.5 * unit);
	a.lineTo(12.5 * unit, 12.5 * unit);
	b.moveTo(12.5 * unit, 3.5 * unit);
	b.lineTo(3.5 * unit, 12.5 * unit);
	QPainterPathStroker stroker;
	stroker.setWidth(3.4 * unit);
	stroker.setCapStyle(Qt::RoundCap);
	cross = stroker.createStroke(a).united(stroker.createStroke(b)).simplified();
	paintGlossy(painter, cross, s_FailedRed, unit);
	return pixmap;
}

QPixmap paintAssign(int size)
{
	// the material ball over the cube it goes to
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	paintCubeAt(painter, QRectF(5 * unit, 5 * unit, 10.5 * unit, 10.5 * unit), s_CubeBlue, unit);
	paintBall(painter, QRectF(0.6 * unit, 0.6 * unit, 8.8 * unit, 8.8 * unit), s_MaterialGreen, unit);
	return pixmap;
}

QPixmap paintRemoveMaterial(int size)
{
	// the cube without its ball
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	paintCubeAt(painter, QRectF(1 * unit, 1.5 * unit, 11 * unit, 11 * unit), s_CubeBlue, unit);
	QPainterPath minus;
	minus.addRoundedRect(QRectF(8 * unit, 11 * unit, 7.5 * unit, 3.4 * unit), 1 * unit, 1 * unit);
	paintGlossy(painter, minus, s_FailedRed, unit * 0.7);
	return pixmap;
}

QPixmap paintFrameSelection(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath brackets;
	const qreal arm = 4.2 * unit, bar = 1.7 * unit, lo = 0.8 * unit, hi = 15.2 * unit;
	brackets.addRect(QRectF(lo, lo, arm, bar));
	brackets.addRect(QRectF(lo, lo, bar, arm));
	brackets.addRect(QRectF(hi - arm, lo, arm, bar));
	brackets.addRect(QRectF(hi - bar, lo, bar, arm));
	brackets.addRect(QRectF(lo, hi - bar, arm, bar));
	brackets.addRect(QRectF(lo, hi - arm, bar, arm));
	brackets.addRect(QRectF(hi - arm, hi - bar, arm, bar));
	brackets.addRect(QRectF(hi - bar, hi - arm, bar, arm));
	paintGlossy(painter, brackets.simplified(), s_Slate, unit * 0.6);
	paintCubeAt(painter, QRectF(4.4 * unit, 4.2 * unit, 7.2 * unit, 7.6 * unit), s_DirtyOrange, unit);
	return pixmap;
}

QPixmap paintGrid(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath plane;
	plane.moveTo(4.5 * unit, 4 * unit);
	plane.lineTo(15.2 * unit, 4 * unit);
	plane.lineTo(11.5 * unit, 13.5 * unit);
	plane.lineTo(0.8 * unit, 13.5 * unit);
	plane.closeSubpath();
	paintGlossy(painter, plane, QColor(0x8A, 0x90, 0x98), unit);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(QPen(QColor(0x30, 0x34, 0x3A), qMax(1.0, 0.6 * unit)));
	for (int i = 1; i < 4; ++i)
	{
		const qreal t = i / 4.0;
		painter.drawLine(QPointF((4.5 + (0.8 - 4.5) * t) * unit, (4 + 9.5 * t) * unit), QPointF((15.2 + (11.5 - 15.2) * t) * unit, (4 + 9.5 * t) * unit));
		painter.drawLine(QPointF((4.5 + 10.7 * t) * unit, 4 * unit), QPointF((0.8 + 10.7 * t) * unit, 13.5 * unit));
	}
	return pixmap;
}

/// The wire of a ball: its outline, two meridians and two parallels.
void paintBallWire(QPainter &painter, const QRectF &ball, const QColor &colour, qreal width)
{
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setBrush(Qt::NoBrush);
	painter.setPen(QPen(colour, width));
	painter.drawEllipse(ball);
	const QPointF c = ball.center();
	const qreal rx = ball.width() / 2, ry = ball.height() / 2;
	painter.drawEllipse(c, rx * 0.45, ry);
	painter.drawLine(QPointF(c.x(), ball.top()), QPointF(c.x(), ball.bottom()));
	painter.drawEllipse(c, rx, ry * 0.4);
}

QPixmap paintSurfaceShaded(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath ball;
	ball.addEllipse(QRectF(1.5 * unit, 1.5 * unit, 13 * unit, 13 * unit));
	paintGlossy(painter, ball, s_CubeBlue, unit);
	return pixmap;
}

QPixmap paintSurfaceShadedWire(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	const QRectF rect(1.5 * unit, 1.5 * unit, 13 * unit, 13 * unit);
	QPainterPath ball;
	ball.addEllipse(rect);
	paintGlossy(painter, ball, s_CubeBlue, unit);
	paintBallWire(painter, rect.adjusted(0.5 * unit, 0.5 * unit, -0.5 * unit, -0.5 * unit), QColor(0x1E, 0x2A, 0x3C), qMax(1.0, 0.6 * unit));
	return pixmap;
}

QPixmap paintSurfaceWire(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	paintBallWire(painter, QRectF(1.5 * unit, 1.5 * unit, 13 * unit, 13 * unit), s_Slate, qMax(1.0, 0.8 * unit));
	return pixmap;
}

QPixmap paintTexturesShown(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	// a picture: the sky, a sun and a hill
	QPainterPath frame;
	frame.addRoundedRect(QRectF(1 * unit, 2 * unit, 14 * unit, 12 * unit), unit, unit);
	paintGlossy(painter, frame, QColor(0x5B, 0x9B, 0xD5), unit);
	QPainterPath hill;
	hill.moveTo(1.8 * unit, 13.2 * unit);
	hill.lineTo(1.8 * unit, 10.5 * unit);
	hill.quadTo(6 * unit, 6.5 * unit, 9.5 * unit, 9.5 * unit);
	hill.quadTo(12 * unit, 8 * unit, 14.2 * unit, 9.8 * unit);
	hill.lineTo(14.2 * unit, 13.2 * unit);
	hill.closeSubpath();
	paintGlossy(painter, hill, s_MaterialGreen, unit * 0.6);
	QPainterPath sun;
	sun.addEllipse(QRectF(9.8 * unit, 3.6 * unit, 3 * unit, 3 * unit));
	paintGlossy(painter, sun, s_BulbYellow, unit * 0.5);
	return pixmap;
}

QPixmap paintTexturesChecker(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	// the colours of the view's checker, light and dark cells
	const QColor corners[4] = { QColor(226, 136, 64), QColor(196, 58, 172), QColor(40, 112, 168), QColor(44, 156, 76) };
	const qreal cell = 14 * unit / 3;
	for (int y = 0; y < 3; ++y)
	{
		for (int x = 0; x < 3; ++x)
		{
			const qreal u = x / 2.0, v = y / 2.0;
			const QColor top = QColor::fromRgbF(corners[0].redF() * (1 - u) + corners[1].redF() * u, corners[0].greenF() * (1 - u) + corners[1].greenF() * u,
			    corners[0].blueF() * (1 - u) + corners[1].blueF() * u);
			const QColor bottom = QColor::fromRgbF(corners[2].redF() * (1 - u) + corners[3].redF() * u, corners[2].greenF() * (1 - u) + corners[3].greenF() * u,
			    corners[2].blueF() * (1 - u) + corners[3].blueF() * u);
			QColor colour = QColor::fromRgbF(top.redF() * (1 - v) + bottom.redF() * v, top.greenF() * (1 - v) + bottom.greenF() * v, top.blueF() * (1 - v) + bottom.blueF() * v);
			if ((x + y) & 1)
				colour = colour.darker(170);
			QPainterPath square;
			square.addRect(QRectF(1 * unit + x * cell, 1 * unit + y * cell, cell, cell));
			paintGlossy(painter, square, colour, unit * 0.4);
		}
	}
	return pixmap;
}

QPixmap paintTexturesOff(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath frame;
	frame.addRoundedRect(QRectF(1 * unit, 2 * unit, 14 * unit, 12 * unit), unit, unit);
	paintGlossy(painter, frame, s_Metal, unit);
	return pixmap;
}

/// A line of an icon as a glossy band with round ends.
void paintBand(QPainter &painter, const QPointF &from, const QPointF &to, qreal width, const QColor &colour, qreal unit)
{
	QPainterPath line;
	line.moveTo(from);
	line.lineTo(to);
	QPainterPathStroker stroker;
	stroker.setWidth(width);
	stroker.setCapStyle(Qt::RoundCap);
	paintGlossy(painter, stroker.createStroke(line).simplified(), colour, unit);
}

QPixmap paintTabScene(int size)
{
	// the tree of the nodes: a node with two nodes under it, joined by their lines
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(0x7C, 0x88, 0x98));
	painter.drawRect(QRectF(3.2 * unit, 5.6 * unit, 1.3 * unit, 7.5 * unit));
	painter.drawRect(QRectF(3.2 * unit, 7.5 * unit, 4.6 * unit, 1.3 * unit));
	painter.drawRect(QRectF(3.2 * unit, 11.8 * unit, 4.6 * unit, 1.3 * unit));
	QPainterPath root;
	root.addRoundedRect(QRectF(0.8 * unit, 0.8 * unit, 8.4 * unit, 5 * unit), 1.1 * unit, 1.1 * unit);
	paintGlossy(painter, root, s_CubeBlue, unit);
	for (qreal y : { 6.1, 10.4 })
	{
		QPainterPath child;
		child.addRoundedRect(QRectF(7.4 * unit, y * unit, 7.8 * unit, 4.3 * unit), 1.1 * unit, 1.1 * unit);
		paintGlossy(painter, child, s_FolderYellow, unit);
	}
	return pixmap;
}

QPixmap paintTabNode(int size)
{
	// an object with the axes of its pivot: X red, Y green, Z blue
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	paintCubeAt(painter, QRectF(6.2 * unit, 0.6 * unit, 9.4 * unit, 10 * unit), s_HelperGrey, unit);
	const QPointF pivot(4.4 * unit, 11.8 * unit);
	paintBand(painter, pivot, QPointF(13.4 * unit, 14.4 * unit), 2 * unit, s_TargetRed, unit * 0.5);
	paintBand(painter, pivot, QPointF(1.2 * unit, 14.8 * unit), 2 * unit, s_PatchGreen, unit * 0.5);
	paintBand(painter, pivot, QPointF(4.4 * unit, 3.4 * unit), 2 * unit, s_LensBlue, unit * 0.5);
	return pixmap;
}

QPixmap paintTabMaterial(int size)
{
	// the material sample: the ball of the application icon
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	paintBall(painter, QRectF(1.3 * unit, 1.3 * unit, 13.4 * unit, 13.4 * unit), s_MaterialGreen, unit);
	return pixmap;
}

QPixmap paintTabMaterials(int size)
{
	// the grid of the samples: four balls
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	const QColor colours[4] = { s_MaterialGreen, s_CubeBlue, s_SplineOrange, s_HelperGrey };
	for (int i = 0; i < 4; ++i)
		paintBall(painter, QRectF((0.7 + (i % 2) * 7.6) * unit, (0.7 + (i / 2) * 7.6) * unit, 7 * unit, 7 * unit), colours[i], unit);
	return pixmap;
}

QPixmap paintTabMessages(int size)
{
	// what a load said: a speech bubble with an exclamation mark
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath bubble;
	bubble.addRoundedRect(QRectF(0.8 * unit, 1 * unit, 14.4 * unit, 10.6 * unit), 2.2 * unit, 2.2 * unit);
	QPainterPath tail;
	tail.moveTo(3.4 * unit, 10.6 * unit);
	tail.lineTo(3.4 * unit, 15 * unit);
	tail.lineTo(8 * unit, 10.6 * unit);
	tail.closeSubpath();
	paintGlossy(painter, bubble.united(tail).simplified(), QColor(0xD6, 0xE0, 0xEE), unit);
	QPainterPath bar;
	bar.addRoundedRect(QRectF(6.9 * unit, 2.6 * unit, 2.2 * unit, 4.6 * unit), 0.8 * unit, 0.8 * unit);
	paintGlossy(painter, bar, s_DirtyOrange, unit * 0.5);
	QPainterPath dot;
	dot.addEllipse(QRectF(6.9 * unit, 7.9 * unit, 2.2 * unit, 2.2 * unit));
	paintGlossy(painter, dot, s_DirtyOrange, unit * 0.5);
	return pixmap;
}

QPixmap paintTabConsole(int size)
{
	// a terminal: the prompt and the cursor on a dark screen
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath screen;
	screen.addRoundedRect(QRectF(0.8 * unit, 1.8 * unit, 14.4 * unit, 12.4 * unit), 1.6 * unit, 1.6 * unit);
	paintGlossy(painter, screen, shade(s_Slate, -8), unit);
	const QColor text(0xE8, 0xF4, 0xE0);
	QPainterPath prompt;
	prompt.moveTo(3.6 * unit, 5.2 * unit);
	prompt.lineTo(7 * unit, 8 * unit);
	prompt.lineTo(3.6 * unit, 10.8 * unit);
	QPainterPathStroker stroker;
	stroker.setWidth(1.7 * unit);
	stroker.setCapStyle(Qt::RoundCap);
	stroker.setJoinStyle(Qt::RoundJoin);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(text);
	painter.drawPath(stroker.createStroke(prompt).simplified());
	painter.drawRect(QRectF(8.2 * unit, 10 * unit, 4.4 * unit, 1.6 * unit));
	return pixmap;
}

QPixmap paintInformation(int size)
{
	// a ball with an "i" on it: its dot and its stem, with the shade of their edge so that they stand on the bright lower half
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;
	QPainterPath ball;
	ball.addEllipse(QRectF(1 * unit, 1 * unit, 14 * unit, 14 * unit));
	paintGlossy(painter, ball, s_ControlBlue, unit);
	QPainterPath letter;
	letter.addEllipse(QRectF(6.7 * unit, 3.4 * unit, 2.6 * unit, 2.6 * unit));
	letter.addRoundedRect(QRectF(6.9 * unit, 6.8 * unit, 2.2 * unit, 5.8 * unit), 0.6 * unit, 0.6 * unit);
	painter.setPen(QPen(shade(s_ControlBlue, -20), 0.6 * unit));
	painter.setBrush(Qt::white);
	painter.drawPath(letter);
	return pixmap;
}

} // namespace

namespace Icons {

QPixmap appPixmap(int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 16.0;

	// the panel, a dark slate with the same gloss as the buttons
	QPainterPath panel;
	panel.addRoundedRect(QRectF(0.5 * unit, 0.5 * unit, 15 * unit, 15 * unit), 2.5 * unit, 2.5 * unit);
	paintGlossy(painter, panel, s_Slate, unit);

	// a material sample on it: a shaded ball with its highlight, and its shadow
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	QRadialGradient shadow(QPointF(8 * unit, 13.2 * unit), 5 * unit);
	shadow.setColorAt(0.0, QColor(0, 0, 0, 110));
	shadow.setColorAt(1.0, QColor(0, 0, 0, 0));
	painter.setBrush(shadow);
	painter.drawEllipse(QRectF(3 * unit, 11.6 * unit, 10 * unit, 3.2 * unit));

	const QRectF ball(2.8 * unit, 2.2 * unit, 10.4 * unit, 10.4 * unit);
	QRadialGradient shading(QPointF(6.2 * unit, 5.4 * unit), 7.6 * unit, QPointF(5.8 * unit, 5 * unit));
	shading.setColorAt(0.0, shade(s_MaterialGreen, 32));
	shading.setColorAt(0.45, s_MaterialGreen);
	shading.setColorAt(1.0, shade(s_MaterialGreen, -24));
	painter.setBrush(shading);
	painter.drawEllipse(ball);
	QRadialGradient highlight(QPointF(5.9 * unit, 5.1 * unit), 2.2 * unit);
	highlight.setColorAt(0.0, QColor(255, 255, 255, 230));
	highlight.setColorAt(1.0, QColor(255, 255, 255, 0));
	painter.setBrush(highlight);
	painter.drawEllipse(QRectF(3.7 * unit, 2.9 * unit, 4.4 * unit, 4.4 * unit));
	// the edge, as on the other shapes
	QPen edge(shade(s_MaterialGreen, -30), qMax(1.0, 0.35 * unit));
	painter.setPen(edge);
	painter.setBrush(Qt::NoBrush);
	painter.drawEllipse(ball);
	return pixmap;
}

QIcon app()
{
	static const QIcon s_Icon = []() {
		QIcon icon;
		for (int size : { 16, 20, 24, 32, 48, 64, 128, 256 })
			icon.addPixmap(appPixmap(size));
		return icon;
	}();
	return s_Icon;
}

QIcon undo()
{
	static const QIcon s_Icon = iconOf(paintUndo);
	return s_Icon;
}

QIcon redo()
{
	static const QIcon s_Icon = iconOf(paintRedo);
	return s_Icon;
}

QIcon save()
{
	static const QIcon s_Icon = iconOf(paintSave);
	return s_Icon;
}

QIcon saveAll()
{
	static const QIcon s_Icon = iconOf(paintSaveAll);
	return s_Icon;
}

QIcon revert()
{
	static const QIcon s_Icon = iconOf(paintRevert);
	return s_Icon;
}

QIcon frame()
{
	static const QIcon s_Icon = iconOf(paintFrame);
	return s_Icon;
}

QIcon background()
{
	static const QIcon s_Icon = iconOf(paintBackground);
	return s_Icon;
}

QIcon lighting()
{
	static const QIcon s_Icon = iconOf(paintLighting);
	return s_Icon;
}

QIcon folder()
{
	static const QIcon s_Icon = iconOf(paintFolder);
	return s_Icon;
}

QIcon model()
{
	static const QIcon s_Icon = iconOf(paintCube);
	return s_Icon;
}

QIcon modelDirty()
{
	static const QIcon s_Icon = iconOf(paintDirty);
	return s_Icon;
}

QIcon modelFailed()
{
	static const QIcon s_Icon = iconOf(paintFailed);
	return s_Icon;
}

QIcon modelLoading()
{
	static const QIcon s_Icon = iconOf(paintLoading);
	return s_Icon;
}

QIcon play()
{
	static const QIcon s_Icon = iconOf(paintPlay);
	return s_Icon;
}

QIcon open()
{
	static const QIcon s_Icon = iconOf(paintOpen);
	return s_Icon;
}

QIcon closeScene()
{
	static const QIcon s_Icon = iconOf(paintCloseScene);
	return s_Icon;
}

QIcon sceneKind(int kind)
{
	static const TPaint s_Paints[] = { paintKindMesh, paintKindPatch, paintKindShape, paintLighting, paintKindCamera, paintKindHelper, paintKindBone,
		paintKindParticles, paintKindTarget, paintKindXRef, paintKindNelObject, paintKindPlain, paintKindOther };
	static const int s_Count = (int)(sizeof(s_Paints) / sizeof(s_Paints[0]));
	static QIcon s_Icons[s_Count];
	const int at = kind >= 0 && kind < s_Count ? kind : s_Count - 1;
	if (s_Icons[at].isNull())
		s_Icons[at] = iconOf(s_Paints[at]);
	return s_Icons[at];
}

QIcon marked(const QIcon &icon, const QColor &colour)
{
	QIcon marked;
	for (int size : s_IconSizes)
	{
		QPixmap pixmap = icon.pixmap(QSize(size, size), 1.0);
		QPainter painter(&pixmap);
		const int side = qMax(6, size * 9 / 16);
		// (a gap around the light parts it from the picture under it, which may be of nearly its colour: amber on a yellow bulb)
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setCompositionMode(QPainter::CompositionMode_Clear);
		painter.setPen(Qt::NoPen);
		painter.setBrush(Qt::black);
		const qreal gap = size / 16.0;
		painter.drawEllipse(QRectF(size - side - gap, size - side - gap, side + 2 * gap, side + 2 * gap));
		painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
		painter.drawPixmap(size - side, size - side, Icons::light(colour, side));
		painter.end();
		marked.addPixmap(pixmap);
	}
	return marked;
}

QIcon sceneKindProblem(int kind)
{
	static QIcon s_Icons[16];
	const int at = kind >= 0 && kind < 16 ? kind : 15;
	if (s_Icons[at].isNull())
		s_Icons[at] = marked(sceneKind(kind), s_FailedRed);
	return s_Icons[at];
}

QIcon primitive()
{
	static const QIcon s_Icon = iconOf(paintPrimitive);
	return s_Icon;
}

QIcon shown()
{
	static const QIcon s_Icon = iconOf(paintShown);
	return s_Icon;
}

QIcon notShown()
{
	static const QIcon s_Icon = iconOf(paintNotShown);
	return s_Icon;
}

QIcon kindFilter()
{
	static const QIcon s_Icon = iconOf(paintKindFilter);
	return s_Icon;
}

QIcon assign()
{
	static const QIcon s_Icon = iconOf(paintAssign);
	return s_Icon;
}

QIcon removeMaterial()
{
	static const QIcon s_Icon = iconOf(paintRemoveMaterial);
	return s_Icon;
}

QIcon frameSelection()
{
	static const QIcon s_Icon = iconOf(paintFrameSelection);
	return s_Icon;
}

QIcon grid()
{
	static const QIcon s_Icon = iconOf(paintGrid);
	return s_Icon;
}

QIcon surfaceShaded()
{
	static const QIcon s_Icon = iconOf(paintSurfaceShaded);
	return s_Icon;
}

QIcon surfaceShadedWire()
{
	static const QIcon s_Icon = iconOf(paintSurfaceShadedWire);
	return s_Icon;
}

QIcon surfaceWire()
{
	static const QIcon s_Icon = iconOf(paintSurfaceWire);
	return s_Icon;
}

QIcon texturesShown()
{
	static const QIcon s_Icon = iconOf(paintTexturesShown);
	return s_Icon;
}

QIcon texturesChecker()
{
	static const QIcon s_Icon = iconOf(paintTexturesChecker);
	return s_Icon;
}

QIcon texturesOff()
{
	static const QIcon s_Icon = iconOf(paintTexturesOff);
	return s_Icon;
}

QIcon tabScene()
{
	static const QIcon s_Icon = iconOf(paintTabScene);
	return s_Icon;
}

QIcon tabNode()
{
	static const QIcon s_Icon = iconOf(paintTabNode);
	return s_Icon;
}

QIcon tabMaterial()
{
	static const QIcon s_Icon = iconOf(paintTabMaterial);
	return s_Icon;
}

QIcon tabMaterials()
{
	static const QIcon s_Icon = iconOf(paintTabMaterials);
	return s_Icon;
}

QIcon tabMessages()
{
	static const QIcon s_Icon = iconOf(paintTabMessages);
	return s_Icon;
}

QIcon tabConsole()
{
	static const QIcon s_Icon = iconOf(paintTabConsole);
	return s_Icon;
}

QIcon information()
{
	static const QIcon s_Icon = iconOf(paintInformation);
	return s_Icon;
}

QPixmap light(const QColor &color, int size)
{
	QPixmap pixmap = blank(size);
	QPainter painter(&pixmap);
	const qreal unit = size / 11.0;
	QPainterPath shape;
	shape.addEllipse(QRectF(0.5 * unit, 0.5 * unit, size - unit, size - unit));
	paintGlossy(painter, shape, color, unit);
	return pixmap;
}

} // namespace Icons
