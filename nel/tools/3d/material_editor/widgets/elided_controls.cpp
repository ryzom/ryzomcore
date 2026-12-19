/**
 * \file elided_controls.cpp
 * \brief A check box and a push button whose text is cut with an ellipsis instead of being clipped.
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

#include "widgets/elided_controls.h"

#include <algorithm>

#include <QHelpEvent>
#include <QStyleOptionButton>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QToolTip>

namespace NLMTLUI {

namespace {

/// The width the text of a check box may have
int checkBoxTextWidth(const QCheckBox *box)
{
	QStyleOptionButton option;
	option.initFrom(box);
	const int reserved = box->style()->pixelMetric(QStyle::PM_IndicatorWidth, &option, box) + box->style()->pixelMetric(QStyle::PM_CheckBoxLabelSpacing, &option, box) + 2;
	return std::max(0, box->width() - reserved);
}

} // namespace

CElidedCheckBox::CElidedCheckBox(const QString &text, QWidget *parent)
    : QCheckBox(text, parent)
{
}

bool CElidedCheckBox::isElided() const
{
	return fontMetrics().horizontalAdvance(text()) > checkBoxTextWidth(this);
}

void CElidedCheckBox::setElideMode(Qt::TextElideMode mode)
{
	if (mode == m_ElideMode)
		return;
	m_ElideMode = mode;
	update();
}

QString CElidedCheckBox::shownText() const
{
	return fontMetrics().elidedText(text(), m_ElideMode, checkBoxTextWidth(this));
}

QSize CElidedCheckBox::minimumSizeHint() const
{
	// the box and a few letters: a layout can shrink the control
	const QSize full = QCheckBox::sizeHint();
	const int textWidth = fontMetrics().horizontalAdvance(text());
	const int cut = std::max(0, textWidth - fontMetrics().horizontalAdvance(QStringLiteral("abc...")));
	return QSize(full.width() - cut, full.height());
}

void CElidedCheckBox::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QStylePainter painter(this);
	QStyleOptionButton option;
	initStyleOption(&option);
	option.text = shownText();
	painter.drawControl(QStyle::CE_CheckBox, option);
}

bool CElidedCheckBox::event(QEvent *event)
{
	if (event->type() == QEvent::ToolTip && toolTip().isEmpty())
	{
		const QHelpEvent *help = static_cast<const QHelpEvent *>(event);
		if (isElided())
			QToolTip::showText(help->globalPos(), text(), this);
		else
			QToolTip::hideText();
		return true;
	}
	return QCheckBox::event(event);
}

CElidedPushButton::CElidedPushButton(const QString &text, QWidget *parent)
    : QPushButton(text, parent)
{
}

bool CElidedPushButton::isElided() const
{
	QStyleOptionButton option;
	initStyleOption(&option);
	return fontMetrics().horizontalAdvance(text()) > style()->subElementRect(QStyle::SE_PushButtonContents, &option, this).width();
}

QSize CElidedPushButton::minimumSizeHint() const
{
	const QSize full = QPushButton::sizeHint();
	const int textWidth = fontMetrics().horizontalAdvance(text());
	const int cut = std::max(0, textWidth - fontMetrics().horizontalAdvance(QStringLiteral("a...")));
	return QSize(full.width() - cut, full.height());
}

void CElidedPushButton::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QStylePainter painter(this);
	QStyleOptionButton option;
	initStyleOption(&option);
	const int available = style()->subElementRect(QStyle::SE_PushButtonContents, &option, this).width();
	option.text = fontMetrics().elidedText(text(), Qt::ElideRight, std::max(0, available));
	painter.drawControl(QStyle::CE_PushButton, option);
}

bool CElidedPushButton::event(QEvent *event)
{
	if (event->type() == QEvent::ToolTip && toolTip().isEmpty())
	{
		const QHelpEvent *help = static_cast<const QHelpEvent *>(event);
		if (isElided())
			QToolTip::showText(help->globalPos(), text(), this);
		else
			QToolTip::hideText();
		return true;
	}
	return QPushButton::event(event);
}

CElidedComboBox::CElidedComboBox(QWidget *parent)
    : QComboBox(parent)
{
}

int CElidedComboBox::textWidth() const
{
	QStyleOptionComboBox option;
	initStyleOption(&option);
	return style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, this).width();
}

bool CElidedComboBox::isElided() const
{
	return fontMetrics().horizontalAdvance(currentText()) > textWidth();
}

void CElidedComboBox::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	// as QComboBox paints itself, with the text cut to its field
	QStylePainter painter(this);
	painter.setPen(palette().color(QPalette::Text));
	QStyleOptionComboBox option;
	initStyleOption(&option);
	painter.drawComplexControl(QStyle::CC_ComboBox, option);
	option.currentText = fontMetrics().elidedText(option.currentText, Qt::ElideRight, std::max(0, textWidth()));
	painter.drawControl(QStyle::CE_ComboBoxLabel, option);
}

bool CElidedComboBox::event(QEvent *event)
{
	if (event->type() == QEvent::ToolTip && toolTip().isEmpty())
	{
		const QHelpEvent *help = static_cast<const QHelpEvent *>(event);
		if (isElided())
			QToolTip::showText(help->globalPos(), currentText(), this);
		else
			QToolTip::hideText();
		return true;
	}
	return QComboBox::event(event);
}

} // namespace NLMTLUI
