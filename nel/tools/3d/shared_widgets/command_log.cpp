/*

Copyright (C) 2010-2015  by authors
Author: Jan Boon <jan.boon@kaetemi.be>
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this
  list of conditions and the following disclaimer.

* Redistributions in binary form must reproduce the above copyright notice,
  this list of conditions and the following disclaimer in the documentation
  and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

*/

#include <nel/misc/types_nl.h>
#include "command_log.h"

// STL includes
#include <algorithm>

// Qt includes
#include <QAction>
#include <QDateTime>
#include <QEvent>
#include <QFontDatabase>
#include <QFontInfo>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>
#include <QShowEvent>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

// NeL includes
#include <nel/misc/debug.h>
#include <nel/misc/command.h>
#include <nel/misc/common.h>
#include <nel/misc/path.h>
#include <nel/misc/window_displayer.h>

// Project includes

using namespace std;
using namespace NLMISC;

namespace NLQT {

namespace {

/// The commands Up and Down go through, as servdash's console keeps them.
const int s_MaxHistory = 200;
/// QLineEdit's own margin between its frame and its text, and the room between the completion and the help at the right.
const int s_LineMargin = 2;
const int s_HelpGap = 24;

/// A font of even widths: the system's fixed font, else Consolas or the typewriter face the platform has.
QFont evenFont(const QFont &like)
{
	QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	if (!QFontInfo(font).fixedPitch())
	{
		font = QFont("Consolas");
		font.setStyleHint(QFont::TypeWriter);
	}
	font.setPointSizeF(like.pointSizeF());
	return font;
}

/// The commands of the registry of the process
class CCommandCollector : public ICommandRegistryListener
{
public:
	std::vector<CCommandLineEdit::SCommand> Commands;

