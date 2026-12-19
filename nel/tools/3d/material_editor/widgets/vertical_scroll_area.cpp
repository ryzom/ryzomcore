/**
 * \file vertical_scroll_area.cpp
 * \brief A scroll area that scrolls up and down only: it is never narrower than its widget can be made.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#include "widgets/vertical_scroll_area.h"

#include <QEvent>
#include <QScrollBar>

namespace NLMTLUI {

CVerticalScrollArea::CVerticalScrollArea(QWidget *parent)
    : QScrollArea(parent)
{
	setWidgetResizable(true);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

QSize CVerticalScrollArea::minimumSizeHint() const
{
	QSize hint = QScrollArea::minimumSizeHint();
	if (widget())
	{
		// the least width of the widget, the bar beside it and the frame around both
		const int least = qMax(widget()->minimumSizeHint().width(), widget()->minimumWidth());
		hint.setWidth(qMax(hint.width(), least + verticalScrollBar()->sizeHint().width() + 2 * frameWidth()));
	}
	return hint;
}

bool CVerticalScrollArea::event(QEvent *event)
{
	// the widget asks for another layout: its least width may be another one
	if (event->type() == QEvent::LayoutRequest)
		updateGeometry();
	return QScrollArea::event(event);
}

} // namespace NLMTLUI
