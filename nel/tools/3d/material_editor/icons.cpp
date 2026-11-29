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

/// A floppy disk in a square of the given side, at the given place, in icon units.
void paintDisk(QPainter &painter, qreal x, qreal y, qreal side, qreal unit)
{
	const qreal s = side / 13.0;
	QPainterPath body;
	body.addRoundedRect(QRectF(x, y, side, side), 1.2 * s * unit, 1.2 * s * unit);
	paintGlossy(painter, body, s_DiskBlue, unit);

	QPainterPath shutter;
	shutter.addRect(QRectF(x + 3 * s * unit, y + 0.6 * s * unit, 7 * s * unit, 4.2 * s * unit));
	paintGlossy(painter, shutter, s_Metal, unit * 0.7);
	painter.setBrush(shade(s_DiskBlue, -20));
	painter.drawRect(QRectF(x + 7.6 * s * unit, y + 1.4 * s * unit, 1.5 * s * unit, 2.6 * s * unit));

	QPainterPath label;
	label.addRoundedRect(QRectF(x + 2 * s * unit, y + 6.6 * s * unit, 9 * s * unit, 5.6 * s * unit), 0.6 * s * unit, 0.6 * s * unit);
	paintGlossy(painter, label, s_Paper, unit * 0.7);
	painter.setBrush(QColor(0x9A, 0xA6, 0xB8));
	painter.drawRect(QRectF(x + 3.2 * s * unit, y + 8.2 * s * unit, 6.6 * s * unit, 0.7 * s * unit));
	painter.drawRect(QRectF(x + 3.2 * s * unit, y + 10.0 * s * unit, 6.6 * s * unit, 0.7 * s * unit));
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
