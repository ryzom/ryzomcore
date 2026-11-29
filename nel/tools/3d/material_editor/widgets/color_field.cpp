/**
 * \file color_field.cpp
 * \brief The hue by blackness field and the two-part swatch of the colour selector.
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

#include "widgets/color_field.h"

#include <algorithm>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include "widgets/color_math.h"
#include "widgets/qt_compat.h"

namespace NLMTLUI {

namespace {

int clampByte(int value)
{
	return std::max(0, std::min(255, value));
}

void drawSunkenFrame(QPainter &painter, const QRect &inner, const QPalette &palette)
{
	const QRect frame = inner.adjusted(-1, -1, 1, 1);
	painter.setPen(palette.color(QPalette::Mid));
	painter.drawLine(frame.topLeft(), frame.topRight());
	painter.drawLine(frame.topLeft(), frame.bottomLeft());
	painter.setPen(palette.color(QPalette::Light));
	painter.drawLine(frame.bottomLeft(), frame.bottomRight());
	painter.drawLine(frame.topRight(), frame.bottomRight());
}

} // namespace

CColorField::CColorField(QWidget *parent)
    : QWidget(parent)
{
	setFocusPolicy(Qt::ClickFocus);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	setCursor(Qt::CrossCursor);
}

QRect CColorField::fieldRect() const
{
	return QRect(1, 1, width() - 2, height() - 2);
}

QPoint CColorField::positionOf(int hue, int blackness) const
{
	const QRect field = fieldRect();
	const int x = field.left() + int(clampByte(hue) / 255.0 * (field.width() - 1) + 0.5);
	const int y = field.top() + int(clampByte(blackness) / 255.0 * (field.height() - 1) + 0.5);
	return QPoint(x, y);
}

void CColorField::valuesAt(const QPoint &pos, int &hue, int &blackness) const
{
	const QRect field = fieldRect();
	const double unitX = field.width() <= 1 ? 0.0 : double(pos.x() - field.left()) / (field.width() - 1);
	const double unitY = field.height() <= 1 ? 0.0 : double(pos.y() - field.top()) / (field.height() - 1);
	hue = clampByte(int(std::max(0.0, std::min(1.0, unitX)) * 255.0 + 0.5));
	blackness = clampByte(int(std::max(0.0, std::min(1.0, unitY)) * 255.0 + 0.5));
}

void CColorField::setPosition(int hue, int blackness)
{
	hue = clampByte(hue);
	blackness = clampByte(blackness);
	if (hue == m_Hue && blackness == m_Blackness)
		return;
	m_Hue = hue;
	m_Blackness = blackness;
	update();
}

void CColorField::setWhiteness(int whiteness)
{
	whiteness = clampByte(whiteness);
	if (whiteness == m_Whiteness)
		return;
	m_Whiteness = whiteness;
	update();
}

void CColorField::renderField() const
{
	const QSize size = fieldRect().size();
	if (!m_Image.isNull() && m_ImageSize == size && m_ImageWhiteness == m_Whiteness)
		return;
	m_Image = QImage(size, QImage::Format_RGB32);
	m_ImageSize = size;
	m_ImageWhiteness = m_Whiteness;
	if (size.isEmpty())
		return;

	ColorMath::SHbw hbw;
	hbw.W = m_Whiteness;
	for (int y = 0; y < size.height(); ++y)
	{
		QRgb *line = reinterpret_cast<QRgb *>(m_Image.scanLine(y));
		hbw.B = size.height() <= 1 ? 0 : int(double(y) / (size.height() - 1) * 255.0 + 0.5);
		for (int x = 0; x < size.width(); ++x)
		{
			hbw.H = size.width() <= 1 ? 0 : int(double(x) / (size.width() - 1) * 255.0 + 0.5);
			const ColorMath::SRgb rgb = ColorMath::hbwToRgb(hbw);
			line[x] = qRgb(rgb.R, rgb.G, rgb.B);
		}
	}
}

QImage CColorField::fieldImage() const
{
	renderField();
	return m_Image;
}

QSize CColorField::sizeHint() const
{
	return QSize(194, 146);
}

QSize CColorField::minimumSizeHint() const
{
	return QSize(64, 48);
}

void CColorField::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QPainter painter(this);
	renderField();
	painter.drawImage(fieldRect().topLeft(), m_Image);
	drawSunkenFrame(painter, fieldRect(), palette());

	// cross hair with a gap in the middle, drawn dark over light so that it shows on every colour
	const QPoint centre = positionOf(m_Hue, m_Blackness);
	const int arm = 6;
	const int gap = 2;
	painter.setClipRect(fieldRect());
	for (int pass = 0; pass < 2; ++pass)
	{
		painter.setPen(pass == 0 ? QColor(Qt::white) : QColor(Qt::black));
		const int offset = pass == 0 ? 1 : 0;
		painter.drawLine(centre.x() - arm + offset, centre.y() + offset, centre.x() - gap + offset, centre.y() + offset);
		painter.drawLine(centre.x() + gap + offset, centre.y() + offset, centre.x() + arm + offset, centre.y() + offset);
		painter.drawLine(centre.x() + offset, centre.y() - arm + offset, centre.x() + offset, centre.y() - gap + offset);
		painter.drawLine(centre.x() + offset, centre.y() + gap + offset, centre.x() + offset, centre.y() + arm + offset);
	}
}

void CColorField::moveTo(const QPoint &pos)
{
	int hue = 0;
	int blackness = 0;
	valuesAt(pos, hue, blackness);
	if (hue == m_Hue && blackness == m_Blackness)
		return;
	m_Hue = hue;
	m_Blackness = blackness;
	update();
	emit positionChanging(m_Hue, m_Blackness);
}

void CColorField::mousePressEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton || !isEnabled() || m_Phase.active())
	{
		event->ignore();
		return;
	}
	event->accept();
	setFocus(Qt::MouseFocusReason);
	m_StartHue = m_Hue;
	m_StartBlackness = m_Blackness;
	if (m_Phase.begin())
		emit interactionStarted();
	moveTo(eventPos(event));
}

void CColorField::mouseMoveEvent(QMouseEvent *event)
{
	if (!m_Phase.active() || !(event->buttons() & Qt::LeftButton))
	{
		event->ignore();
		return;
	}
	event->accept();
	moveTo(eventPos(event));
}

void CColorField::mouseReleaseEvent(QMouseEvent *event)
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

void CColorField::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && m_Phase.active())
	{
		m_Hue = m_StartHue;
		m_Blackness = m_StartBlackness;
		update();
		emit positionChanging(m_Hue, m_Blackness);
		m_Phase.end();
		emit interactionFinished(false);
		event->accept();
		return;
	}
	QWidget::keyPressEvent(event);
}

CColorCompare::CColorCompare(QWidget *parent)
    : QWidget(parent)
{
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	setToolTip(tr("The colour as it is now (left) and the colour the dialog opened with (right). Click the original to get it back."));
}

void CColorCompare::setNewColor(const QColor &color)
{
	if (color == m_New)
		return;
	m_New = color;
	update();
}

void CColorCompare::setOriginalColor(const QColor &color)
{
	if (color == m_Original)
		return;
	m_Original = color;
	update();
}

QRect CColorCompare::swatchRect() const
{
	return QRect(1, 1, width() - 2, height() - fontMetrics().height() - 3);
}

QRect CColorCompare::newRect() const
{
	const QRect all = swatchRect();
	return QRect(all.left(), all.top(), all.width() / 2, all.height());
}

QRect CColorCompare::originalRect() const
{
	const QRect all = swatchRect();
	const int half = all.width() / 2;
	return QRect(all.left() + half, all.top(), all.width() - half, all.height());
}

QSize CColorCompare::sizeHint() const
{
	return QSize(150, 22 + fontMetrics().height() + 3);
}

void CColorCompare::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QPainter painter(this);
	painter.fillRect(newRect(), m_New);
	painter.fillRect(originalRect(), m_Original);
	drawSunkenFrame(painter, swatchRect(), palette());

	painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::WindowText));
	const int textTop = swatchRect().bottom() + 2;
	painter.drawText(QRect(newRect().left(), textTop, newRect().width(), fontMetrics().height()), Qt::AlignHCenter | Qt::AlignVCenter, tr("New"));
	painter.drawText(QRect(originalRect().left(), textTop, originalRect().width(), fontMetrics().height()), Qt::AlignHCenter | Qt::AlignVCenter, tr("Original"));
}

void CColorCompare::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton && originalRect().contains(eventPos(event)))
	{
		event->accept();
		emit originalClicked();
		return;
	}
	event->ignore();
}

} // namespace NLMTLUI
