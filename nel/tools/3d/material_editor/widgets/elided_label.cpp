/**
 * \file elided_label.cpp
 * \brief A one line label that cuts its text with an ellipsis instead of growing the panel.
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

#include "widgets/elided_label.h"

#include <QFontMetrics>
#include <QHelpEvent>
#include <QPainter>
#include <QStyle>
#include <QToolTip>

namespace NLMTLUI {

CElidedLabel::CElidedLabel(const QString &text, QWidget *parent)
    : QWidget(parent)
    , m_Text(text)
{
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void CElidedLabel::setText(const QString &text)
{
	if (text == m_Text)
		return;
	m_Text = text;
	updateGeometry();
	update();
}

void CElidedLabel::setElideMode(Qt::TextElideMode mode)
{
	if (mode == m_ElideMode)
		return;
	m_ElideMode = mode;
	update();
}

void CElidedLabel::setAlignment(Qt::Alignment alignment)
{
	if (alignment == m_Alignment)
		return;
	m_Alignment = alignment;
	update();
}

QString CElidedLabel::displayedText() const
{
	// the width the text layout reads can sit a pixel beside the advance of the metrics (both round):
	// while the widget holds the whole text, the text is shown whole, as isElided says
	const QFontMetrics metrics = fontMetrics();
	if (width() >= metrics.horizontalAdvance(m_Text))
		return m_Text;
	return metrics.elidedText(m_Text, m_ElideMode, width());
}

bool CElidedLabel::isElided() const
{
	return fontMetrics().horizontalAdvance(m_Text) > width();
}

QSize CElidedLabel::sizeHint() const
{
	const QFontMetrics metrics = fontMetrics();
	return QSize(metrics.horizontalAdvance(m_Text), metrics.height());
}

QSize CElidedLabel::minimumSizeHint() const
{
	const QFontMetrics metrics = fontMetrics();
	return QSize(qMin(metrics.horizontalAdvance(m_Text), metrics.horizontalAdvance(QStringLiteral("..."))), metrics.height());
}

void CElidedLabel::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QPainter painter(this);
	style()->drawItemText(&painter, rect(), int(m_Alignment | Qt::TextSingleLine), palette(), isEnabled(), displayedText(), foregroundRole());
}

bool CElidedLabel::event(QEvent *event)
{
	if (event->type() == QEvent::ToolTip && toolTip().isEmpty())
	{
		const QHelpEvent *help = static_cast<const QHelpEvent *>(event);
		if (isElided())
			QToolTip::showText(help->globalPos(), m_Text, this);
		else
			QToolTip::hideText();
		return true;
	}
	return QWidget::event(event);
}

} // namespace NLMTLUI
