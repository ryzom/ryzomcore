/**
 * \file gradient_slider.cpp
 * \brief A slider that is a strip of colour: the strip shows what the colour becomes along the slider.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#include "widgets/gradient_slider.h"

#include <algorithm>

#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygon>

#include "widgets/qt_compat.h"

namespace NLMTLUI {

CGradientSlider::CGradientSlider(Qt::Orientation orientation, QWidget *parent)
    : QWidget(parent)
    , m_Orientation(orientation)
{
	setFocusPolicy(Qt::ClickFocus);
	if (orientation == Qt::Horizontal)
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	else
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

	// a grey ramp until the owner sets the colours
	m_Colors.resize(256);
	for (int i = 0; i < 256; ++i)
		m_Colors[i] = qRgb(i, i, i);
}

int CGradientSlider::margin() const
{
	return markerSize();
}

int CGradientSlider::markerSize() const
{
	return 5;
}

QRect CGradientSlider::stripRect() const
{
	if (m_Orientation == Qt::Horizontal)
		return QRect(margin(), 0, width() - 2 * margin(), height() - markerSize() - 1);
	return QRect(0, margin(), width() - markerSize() - 1, height() - 2 * margin());
}

int CGradientSlider::valueAt(const QPoint &pos) const
{
	const QRect strip = stripRect();
	double unit;
	if (m_Orientation == Qt::Horizontal)
		unit = strip.width() <= 1 ? 0.0 : double(pos.x() - strip.left()) / (strip.width() - 1);
	else
		unit = strip.height() <= 1 ? 0.0 : double(strip.bottom() - pos.y()) / (strip.height() - 1);
	unit = std::max(0.0, std::min(1.0, unit));
	return int(unit * 255.0 + 0.5);
}

int CGradientSlider::positionOf(int value) const
{
	const QRect strip = stripRect();
	const double unit = std::max(0, std::min(255, value)) / 255.0;
	if (m_Orientation == Qt::Horizontal)
		return strip.left() + int(unit * (strip.width() - 1) + 0.5);
	return strip.bottom() - int(unit * (strip.height() - 1) + 0.5);
}

void CGradientSlider::setValue(int value)
{
	value = std::max(0, std::min(255, value));
	if (value == m_Value)
		return;
	m_Value = value;
	update();
}

void CGradientSlider::setGradient(const QVector<QRgb> &colors)
{
	if (colors.size() < 2 || colors == m_Colors)
		return;
	m_Colors = colors;
	update();
}

QSize CGradientSlider::sizeHint() const
{
	if (m_Orientation == Qt::Horizontal)
		return QSize(150, 10 + markerSize() + 1);
	return QSize(10 + markerSize() + 1, 150);
}

QSize CGradientSlider::minimumSizeHint() const
{
	if (m_Orientation == Qt::Horizontal)
		return QSize(2 * margin() + 20, 10 + markerSize() + 1);
	return QSize(10 + markerSize() + 1, 2 * margin() + 20);
}

void CGradientSlider::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QPainter painter(this);
	const QRect strip = stripRect();
	if (strip.width() <= 0 || strip.height() <= 0)
		return;

	QImage image(strip.size(), QImage::Format_RGB32);
	const int count = m_Colors.size();
	for (int y = 0; y < strip.height(); ++y)
	{
		QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
		for (int x = 0; x < strip.width(); ++x)
		{
			double unit;
			if (m_Orientation == Qt::Horizontal)
				unit = strip.width() <= 1 ? 0.0 : double(x) / (strip.width() - 1);
			else
				unit = strip.height() <= 1 ? 0.0 : double(strip.height() - 1 - y) / (strip.height() - 1);
			line[x] = m_Colors[std::min(count - 1, int(unit * (count - 1) + 0.5))];
		}
	}
	painter.drawImage(strip.topLeft(), image);

	// sunken frame around the strip
	const QRect frame = strip.adjusted(-1, -1, 1, 1);
	painter.setPen(palette().color(QPalette::Mid));
	painter.drawLine(frame.topLeft(), frame.topRight());
	painter.drawLine(frame.topLeft(), frame.bottomLeft());
	painter.setPen(palette().color(QPalette::Light));
	painter.drawLine(frame.bottomLeft(), frame.bottomRight());
	painter.drawLine(frame.topRight(), frame.bottomRight());

	// the marker: a small triangle pointing at the value from below (horizontal) or from the right (vertical)
	const int position = positionOf(m_Value);
	const int size = markerSize();
	QPolygon marker;
	if (m_Orientation == Qt::Horizontal)
	{
		const int top = strip.bottom() + 2;
		marker << QPoint(position, top) << QPoint(position - size, top + size) << QPoint(position + size, top + size);
	}
	else
	{
		const int left = strip.right() + 2;
		marker << QPoint(left, position) << QPoint(left + size, position - size) << QPoint(left + size, position + size);
	}
	painter.setRenderHint(QPainter::Antialiasing, false);
	painter.setPen(palette().color(QPalette::Shadow));
	painter.setBrush(palette().color(hasFocus() ? QPalette::Highlight : QPalette::ButtonText));
	painter.drawPolygon(marker);
}

void CGradientSlider::changeTo(int value)
{
	value = std::max(0, std::min(255, value));
	if (value == m_Value)
		return;
	m_Value = value;
	update();
	emit valueChanging(m_Value);
}

void CGradientSlider::mousePressEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton || !isEnabled() || m_Phase.active())
	{
		event->ignore();
		return;
	}
	event->accept();
	setFocus(Qt::MouseFocusReason);
	m_StartValue = m_Value;
	if (m_Phase.begin())
		emit interactionStarted();
	changeTo(valueAt(eventPos(event)));
}

void CGradientSlider::mouseMoveEvent(QMouseEvent *event)
{
	if (!m_Phase.active() || !(event->buttons() & Qt::LeftButton))
	{
		event->ignore();
		return;
	}
	event->accept();
	changeTo(valueAt(eventPos(event)));
}

void CGradientSlider::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton)
	{
		event->ignore();
		return;
	}
	event->accept();
	if (m_Phase.end())
		emit interactionFinished(true);
}

void CGradientSlider::cancelGesture()
{
	if (!m_Phase.active())
		return;
	changeTo(m_StartValue);
	m_Phase.end();
	emit interactionFinished(false);
}

void CGradientSlider::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && m_Phase.active())
	{
		cancelGesture();
		event->accept();
		return;
	}
	int next = m_Value;
	switch (event->key())
	{
	case Qt::Key_Left:
	case Qt::Key_Down:
		next = m_Value - 1;
		break;
	case Qt::Key_Right:
	case Qt::Key_Up:
		next = m_Value + 1;
		break;
	case Qt::Key_PageDown:
		next = m_Value - 16;
		break;
	case Qt::Key_PageUp:
		next = m_Value + 16;
		break;
	case Qt::Key_Home:
		next = 0;
		break;
	case Qt::Key_End:
		next = 255;
		break;
	default:
		QWidget::keyPressEvent(event);
		return;
	}
	event->accept();
	next = std::max(0, std::min(255, next));
	if (next != m_Value && !m_Phase.active())
	{
		m_Value = next;
		update();
		emit valueEdited(m_Value);
	}
}

} // namespace NLMTLUI