	void onCommandAdded(const std::string &name, TCommandEntryKind kind, const std::string &args, const std::string &help) NL_OVERRIDE
	{
		CCommandLineEdit::SCommand command;
		command.Name = name;
		command.Kind = kind;
		command.Args = args;
		command.Help = help;
		Commands.push_back(command);
	}
	void onCommandRemoved(const std::string &name) NL_OVERRIDE { nlunreferenced(name); }
};

bool startsWith(const std::string &name, const std::string &start, bool caseSensitive)
{
	if (name.size() < start.size())
		return false;
	return caseSensitive ? name.compare(0, start.size(), start) == 0 : NLMISC::toLowerAscii(name.substr(0, start.size())) == NLMISC::toLowerAscii(start);
}

} // namespace

QColor logTypeColor(CLog::TLogType type, const QPalette &palette)
{
	// NeL's console colours (CWindowDisplayer::doDisplay); the other lines in the text colour
	QColor color;
	if (type == CLog::LOG_ERROR || type == CLog::LOG_ASSERT)
		color = QColor(0xFF, 0x00, 0x00);
	else if (type == CLog::NL_LOG_WARNING)
		color = QColor(0x80, 0x00, 0x00);
	else if (type == CLog::NL_LOG_DEBUG)
		color = QColor(0x80, 0x80, 0x80);
	else
		return palette.color(QPalette::Text);
	// as servdash's console derives them (Icons::logColor, kept alike by hand): a colour that would sink into a dark background
	// is brightened, keeping its hue
	const bool dark = palette.color(QPalette::Base).lightness() < 128;
	if (dark && color.lightness() < 110)
	{
		QColor bright = color.toHsl();
		bright.setHsl(bright.hue(), bright.saturation(), 160);
		return bright.toRgb();
	}
	return color;
}

QColor logDimColor(const QPalette &palette)
{
	// servdash's Icons::dimColor
	const QColor text = palette.color(QPalette::Text);
	const QColor base = palette.color(QPalette::Base);
	return QColor((text.red() + base.red()) / 2, (text.green() + base.green()) / 2, (text.blue() + base.blue()) / 2);
}

// *** the command line ***

CCommandLineEdit::CCommandLineEdit(QWidget *parent)
    : QLineEdit(parent)
    , m_Completion(true)
    , m_CompletionIndex(0)
{
	connect(this, &QLineEdit::textChanged, this, [this]() { m_CompletionIndex = 0; });
}

void CCommandLineEdit::setCompletion(bool completion)
{
	m_Completion = completion;
	update();
}

bool CCommandLineEdit::suggestion(std::vector<SCommand> &candidates, int &index, bool &naming) const
{
	candidates.clear();
	const std::string input = text().toUtf8().constData();
	if (!m_Completion || input.empty())
		return false;
	CCommandCollector registry;
	CCommandRegistry::getInstance().listCommands(registry);
	const std::string::size_type space = input.find(' ');
	if (space == std::string::npos)
	{
		// the names that start with the word, those of its letter case first, each group in the order of the names
		std::vector<SCommand> loose;
		for (size_t i = 0; i < registry.Commands.size(); ++i)
		{
			if (startsWith(registry.Commands[i].Name, input, true))
				candidates.push_back(registry.Commands[i]);
			else if (startsWith(registry.Commands[i].Name, input, false))
				loose.push_back(registry.Commands[i]);
		}
		candidates.insert(candidates.end(), loose.begin(), loose.end());
		if (candidates.empty())
			return false;
		index = m_CompletionIndex % (int)candidates.size();
		naming = true;
		return true;
	}
	// the name typed: its arguments and help
	const std::string word = input.substr(0, space);
	const SCommand *found = nullptr;
	for (size_t i = 0; i < registry.Commands.size() && !found; ++i)
		if (registry.Commands[i].Name == word)
			found = &registry.Commands[i];
	for (size_t i = 0; i < registry.Commands.size() && !found; ++i)
		if (NLMISC::toLowerAscii(registry.Commands[i].Name) == NLMISC::toLowerAscii(word))
			found = &registry.Commands[i];
	if (!found)
		return false;
	candidates.push_back(*found);
	index = 0;
	naming = false;
	return true;
}

bool CCommandLineEdit::focusNextPrevChild(bool next)
{
	// Tab and Shift+Tab come here before keyPressEvent: with a name to complete they are its keys
	std::vector<SCommand> candidates;
	int index = 0;
	bool naming = false;
	if (suggestion(candidates, index, naming) && naming)
	{
		if (next)
		{
			const SCommand &command = candidates[index];
			setText(QString::fromUtf8(command.Name.c_str()) + (command.Kind == HandlerEntryKind ? "." : " "));
			m_CompletionIndex = 0;
		}
		else if (candidates.size() > 1)
		{
			++m_CompletionIndex;
		}
		update();
		return true;
	}
	return QLineEdit::focusNextPrevChild(next);
}

void CCommandLineEdit::paintEvent(QPaintEvent *event)
{
	QLineEdit::paintEvent(event);
	std::vector<SCommand> candidates;
	int index = 0;
	bool naming = false;
	if (!suggestion(candidates, index, naming))
		return;
	const SCommand &command = candidates[index];

	QStyleOptionFrame option;
	initStyleOption(&option);
	const QRect contents = style()->subElementRect(QStyle::SE_LineEditContents, &option, this).adjusted(s_LineMargin, 0, -s_LineMargin, 0);
	const QFontMetrics metrics = fontMetrics();
	const int textEnd = contents.left() + metrics.horizontalAdvance(text());
	if (textEnd > contents.right())
		return; // the text scrolls: nothing fits after it

	QPainter painter(this);
	painter.setFont(font());
	painter.setPen(logDimColor(palette()));
	// the rest of the name and its arguments, right after the text
	int ghostEnd = textEnd;
	if (naming)
	{
		QString ghost = QString::fromUtf8(command.Name.c_str()).mid(text().size());
		if (command.Kind == HandlerEntryKind)
			ghost += ".";
		else if (!command.Args.empty())
			ghost += " " + QString::fromUtf8(command.Args.c_str());
		const QRect ghostRect(textEnd, contents.top(), contents.right() - textEnd + 1, contents.height());
		const QString shown = metrics.elidedText(ghost, Qt::ElideRight, ghostRect.width());
		painter.drawText(ghostRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, shown);
		ghostEnd = textEnd + metrics.horizontalAdvance(shown);
	}
	// the help at the right, when there is room for it
	QString help = QString::fromUtf8(command.Help.c_str());
	if (!naming && !command.Args.empty())
		help = QString::fromUtf8(command.Args.c_str()) + (help.isEmpty() ? QString() : ": " + help);
	if (naming && candidates.size() > 1)
		help += QString("  [%1/%2 Shift+Tab]").arg(index + 1).arg((int)candidates.size());
	const int helpLeft = ghostEnd + s_HelpGap;
	if (help.isEmpty() || helpLeft >= contents.right())
		return;
	const QRect helpRect(helpLeft, contents.top(), contents.right() - helpLeft + 1, contents.height());
	painter.drawText(helpRect, Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, metrics.elidedText(help, Qt::ElideRight, helpRect.width()));
}

// *** the log ***

CCommandLog::CCommandLog(QWidget *parent)
    : QWidget(parent)
    , m_MaximumLines(5000)
    , m_ShowTime(false)
    , m_ShowSource(true)
    , m_LineWrap(true)
    , m_HangingIndent(true)
    , m_FixedFont(false)
    , m_RedrawPending(false)
    , m_FollowEnd(true)
    , m_TakePosted(false)
    , m_HistoryPos(-1)
{
	m_DisplayerOutput = new QTextEdit();
	m_DisplayerOutput->setObjectName("commandLogOutput");
	m_DisplayerOutput->setReadOnly(true);
	m_DisplayerOutput->setUndoRedoEnabled(false);
	m_DisplayerOutput->setFocusPolicy(Qt::NoFocus);
	m_DisplayerOutput->document()->setMaximumBlockCount(m_MaximumLines);
	m_DisplayerOutput->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(m_DisplayerOutput, &QWidget::customContextMenuRequested, this, &CCommandLog::showMenu);
	m_CommandInput = new CCommandLineEdit();
	m_CommandInput->setObjectName("commandLogInput");
	m_CommandInput->setPlaceholderText("command");
	m_CommandInput->installEventFilter(this);

	QVBoxLayout *layout = new QVBoxLayout();
	layout->addWidget(m_DisplayerOutput);
	layout->addWidget(m_CommandInput);
	setLayout(layout);

	connect(m_CommandInput, &QLineEdit::returnPressed, this, &CCommandLog::returnPressed);
	// the view keeps its end while it is there: new lines, a first show, a resize
	QScrollBar *bar = m_DisplayerOutput->verticalScrollBar();
	connect(bar, &QScrollBar::valueChanged, this, [this, bar](int value) { m_FollowEnd = value >= bar->maximum(); });
	connect(bar, &QScrollBar::rangeChanged, this, [this, bar](int, int maximum) {
		if (m_FollowEnd)
			bar->setValue(maximum);
	});
}

CCommandLog::~CCommandLog()
{

}

QString CCommandLog::levelName(CLog::TLogType type)
{
	if (type == CLog::LOG_NO)
		return QString();
	return QString::fromLatin1(IDisplayer::logTypeToString(type));
}

void CCommandLog::doDisplay(const CLog::TDisplayInfo& args, const char *message)
{
	SLine line;
	line.Type = args.LogType;
	if (args.LogType != CLog::LOG_NO)
		line.Time = QDateTime::fromMSecsSinceEpoch((qint64)args.Date * 1000).toString("HH:mm:ss");
	line.WithSource = QString::fromUtf8(NLMISC::CWindowDisplayer::stringifyMessage(args, message).c_str());
	line.Plain = QString::fromUtf8(message);
	const QString level = levelName(args.LogType);
	if (!level.isEmpty())
		line.Plain = level + " " + line.Plain;
	while (line.WithSource.endsWith('\n') || line.WithSource.endsWith('\r'))
		line.WithSource.chop(1);
	while (line.Plain.endsWith('\n') || line.Plain.endsWith('\r'))
		line.Plain.chop(1);
	if (QThread::currentThread() == thread())
	{
		// the lines of other threads that wait come first
		takePending();
		append(line);
		return;
	}
	// another thread: the widget takes every line that waits at its next event, in one edit
	QMutexLocker lock(&m_PendingMutex);
	m_Pending.push_back(line);
	if (m_TakePosted)
		return;
	m_TakePosted = true;
	QMetaObject::invokeMethod(this, [this]() { takePending(); }, Qt::QueuedConnection);
}

void CCommandLog::takePending()
{
	std::vector<SLine> lines;
	{
		QMutexLocker lock(&m_PendingMutex);
		lines.swap(m_Pending);
		m_TakePosted = false;
	}
	if (lines.empty())
		return;
	QTextCursor cursor(m_DisplayerOutput->document());
	cursor.beginEditBlock();
	for (size_t i = 0; i < lines.size(); ++i)
	{
		m_Lines.push_back(lines[i]);
		insertLine(cursor, lines[i]);
	}
	cursor.endEditBlock();
	while (m_MaximumLines > 0 && (int)m_Lines.size() > m_MaximumLines)
		m_Lines.pop_front();
}

void CCommandLog::append(const SLine &line)
{
	m_Lines.push_back(line);
	// the oldest go; the document drops its first block with them (its maximum block count)
	while (m_MaximumLines > 0 && (int)m_Lines.size() > m_MaximumLines)
		m_Lines.pop_front();
	// the view follows the new lines while it is at its end (m_FollowEnd)
	QTextCursor cursor(m_DisplayerOutput->document());
	insertLine(cursor, line);
}

void CCommandLog::insertLine(QTextCursor &cursor, const SLine &line)
{
	const QPalette palette = m_DisplayerOutput->palette();
	cursor.movePosition(QTextCursor::End);
	if (!m_DisplayerOutput->document()->isEmpty())
		cursor.insertBlock();
	// the rest of a wrapped line four characters in, so that the start of a line stays easy to find (servdash's console)
	QTextBlockFormat block;
	if (m_HangingIndent)
	{
		const qreal indent = QFontMetricsF(m_DisplayerOutput->font()).horizontalAdvance("    ");
		block.setLeftMargin(indent);
		block.setTextIndent(-indent);
	}
	cursor.setBlockFormat(block);
	if (m_ShowTime && !line.Time.isEmpty())
	{
		QTextCharFormat stamp;
		stamp.setForeground(logDimColor(palette));
		cursor.insertText("[" + line.Time + "] ", stamp);
	}
	QTextCharFormat format;
	format.setForeground(logTypeColor(line.Type, palette));
	cursor.insertText(m_ShowSource ? line.WithSource : line.Plain, format);
}

void CCommandLog::requestRedraw()
{
	if (isVisible())
		redraw();
	else
		m_RedrawPending = true; // when shown (showEvent)
}

void CCommandLog::redraw()
{
	m_RedrawPending = false;
	QScrollBar *bar = m_DisplayerOutput->verticalScrollBar();
	const bool follow = m_FollowEnd;
	const int at = bar->value();
	// one edit, no repaints in between: thousands of lines stay quick (as servdash's console rebuilds)
	m_DisplayerOutput->setUpdatesEnabled(false);
	m_DisplayerOutput->clear();
	m_DisplayerOutput->document()->setMaximumBlockCount(m_MaximumLines);
	QTextCursor cursor(m_DisplayerOutput->document());
	cursor.beginEditBlock();
	for (std::deque<SLine>::const_iterator it = m_Lines.begin(); it != m_Lines.end(); ++it)
		insertLine(cursor, *it);
	cursor.endEditBlock();
	m_DisplayerOutput->setUpdatesEnabled(true);
	m_FollowEnd = follow;
	bar->setValue(follow ? bar->maximum() : at);
}

void CCommandLog::clear()
{
	m_Lines.clear();
	m_DisplayerOutput->clear();
	m_DisplayerOutput->document()->setMaximumBlockCount(m_MaximumLines);
}

void CCommandLog::setMaximumLines(int lines)
{
	m_MaximumLines = lines < 0 ? 0 : lines;
	while (m_MaximumLines > 0 && (int)m_Lines.size() > m_MaximumLines)
		m_Lines.pop_front();
	m_DisplayerOutput->document()->setMaximumBlockCount(m_MaximumLines);
}

void CCommandLog::setShowTime(bool show)
{
	if (show == m_ShowTime)
		return;
	m_ShowTime = show;
	requestRedraw();
}

void CCommandLog::setShowSource(bool show)
{
	if (show == m_ShowSource)
		return;
	m_ShowSource = show;
	requestRedraw();
}

void CCommandLog::setLineWrap(bool wrap)
{
	m_LineWrap = wrap;
	m_DisplayerOutput->setLineWrapMode(wrap ? QTextEdit::WidgetWidth : QTextEdit::NoWrap);
}

void CCommandLog::setHangingIndent(bool hanging)
{
	if (hanging == m_HangingIndent)
		return;
	m_HangingIndent = hanging;
	requestRedraw();
}

void CCommandLog::setFixedFont(bool fixed)
{
	m_FixedFont = fixed;
	const QFont font = fixed ? evenFont(this->font()) : this->font();
	m_DisplayerOutput->setFont(font);
	m_CommandInput->setFont(font);
	// the hanging indent is four characters of the font
	requestRedraw();
}

void CCommandLog::showMenu(const QPoint &pos)
{
	// the text edit's own (Copy, Select All), Clear, and the switches of the view, as servdash's console has them
	QMenu *menu = m_DisplayerOutput->createStandardContextMenu(pos);
	menu->addSeparator();
	QAction *clearAction = menu->addAction("Clear");
	connect(clearAction, &QAction::triggered, this, &CCommandLog::clear);
	menu->addSeparator();
	QAction *wrap = menu->addAction("Wrap Lines");
	wrap->setCheckable(true);
	wrap->setChecked(m_LineWrap);
	connect(wrap, &QAction::toggled, this, [this](bool on) {
		setLineWrap(on);
		emit viewOptionsChanged();
	});
	QAction *times = menu->addAction("Show Times");
	times->setCheckable(true);
	times->setChecked(m_ShowTime);
	connect(times, &QAction::toggled, this, [this](bool on) {
		setShowTime(on);
		emit viewOptionsChanged();
	});
	QAction *source = menu->addAction("Show Where Each Line Was Logged");
	source->setCheckable(true);
	source->setChecked(m_ShowSource);
	connect(source, &QAction::toggled, this, [this](bool on) {
		setShowSource(on);
		emit viewOptionsChanged();
	});
	menu->exec(m_DisplayerOutput->viewport()->mapToGlobal(pos));
	delete menu;
}

void CCommandLog::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	// a theme change: the lines again in the colours of the new palette, after the event loop turn, as servdash's console
	// does (the palette reaches the widgets through events, and the colours are read from the text edit's); a console that
	// is not shown does it when it is
	if ((event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) && !m_RedrawPending)
	{
		m_RedrawPending = true;
		QTimer::singleShot(0, this, [this]() {
			if (m_RedrawPending && isVisible())
				redraw();
		});
	}
}

