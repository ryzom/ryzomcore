/**
 * \file log_panel.cpp
 * \brief The Log tab under the view.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include "ui/log_panel.h"

#include <QDateTime>
#include <QEvent>
#include <QFontDatabase>
#include <QFontInfo>
#include <QMutexLocker>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QVBoxLayout>

#include <nel/misc/debug.h>
#include <nel/misc/displayer.h>
#include <nel/misc/log.h>

/// The lines of NeL's logs for the panel, from whatever thread logs them
class CLogPanel::CDisplayer : public NLMISC::IDisplayer
{
public:
	explicit CDisplayer(CLogPanel *panel)
	    : NLMISC::IDisplayer("MaterialEditorLogPanel")
	    , m_Panel(panel)
	{
	}

protected:
	void doDisplay(const NLMISC::CLog::TDisplayInfo &args, const char *message) override
	{
		TMessageTone tone = ToneInformation;
		switch (args.LogType)
		{
		case NLMISC::CLog::NL_LOG_DEBUG: tone = ToneDetail; break;
		case NLMISC::CLog::NL_LOG_WARNING: tone = ToneWarning; break;
		case NLMISC::CLog::NL_LOG_ERROR:
		case NLMISC::CLog::NL_LOG_ASSERT: tone = ToneError; break;
		default: break;
		}
		QString text = QString::fromUtf8(message);
		while (text.endsWith('\n') || text.endsWith('\r'))
			text.chop(1);
		// a raw line as it is; the others with their time and level, as the panoply preview's console says them
		if (args.LogType != NLMISC::CLog::NL_LOG_NO)
			text = QString("%1 %2 %3")
			           .arg(QDateTime::fromSecsSinceEpoch((qint64)args.Date).toString("HH:mm:ss"), QString::fromLatin1(logTypeToString(args.LogType)), text);
		m_Panel->post(tone, text);
	}

private:
	CLogPanel *m_Panel;
};

CLogPanel::CLogPanel(QWidget *parent)
    : QWidget(parent)
{
	m_View = new QPlainTextEdit();
	m_View->setObjectName("logView");
	m_View->setReadOnly(true);
	m_View->setUndoRedoEnabled(false);
	m_View->setMaximumBlockCount(MaxLines);
	m_View->setLineWrapMode(QPlainTextEdit::WidgetWidth);
	m_View->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
	// a font of even widths at the size of the window's text: Consolas where there is one, the system's fixed font otherwise
	QFont font("Consolas");
	font.setStyleHint(QFont::TypeWriter);
	if (!QFontInfo(font).fixedPitch())
		font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	font.setPointSizeF(this->font().pointSizeF());
	m_View->setFont(font);
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(m_View);

	m_Displayer.reset(new CDisplayer(this));
	// the logs exist once the debug system does, as for a line of a log macro
	NLMISC::createDebug();
	NLMISC::DebugLog->addDisplayer(m_Displayer.get());
	NLMISC::InfoLog->addDisplayer(m_Displayer.get());
	NLMISC::WarningLog->addDisplayer(m_Displayer.get());
	NLMISC::AssertLog->addDisplayer(m_Displayer.get());
	NLMISC::ErrorLog->addDisplayer(m_Displayer.get());
}

CLogPanel::~CLogPanel()
{
	// each log lets go of the displayer under its own lock, which a line holds while it is displayed
	NLMISC::DebugLog->removeDisplayer(m_Displayer.get());
	NLMISC::InfoLog->removeDisplayer(m_Displayer.get());
	NLMISC::WarningLog->removeDisplayer(m_Displayer.get());
	NLMISC::AssertLog->removeDisplayer(m_Displayer.get());
	NLMISC::ErrorLog->removeDisplayer(m_Displayer.get());
}

void CLogPanel::post(TMessageTone tone, const QString &text)
{
	SLine line;
	line.Tone = tone;
	line.Text = text;
	QMutexLocker lock(&m_Mutex);
	m_Pending.push_back(line);
	if (m_FlushPosted)
		return;
	m_FlushPosted = true;
	// one flush for the lines of a burst; dropped with the panel
	QMetaObject::invokeMethod(this, [this]() { flush(); }, Qt::QueuedConnection);
}

void CLogPanel::flush()
{
	std::vector<SLine> lines;
	{
		QMutexLocker lock(&m_Mutex);
		lines.swap(m_Pending);
		m_FlushPosted = false;
	}
	if (lines.empty())
		return;
	// the view follows the new lines while it is at its end; read back from further up, it stays there
	QScrollBar *bar = m_View->verticalScrollBar();
	const bool atEnd = bar->value() >= bar->maximum();
	for (const SLine &line : lines)
		append(line);
	if (atEnd)
		bar->setValue(bar->maximum());
}

void CLogPanel::append(const SLine &line)
{
	m_Lines.push_back(line);
	while ((int)m_Lines.size() > MaxLines)
		m_Lines.pop_front();
	QTextCharFormat format;
	format.setForeground(messageColour(palette(), line.Tone));
	QTextCursor cursor(m_View->document());
	cursor.movePosition(QTextCursor::End);
	if (!m_View->document()->isEmpty())
		cursor.insertBlock();
	cursor.insertText(line.Text, format);
}

void CLogPanel::redraw()
{
	const std::deque<SLine> lines = m_Lines;
	m_Lines.clear();
	m_View->clear();
	for (const SLine &line : lines)
		append(line);
}

void CLogPanel::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::PaletteChange)
		redraw();
}
