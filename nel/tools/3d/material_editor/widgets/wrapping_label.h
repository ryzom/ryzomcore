/**
 * \file wrapping_label.h
 * \brief A label of several lines that takes the width it is given.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#ifndef MTLED_WRAPPING_LABEL_H
#define MTLED_WRAPPING_LABEL_H

#include <QLabel>
#include <QString>

namespace NLMTLUI {

/// A label of several lines that takes the width it is given: its words wrap, it asks for no width of its own (a word longer
/// than its width widens no panel: shortWords), and it is as high as its lines are at the width it has.
class CWrappingLabel : public QLabel
{
public:
	explicit CWrappingLabel(const QString &text = QString(), QWidget *parent = nullptr);

	/// The least height at any width: its text in one line. (A label that wraps says the height of its text at a width of
	/// its own choice, which is more than the panel needs where it is wider than that; the layout asks for the height at
	/// the width it gives.)
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
};

/// A text with each word longer than most characters (a name, a path) cut in its middle, where names often agree: such a word
/// takes no line of its own and is not cut off at the edge of a label. The tooltip of the label has the text whole.
QString shortWords(const QString &text, int most = 40);

} // namespace NLMTLUI

#endif // MTLED_WRAPPING_LABEL_H