void CCommandLog::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	if (m_RedrawPending)
		redraw();
}

bool CCommandLog::eventFilter(QObject *watched, QEvent *event)
{
	// Up and Down go through the commands entered, as in servdash's console
	if (watched == m_CommandInput && event->type() == QEvent::KeyPress)
	{
		QKeyEvent *key = static_cast<QKeyEvent *>(event);
		if (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down)
		{
			if (m_History.isEmpty())
				return true;
			if (key->key() == Qt::Key_Up)
			{
				if (m_HistoryPos < 0)
				{
					m_Draft = m_CommandInput->text();
					m_HistoryPos = m_History.size() - 1;
				}
				else if (m_HistoryPos > 0)
				{
					--m_HistoryPos;
				}
				m_CommandInput->setText(m_History[m_HistoryPos]);
			}
			else if (m_HistoryPos >= 0)
			{
				if (m_HistoryPos + 1 < m_History.size())
				{
					++m_HistoryPos;
					m_CommandInput->setText(m_History[m_HistoryPos]);
				}
				else
				{
					m_HistoryPos = -1;
					m_CommandInput->setText(m_Draft);
				}
			}
			return true;
		}
	}
	return QWidget::eventFilter(watched, event);
}

void CCommandLog::returnPressed()
{
	QString text = m_CommandInput->text();
	m_HistoryPos = -1;
	m_Draft.clear();
	if (text.isEmpty())
		return;
	if (m_History.isEmpty() || m_History.last() != text)
	{
		m_History.append(text);
		if (m_History.size() > s_MaxHistory)
			m_History.removeFirst();
	}

	m_CommandInput->clear();
	emit execCommand(text);
	if (m_Func) m_Func(text.toUtf8().constData());
}

