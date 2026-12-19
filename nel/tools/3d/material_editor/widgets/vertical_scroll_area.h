/**
 * \file vertical_scroll_area.h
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

#ifndef MTLED_VERTICAL_SCROLL_AREA_H
#define MTLED_VERTICAL_SCROLL_AREA_H

#include <QScrollArea>

namespace NLMTLUI {

/// A scroll area for a widget that adapts to the width it gets (its lines wrap, its rows take two lines): the widget is
/// always as wide as the area shows, and scrolls up and down where it is higher than the area. The area has no bar
/// to scroll sideways, and needs none: it is never narrower than the least width of its widget, with the bar at its
/// side, so a layout or a splitter cannot make it narrower than the widget can be made.
class CVerticalScrollArea : public QScrollArea
{
public:
	explicit CVerticalScrollArea(QWidget *parent = nullptr);

	QSize minimumSizeHint() const override;

protected:
	bool event(QEvent *event) override;
};

} // namespace NLMTLUI

#endif // MTLED_VERTICAL_SCROLL_AREA_H
