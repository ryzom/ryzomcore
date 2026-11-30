/**
 * \file group_box.cpp
 * \brief A group box in the legacy look: a square etched frame with the caption cut into the top edge.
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

#include "widgets/group_box.h"

#include <QPainter>
#include <QStyle>

namespace NLMTLUI {

CGroupBox::CGroupBox(const QString &title, QWidget *parent)
    : QWidget(parent)
    , m_Title(title)
{
}

void CGroupBox::setTitle(const QString &title)
{
	if (title == m_Title)
		return;
	m_Title = title;
	update();
}

int CGroupBox::titleHeight() const
{
	return fontMetrics().height();
}

QSize CGroupBox::minimumSizeHint() const
{
	const int titleWidth = fontMetrics().horizontalAdvance(m_Title) + 16;
	return QSize(titleWidth, titleHeight() + 4);
}

void CGroupBox::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QPainter painter(this);

	const int top = titleHeight() / 2;
	const QRect frame(0, top, width(), height() - top);

	// etched edge: the shadow line outside, the highlight line one pixel in and one pixel down and right of it
	painter.setPen(palette().color(QPalette::Mid));
	painter.setBrush(Qt::NoBrush);
	painter.drawRect(frame.adjusted(0, 0, -2, -2));
	painter.setPen(palette().color(QPalette::Light));
	painter.drawRect(frame.adjusted(1, 1, -1, -1));

	if (!m_Title.isEmpty())
	{
		const int textX = 8;
		const int textWidth = fontMetrics().horizontalAdvance(m_Title);
		const QRect caption(textX - 3, 0, qMin(textWidth + 6, width() - textX), titleHeight());
		painter.fillRect(caption, palette().color(backgroundRole()));
		style()->drawItemText(&painter, QRect(textX, 0, caption.width() - 3, titleHeight()), int(Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine), palette(), isEnabled(), m_Title, QPalette::WindowText);
	}
}

} // namespace NLMTLUI