CCommandLogDisplayer::CCommandLogDisplayer(QWidget *parent) : CCommandLog(parent)
{
	connect(this, &CCommandLog::execCommand, this, &CCommandLogDisplayer::execCommandLog);
	// the logs exist once the debug system does, as for a line of a log macro
	createDebug();
	DebugLog->addDisplayer(this);
	InfoLog->addDisplayer(this);
	WarningLog->addDisplayer(this);
	AssertLog->addDisplayer(this);
	ErrorLog->addDisplayer(this);
	m_Log.addDisplayer(this);
}

CCommandLogDisplayer::~CCommandLogDisplayer()
{
	// each log lets go of the displayer under its own lock, which a line holds while it is displayed: none comes after
	DebugLog->removeDisplayer(this);
	InfoLog->removeDisplayer(this);
	WarningLog->removeDisplayer(this);
	AssertLog->removeDisplayer(this);
	ErrorLog->removeDisplayer(this);
	m_Log.removeDisplayer(this);
}

void CCommandLogDisplayer::doDisplay(const NLMISC::CLog::TDisplayInfo& args, const char *message)
{
	CCommandLog::doDisplay(args, message);
}

void CCommandLogDisplayer::execCommandLog(const QString &cmd)
{
	std::string str = cmd.toUtf8().constData();

	m_Log.displayRawNL("> %s", str.c_str());
	ICommand::execute(str, m_Log);
}

} /* namespace NLQT */

/* end of file */
