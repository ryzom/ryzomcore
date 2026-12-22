/**
 * \file wrapping_label.cpp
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

#include "widgets/wrapping_label.h"

namespace NLMTLUI {

CWrappingLabel::CWrappingLabel(const QString &text, QWidget *parent)
    : QLabel(text, parent)
{
	setWordWrap(true);
	QSizePolicy policy(QSizePolicy::Ignored, QSizePolicy::Minimum);
	policy.setHeightForWidth(true);
	setSizePolicy(policy);
}

QSize CWrappingLabel::sizeHint() const
{
	return QSize(0, QLabel::heightForWidth(QWIDGETSIZE_MAX));
}

QSize CWrappingLabel::minimumSizeHint() const
{
	return sizeHint();
}

QString shortWords(const QString &text, int most)
{
	QString out;
	int start = 0;
	const auto word = [&](int end) {
		const int length = end - start;
		const int half = (most - 3) / 2;
		out += length > most ? text.mid(start, half) + "..." + text.mid(end - half, half) : text.mid(start, length);
	};
	for (int i = 0; i < text.size(); ++i)
	{
		// (a name stands in quotes: they stay)
		if (!text[i].isSpace() && text[i] != '\'')
			continue;
		word(i);
		out += text[i];
		start = i + 1;
	}
	word(text.size());
	return out;
}

} // namespace NLMTLUI
