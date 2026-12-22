/**
 * \file note_list.cpp
 * \brief What a panel has to say about what it shows, a short line each with the mark of its
 * severity.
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

#include "ui/note_list.h"
#include "icons.h"
#include "ui/messages_panel.h"
#include "ui/tool_tips.h"
#include "widgets/derived_palette.h"
#include "widgets/elided_label.h"
#include "widgets/severity_colours.h"

#include <QEvent>
#include <QGridLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

namespace {

/// The height of the box of the details: it scrolls beyond, so that the controls of the panel stay in reach
const int s_DetailsHeight = 130;
/// The lines of a tooltip: a longer text (the receivers of a scene that all failed) ends there with the number of the others
const int s_ToolTipLines = 24;

NLMTLUI::TSeverity severityOf(TProblemLevel level)
{
	return level == ProblemError ? NLMTLUI::TSeverity::Error : (level == ProblemWarning ? NLMTLUI::TSeverity::Warning : NLMTLUI::TSeverity::Note);
}

/// The tooltip of a text, cut to the lines a tooltip can show; cut says that it was
QString toolTipOf(const QString &text, bool &cut)
{
	const QStringList lines = text.split('\n');
	cut = lines.size() > s_ToolTipLines;
	return cut ? QStringList(lines.mid(0, s_ToolTipLines)).join('\n') + QString("\n... and %1 more lines (Details has all)").arg(lines.size() - s_ToolTipLines) : text;
}

} // namespace

QString shortReason(const QString &reason)
{
	QString first = reason;
	// (a quote after a letter is an apostrophe)
	static const QRegularExpression folders("(?<![A-Za-z0-9])'[^'\\n]*[/\\\\]([^'/\\\\\\n]+)'");
	first.replace(folders, "'\\1'");
	// up to the end of what is wrong: what follows is why, and what to do (a colon or a full stop outside brackets)
	int depth = 0;
	for (int i = 0; i + 1 < first.size(); ++i)
	{
		const QChar c = first[i];
		depth += c == '(' ? 1 : (c == ')' ? -1 : 0);
		if (depth <= 0 && (c == ':' || c == '.' || c == ';') && first[i + 1].isSpace())
		{
			first.truncate(i);
			break;
		}
	}
	if (first.endsWith('.'))
		first.chop(1);
	// (nor a remark in brackets at its end)
	static const QRegularExpression remark("\\s*\\([^()]*\\)$");
	first.remove(remark);
	return first;
}

SNote readOnlyNote(const QString &reason)
{
	QString first = shortReason(reason);
	if (!first.contains("read-only", Qt::CaseInsensitive))
	{
		if (first.size() > 1 && first[1].isLower())
			first[0] = first[0].toLower();
		first.prepend("Read-only: ");
	}
	return SNote(ProblemWarning, first, reason);
}

CNoteList::CNoteList(const QString &name, QWidget *parent)
    : QWidget(parent)
    , m_Name(name)
{
	setObjectName(name);
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(2);
	m_Grid = new QGridLayout();
	m_Grid->setContentsMargins(0, 0, 0, 0);
	m_Grid->setHorizontalSpacing(4);
	m_Grid->setVerticalSpacing(1);
	m_Grid->setColumnStretch(1, 1);
	layout->addLayout(m_Grid);
	m_DetailsButton = new QToolButton(this);
	m_DetailsButton->setObjectName(name + "Details");
	m_DetailsButton->setText("Details");
	m_DetailsButton->setCheckable(true);
	m_DetailsButton->setAutoRaise(true);
	m_DetailsButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_DetailsButton->setFocusPolicy(Qt::TabFocus);
	m_DetailsButton->setFixedHeight(fontMetrics().height() + 2);
	m_DetailsButton->hide();
	connect(m_DetailsButton, &QToolButton::clicked, this, [this](bool checked) { setDetailsShown(checked); });
	m_DetailsBox = new QPlainTextEdit(this);
	m_DetailsBox->setObjectName(name + "Texts");
	m_DetailsBox->setReadOnly(true);
	m_DetailsBox->setMinimumWidth(0);
	m_DetailsBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	m_DetailsBox->setFixedHeight(s_DetailsHeight);
	m_DetailsBox->hide();
	layout->addWidget(m_DetailsBox);
	updateDetails();
	hide();
}

QPixmap CNoteList::mark(TProblemLevel level, const QPalette &palette)
{
	return level == ProblemInformation ? Icons::information().pixmap(14, 14) : CMessagesPanel::levelIcon(level, palette).pixmap(12, 12);
}

void CNoteList::setNotes(const QVector<SNote> &notes)
{
	// (the panels say their notes again at every change of what they show)
	if (notes == m_Notes)
		return;
	m_Notes = notes;
	rebuild();
}

QStringList CNoteList::lines() const
{
	QStringList lines;
	for (const SLine &line : m_Lines)
		lines << line.Text->text();
	return lines;
}

QString CNoteList::fullText() const
{
	QStringList texts;
	for (const SNote &note : m_Notes)
		texts << note.full();
	return texts.join("\n");
}

QString CNoteList::lineToolTip(int line) const
{
	return m_Lines[line].Text->toolTip();
}

void CNoteList::setDetailsShown(bool shown)
{
	m_DetailsShown = shown;
	updateDetails();
}

void CNoteList::updateDetails()
{
	m_DetailsButton->setVisible(m_HasDetails);
	m_DetailsButton->setChecked(m_DetailsShown);
	m_DetailsButton->setArrowType(m_DetailsShown ? Qt::DownArrow : Qt::RightArrow);
	m_DetailsButton->setToolTip(m_DetailsShown ? "Close the texts" : "Show the texts in full");
	m_DetailsBox->setVisible(m_HasDetails && m_DetailsShown);
}

void CNoteList::rebuild()
{
	struct SWanted
	{
		TProblemLevel Level;
		QString Text;
		QString ToolTip;
	};
	QVector<SWanted> wanted;
	QStringList texts;
	m_HasDetails = false;
	for (TProblemLevel level : { ProblemError, ProblemWarning, ProblemInformation })
	{
		QVector<SNote> of;
		for (const SNote &note : m_Notes)
		{
			if (note.Level == level)
				of << note;
		}
		if (of.isEmpty())
			continue;
		const bool information = level == ProblemInformation;
		// the information in a line of its own only while there is little of it; an error or a warning beside those counted
		int shown = of.size();
		if (information && shown > MaxInformation)
			shown = 0;
		else if (!information && shown > MaxLines)
			shown = MaxLines - 1;
		QStringList counted;
		for (int i = 0; i < of.size(); ++i)
		{
			const QString full = of[i].full();
			texts << full;
			if (i < shown)
			{
				const QString line = of[i].line();
				wanted << SWanted { level, line, full == line ? QString() : full };
				m_HasDetails = m_HasDetails || (!information && (full != line || line.size() > LongLine));
			}
			else
			{
				counted << full;
			}
		}
		if (!counted.isEmpty())
		{
			const QString words = information ? QString("%1 notes") : (level == ProblemError ? QString("%1 more errors") : QString("%1 more warnings"));
			wanted << SWanted { level, words.arg(counted.size()), counted.join("\n\n") };
			m_HasDetails = true;
		}
	}
	// the lines of a list that says the same number of things of the same levels stay, with their new texts (a progress that
	// counts, under the pointer)
	bool same = wanted.size() == m_Lines.size();
	for (int i = 0; same && i < wanted.size(); ++i)
		same = wanted[i].Level == m_Lines[i].Level;
	if (!same)
	{
		for (const SLine &line : m_Lines)
		{
			delete line.Mark;
			delete line.Text;
		}
		m_Lines.clear();
		m_Grid->removeWidget(m_DetailsButton);
		for (const SWanted &line : wanted)
			addLine(line.Level);
		// (at the end of the first line)
		if (!m_Lines.isEmpty())
			m_Grid->addWidget(m_DetailsButton, 0, 2, Qt::AlignRight | Qt::AlignVCenter);
	}
	for (int i = 0; i < wanted.size(); ++i)
	{
		bool cut = false;
		const QString toolTip = toolTipOf(wanted[i].ToolTip, cut);
		m_HasDetails = m_HasDetails || cut;
		m_Lines[i].Text->setText(wanted[i].Text);
		m_Lines[i].Text->setToolTip(toolTip);
		m_Lines[i].Mark->setToolTip(toolTip.isEmpty() ? wanted[i].Text : toolTip);
	}
	const QString text = texts.join("\n\n");
	if (m_DetailsBox->toPlainText() != text)
		m_DetailsBox->setPlainText(text);
	updateDetails();
	setVisible(!m_Lines.isEmpty());
}

void CNoteList::addLine(TProblemLevel level)
{
	const int row = m_Lines.size();
	SLine line;
	line.Level = level;
	line.Mark = new QLabel(this);
	line.Mark->setObjectName(QString("%1Mark%2").arg(m_Name).arg(row));
	line.Mark->setPixmap(mark(level, palette()));
	line.Mark->setFixedWidth(16);
	line.Mark->setAlignment(Qt::AlignCenter);
	line.Mark->installEventFilter(this);
	line.Text = new NLMTLUI::CElidedLabel(QString(), this);
	line.Text->setObjectName(QString("%1Line%2").arg(m_Name).arg(row));
	line.Text->installEventFilter(this);
	// an error and a warning in the colour of their severity, of the theme in force
	const NLMTLUI::TSeverity severity = severityOf(level);
	NLMTLUI::setDerivedPalette(line.Text,
	    [severity](const QPalette &inherited, QPalette &own) { own.setColor(QPalette::WindowText, NLMTLUI::severityColour(inherited, severity)); });
	m_Grid->addWidget(line.Mark, row, 0);
	m_Grid->addWidget(line.Text, row, 1);
	line.Mark->show();
	line.Text->show();
	m_Lines << line;
}

void CNoteList::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() != QEvent::PaletteChange)
		return;
	for (const SLine &line : m_Lines)
		line.Mark->setPixmap(mark(line.Level, palette()));
}

bool CNoteList::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::MouseButtonPress)
	{
		QWidget *widget = qobject_cast<QWidget *>(watched);
		if (widget && !widget->toolTip().isEmpty())
			QToolTip::showText(widget->mapToGlobal(QPoint(0, widget->height())), wrappedToolTip(widget->toolTip()), widget);
	}
	return QWidget::eventFilter(watched, event);
}
