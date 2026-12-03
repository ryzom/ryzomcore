/**
 * \file group_box.h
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

#ifndef MTLED_GROUP_BOX_H
#define MTLED_GROUP_BOX_H

#include <QWidget>

namespace NLMTLUI {

/// A captioned frame that only draws: the controls inside it are siblings placed by the layout, not children. The
/// frame is the two line etched edge of the old dialog group boxes (a shadow line and a highlight line one pixel
/// apart, square corners); Fusion's group box has a rounded single line frame and puts the caption above it, which
/// is the look the artists of the old tooling do not know.
class CGroupBox : public QWidget
{
	Q_OBJECT

public:
	explicit CGroupBox(const QString &title = QString(), QWidget *parent = nullptr);

	QString title() const { return m_Title; }
	void setTitle(const QString &title);

	/// The height of the caption, which the top edge of the frame runs through the middle of
	int titleHeight() const;

	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	QString m_Title;
};

} // namespace NLMTLUI

#endif // MTLED_GROUP_BOX_H
