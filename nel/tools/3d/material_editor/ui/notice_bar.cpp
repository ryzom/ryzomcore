/**
 * \file notice_bar.cpp
 * \brief The bar above the view for what concerns the whole file and waits for the user: a file changed on disk, a save that failed.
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

#include "ui/notice_bar.h"

#include <QEvent>
#include <QLabel>
#include <QPushButton>
#include <QToolTip>

#include "ui/note_list.h"
#include "ui/tool_tips.h"
#include "widgets/derived_palette.h"

namespace {

const int s_MarginX = 8;
const int s_MarginY = 5;
const int s_Spacing = 6;
const int s_MarkWidth = 16;
/// The width the text of a notice has at least beside its buttons; they go under it in a narrower row.
const int s_TextWidth = 240;

/// The ground of a notice: a pale colour of its level on a light theme, a dark one on a dark theme
QColor groundColour(TProblemLevel level, const QPalette &palette)
{
	const bool dark = palette.color(QPalette::Window).lightness() < 128;
	if (level == ProblemError)
		return dark ? QColor(0x5C, 0x2B, 0x24) : QColor(0xFB, 0xDC, 0xD6);
	if (level == ProblemWarning)
		return dark ? QColor(0x5A, 0x48, 0x20) : QColor(0xFF, 0xF1, 0xC4);
	return dark ? QColor(0x24, 0x3C, 0x55) : QColor(0xDD, 0xEA, 0xF7);
}

} // namespace

CFileNoticeRow::CFileNoticeRow(QWidget *parent)
    : QFrame(parent)
    , m_Mark(new QLabel(this))
    , m_Text(new QLabel(this))
{
	setFrameShape(QFrame::StyledPanel);
	setAutoFillBackground(true);
	m_Mark->setAlignment(Qt::AlignCenter);
	m_Text->setTextFormat(Qt::PlainText);
	m_Text->setWordWrap(true);
	m_Text->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	m_Mark->installEventFilter(this);
	m_Text->installEventFilter(this);
}

void CFileNoticeRow::setNotice(const SFileNotice &notice)
{
	const bool level = m_Notice.Id.isEmpty() || m_Notice.Level != notice.Level;
	bool buttons = m_Notice.Actions.size() == notice.Actions.size();
	for (int i = 0; buttons && i < notice.Actions.size(); ++i)
		buttons = m_Notice.Actions[i].Id == notice.Actions[i].Id;
	m_Notice = notice;
	setObjectName(notice.Id);
	m_Mark->setObjectName(notice.Id + "Mark");
	m_Text->setObjectName(notice.Id + "Text");
	m_Text->setText(notice.Text);
	m_Text->setToolTip(notice.ToolTip);
	m_Mark->setToolTip(notice.ToolTip.isEmpty() ? notice.Text : notice.ToolTip);
	if (level)
	{
		NLMTLUI::setDerivedPalette(this, [level = notice.Level](const QPalette &inherited, QPalette &own) { own.setColor(QPalette::Window, groundColour(level, inherited)); });
		m_Mark->setPixmap(CNoteList::mark(notice.Level, palette()));
	}
	// (the same buttons stay, with what they say now: one under the pointer is not taken away)
	if (!buttons)
	{
		for (QPushButton *button : m_Buttons)
		{
			// (one of them may be what brought the notice here)
			button->hide();
			button->setObjectName(QString());
			button->deleteLater();
		}
		m_Buttons.clear();
		for (const SFileNotice::SAction &action : notice.Actions)
		{
			QPushButton *button = new QPushButton(this);
			button->setObjectName(action.Id);
			connect(button, &QPushButton::clicked, this, [this, id = action.Id]() { emit triggered(m_Notice.Id, id); });
			button->show();
			m_Buttons << button;
		}
	}
	for (int i = 0; i < m_Buttons.size(); ++i)
	{
		m_Buttons[i]->setText(notice.Actions[i].Text);
		m_Buttons[i]->setToolTip(notice.Actions[i].ToolTip);
		m_Buttons[i]->setEnabled(notice.Actions[i].Enabled);
	}
	place();
}

QPushButton *CFileNoticeRow::button(const QString &action) const
{
	for (QPushButton *button : m_Buttons)
	{
		if (button->objectName() == action)
			return button;
	}
	return nullptr;
}

QSize CFileNoticeRow::buttonsSize() const
{
	QSize size(0, 0);
	for (const QPushButton *button : m_Buttons)
	{
		const QSize hint = button->sizeHint();
		size = QSize(size.width() + (size.width() > 0 ? s_Spacing : 0) + hint.width(), qMax(size.height(), hint.height()));
	}
	return size;
}

bool CFileNoticeRow::isStacked(int width, int &textWidth) const
{
	const int inner = width - 2 * s_MarginX - s_MarkWidth - s_Spacing;
	const int buttons = buttonsSize().width();
	const int beside = inner - (buttons > 0 ? buttons + s_Spacing : 0);
	const bool stacked = buttons > 0 && beside < s_TextWidth;
	textWidth = qMax(1, stacked ? inner : beside);
	return stacked;
}

int CFileNoticeRow::heightForWidth(int width) const
{
	int textWidth;
	const bool stacked = isStacked(width, textWidth);
	const int text = m_Text->heightForWidth(textWidth), buttons = buttonsSize().height();
	return 2 * s_MarginY + (stacked ? text + s_Spacing + buttons : qMax(text, buttons));
}

QSize CFileNoticeRow::sizeHint() const
{
	const int width = 2 * s_MarginX + s_MarkWidth + s_Spacing + m_Text->sizeHint().width() + s_Spacing + buttonsSize().width();
	return QSize(width, heightForWidth(width));
}

QSize CFileNoticeRow::minimumSizeHint() const
{
	return QSize(2 * s_MarginX + buttonsSize().width(), 2 * s_MarginY + buttonsSize().height());
}

void CFileNoticeRow::place()
{
	int textWidth;
	const bool stacked = isStacked(width(), textWidth);
	const QSize buttons = buttonsSize();
	const int textHeight = stacked ? m_Text->heightForWidth(textWidth) : height() - 2 * s_MarginY;
	m_Text->setGeometry(s_MarginX + s_MarkWidth + s_Spacing, s_MarginY, textWidth, textHeight);
	m_Mark->setGeometry(s_MarginX, s_MarginY, s_MarkWidth, stacked ? m_Text->fontMetrics().height() : textHeight);
	// the buttons at the right end, beside the text or under it
	int x = width() - s_MarginX - buttons.width();
	const int y = stacked ? s_MarginY + textHeight + s_Spacing : (height() - buttons.height()) / 2;
	for (QPushButton *button : m_Buttons)
	{
		const int wide = button->sizeHint().width();
		button->setGeometry(x, y, wide, buttons.height());
		x += wide + s_Spacing;
	}
}

void CFileNoticeRow::resizeEvent(QResizeEvent *event)
{
	QFrame::resizeEvent(event);
	place();
}

void CFileNoticeRow::changeEvent(QEvent *event)
{
	QFrame::changeEvent(event);
	if (event->type() == QEvent::PaletteChange && !m_Notice.Id.isEmpty())
		m_Mark->setPixmap(CNoteList::mark(m_Notice.Level, palette()));
}

bool CFileNoticeRow::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::MouseButtonPress && !m_Notice.ToolTip.isEmpty())
	{
		if (QWidget *widget = qobject_cast<QWidget *>(watched))
			QToolTip::showText(widget->mapToGlobal(QPoint(0, widget->height())), wrappedToolTip(m_Notice.ToolTip), widget);
	}
	return QFrame::eventFilter(watched, event);
}

CFileNoticeBar::CFileNoticeBar(QWidget *parent)
    : QWidget(parent)
{
	setObjectName("fileNotices");
	hide();
}

CFileNoticeRow *CFileNoticeBar::row(const QString &id) const
{
	for (CFileNoticeRow *row : m_Rows)
	{
		if (row->notice().Id == id)
			return row;
	}
	return nullptr;
}

QVector<SFileNotice> CFileNoticeBar::notices() const
{
	QVector<SFileNotice> notices;
	for (const CFileNoticeRow *row : m_Rows)
		notices << row->notice();
	return notices;
}

void CFileNoticeBar::setNotice(const SFileNotice &notice)
{
	CFileNoticeRow *shown = row(notice.Id);
	if (!shown || shown->notice().Level != notice.Level)
	{
		if (shown)
		{
			m_Rows.removeAll(shown);
		}
		else
		{
			shown = new CFileNoticeRow(this);
			connect(shown, &CFileNoticeRow::triggered, this, &CFileNoticeBar::triggered);
		}
		// under those as serious as it is, which came before
		int at = 0;
		while (at < m_Rows.size() && m_Rows[at]->notice().Level >= notice.Level)
			++at;
		m_Rows.insert(at, shown);
	}
	shown->setNotice(notice);
	shown->show();
	show();
	place();
	emit changed();
}

void CFileNoticeBar::clearNotice(const QString &id)
{
	CFileNoticeRow *gone = row(id);
	if (!gone)
		return;
	m_Rows.removeAll(gone);
	// (its button may be what cleared it)
	gone->hide();
	gone->setObjectName(QString());
	gone->deleteLater();
	setVisible(!m_Rows.isEmpty());
	place();
	emit changed();
}

int CFileNoticeBar::heightForWidth(int width) const
{
	int height = 0;
	for (const CFileNoticeRow *row : m_Rows)
		height += row->heightForWidth(width);
	return height;
}

QSize CFileNoticeBar::sizeHint() const
{
	QSize size(0, 0);
	for (const CFileNoticeRow *row : m_Rows)
		size = QSize(qMax(size.width(), row->sizeHint().width()), size.height() + row->sizeHint().height());
	return size;
}

QSize CFileNoticeBar::minimumSizeHint() const
{
	QSize size(0, 0);
	for (const CFileNoticeRow *row : m_Rows)
		size = QSize(qMax(size.width(), row->minimumSizeHint().width()), size.height() + row->minimumSizeHint().height());
	return size;
}

void CFileNoticeBar::place()
{
	int y = 0;
	for (CFileNoticeRow *row : m_Rows)
	{
		const int height = row->heightForWidth(width());
		row->setGeometry(0, y, width(), height);
		y += height;
	}
}

void CFileNoticeBar::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	place();
}

CViewColumn::CViewColumn(CFileNoticeBar *notices, QWidget *view, QWidget *parent)
    : QWidget(parent)
    , m_Notices(notices)
    , m_View(view)
{
	setObjectName("viewColumn");
	const bool shown = !notices->isHidden();
	notices->setParent(this);
	notices->setVisible(shown);
	view->setParent(this);
	view->show();
	// (the least size of the view without a notice; the notices take of it, so that the window never grows by one)
	setMinimumSize(200, 150);
	connect(notices, &CFileNoticeBar::changed, this, &CViewColumn::place);
}

QSize CViewColumn::sizeHint() const
{
	return m_View->sizeHint();
}

void CViewColumn::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	place();
}

void CViewColumn::place()
{
	const int notices = m_Notices->isHidden() ? 0 : qMin(m_Notices->heightForWidth(width()), height() - 1);
	m_Notices->setGeometry(0, 0, width(), qMax(0, notices));
	m_View->setGeometry(0, notices, width(), height() - notices);
}
