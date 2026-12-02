/**
 * \file color_swatch.cpp
 * \brief The framed colour rectangle of the rollouts: click to edit, drag to copy or swap.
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

#include "widgets/color_swatch.h"

#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>

#include "widgets/color_selector_dialog.h"
#include "widgets/qt_compat.h"

namespace NLMTLUI {

namespace {

/// Marks a drag that comes from a swatch of this process; the colour itself travels as the standard colour type
const char *const s_SwatchMime = "application/x-nel-material-color-swatch";

/// The swatch a running drag started from, for the drop to swap with
QPointer<CColorSwatch> s_DragSource;

QColor opaque(const QColor &color)
{
	return QColor(color.red(), color.green(), color.blue());
}

} // namespace

CColorSwatch::CColorSwatch(QWidget *parent)
    : QWidget(parent)
{
	setAcceptDrops(true);
	setFocusPolicy(Qt::TabFocus);
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

CColorSwatch::~CColorSwatch()
{
	// a selector that still edits this swatch is told by its guard pointer
}

void CColorSwatch::setColor(const QColor &color)
{
	const QColor next = opaque(color);
	if (next == m_Color)
		return;
	m_Color = next;
	update();
	emit colorChanged(m_Color);
}

QSize CColorSwatch::sizeHint() const
{
	return QSize(60, 16);
}

void CColorSwatch::setMixed(bool mixed)
{
	if (mixed == m_Mixed)
		return;
	m_Mixed = mixed;
	update();
}

void CColorSwatch::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QPainter painter(this);
	const QPalette::ColorGroup group = isEnabled() ? QPalette::Active : QPalette::Disabled;

	// the sunken frame of two lines
	const QRect outer = rect().adjusted(0, 0, -1, -1);
	painter.setPen(palette().color(group, QPalette::Mid));
	painter.drawLine(outer.topLeft(), outer.topRight());
	painter.drawLine(outer.topLeft(), outer.bottomLeft());
	painter.setPen(palette().color(group, QPalette::Light));
	painter.drawLine(outer.bottomLeft(), outer.bottomRight());
	painter.drawLine(outer.topRight(), outer.bottomRight());
	const QRect inner = outer.adjusted(1, 1, -1, -1);
	painter.setPen(palette().color(group, QPalette::Dark));
	painter.drawLine(inner.topLeft(), inner.topRight());
	painter.drawLine(inner.topLeft(), inner.bottomLeft());
	painter.setPen(palette().color(group, QPalette::Midlight));
	painter.drawLine(inner.bottomLeft(), inner.bottomRight());
	painter.drawLine(inner.topRight(), inner.bottomRight());

	const QRect fill = inner.adjusted(1, 1, -1, -1);
	painter.fillRect(fill, m_Color);
	// several values: hatched over the first of them
	if (m_Mixed)
		painter.fillRect(fill, QBrush(palette().color(group, QPalette::Window), Qt::BDiagPattern));
	if (!isEnabled())
	{
		QColor veil = palette().color(QPalette::Window);
		veil.setAlpha(150);
		painter.fillRect(fill, veil);
	}
	if (hasFocus())
	{
		painter.setPen(QPen(palette().color(QPalette::Highlight), 1, Qt::DotLine));
		painter.setBrush(Qt::NoBrush);
		painter.drawRect(fill.adjusted(0, 0, -1, -1));
	}
}

void CColorSwatch::mousePressEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton || !isEnabled())
	{
		event->ignore();
		return;
	}
	event->accept();
	m_Pressed = true;
	m_PressPos = eventPos(event);
}

void CColorSwatch::mouseMoveEvent(QMouseEvent *event)
{
	if (!m_Pressed || !(event->buttons() & Qt::LeftButton))
	{
		event->ignore();
		return;
	}
	event->accept();
	if ((eventPos(event) - m_PressPos).manhattanLength() >= QApplication::startDragDistance())
	{
		m_Pressed = false;
		startDrag();
	}
}

void CColorSwatch::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton || !m_Pressed)
	{
		event->ignore();
		return;
	}
	event->accept();
	m_Pressed = false;
	if (rect().contains(eventPos(event)))
	{
		emit clicked();
		if (m_OpensSelector)
			openSelector();
	}
}

void CColorSwatch::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
	{
		event->accept();
		emit clicked();
		if (m_OpensSelector)
			openSelector();
		return;
	}
	QWidget::keyPressEvent(event);
}

void CColorSwatch::openSelector()
{
	QWidget *top = window();
	CColorSelectorDialog::shared(top == this ? nullptr : top)->edit(this);
}

QMimeData *CColorSwatch::createDragData()
{
	QMimeData *data = new QMimeData;
	data->setColorData(m_Color);
	data->setData(QString::fromLatin1(s_SwatchMime), QByteArray("1"));
	s_DragSource = this;
	return data;
}

void CColorSwatch::startDrag()
{
	QPointer<CColorSwatch> self(this);
	QDrag *drag = new QDrag(this);
	drag->setMimeData(createDragData());
	QPixmap pixmap(32, 16);
	pixmap.fill(m_Color);
	QPainter painter(&pixmap);
	painter.setPen(palette().color(QPalette::Shadow));
	painter.drawRect(pixmap.rect().adjusted(0, 0, -1, -1));
	painter.end();
	drag->setPixmap(pixmap);
	drag->setHotSpot(QPoint(16, 8));
	drag->exec(Qt::CopyAction | Qt::MoveAction, Qt::CopyAction);
	if (s_DragSource == self)
		s_DragSource.clear();
}

bool CColorSwatch::acceptsDrop(const QMimeData *data) const
{
	return isEnabled() && data && (data->hasColor() || data->hasFormat(QString::fromLatin1(s_SwatchMime)));
}

void CColorSwatch::dragEnterEvent(QDragEnterEvent *event)
{
	if (acceptsDrop(event->mimeData()))
	{
		event->setDropAction(Qt::CopyAction);
		event->accept();
	}
	else
		event->ignore();
}

void CColorSwatch::dragMoveEvent(QDragMoveEvent *event)
{
	if (acceptsDrop(event->mimeData()))
	{
		event->setDropAction(Qt::CopyAction);
		event->accept();
	}
	else
		event->ignore();
}

void CColorSwatch::dropEvent(QDropEvent *event)
{
	const QMimeData *data = event->mimeData();
	if (!acceptsDrop(data))
	{
		event->ignore();
		return;
	}
	CColorSwatch *source = data->hasFormat(QString::fromLatin1(s_SwatchMime)) ? s_DragSource.data() : nullptr;
	event->setDropAction(Qt::CopyAction);
	event->accept();
	if (source == this)
		return;

	QColor color;
	if (data->hasColor())
		color = qvariant_cast<QColor>(data->colorData());
	if (!color.isValid() && source)
		color = source->color();
	if (!color.isValid())
		return;

	const bool swap = source && (event->keyboardModifiers() & Qt::ShiftModifier);
	const QColor previous = m_Color;
	emit dropStarted(source, swap);
	const QColor next = opaque(color);
	if (next != m_Color)
	{
		m_Color = next;
		update();
		emit colorChanged(m_Color);
		emit valueEdited(m_Color);
	}
	if (swap && source->m_Color != previous)
	{
		source->m_Color = previous;
		source->update();
		emit source->colorChanged(source->m_Color);
		emit source->valueEdited(source->m_Color);
	}
	emit dropFinished();
}

void CColorSwatch::beginDialogEdit()
{
	if (m_Phase.begin())
		emit interactionStarted();
}

void CColorSwatch::changeFromDialog(const QColor &color)
{
	const QColor next = opaque(color);
	if (next == m_Color)
		return;
	m_Color = next;
	update();
	emit valueChanging(m_Color);
	emit colorChanged(m_Color);
}

void CColorSwatch::endDialogEdit(bool committed)
{
	if (m_Phase.end())
		emit interactionFinished(committed);
}

} // namespace NLMTLUI
