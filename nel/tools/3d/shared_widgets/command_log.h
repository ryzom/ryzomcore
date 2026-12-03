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

#ifndef NLQT_COMMAND_LOG_H
#define NLQT_COMMAND_LOG_H
#include <nel/misc/types_nl.h>

// STL includes
#include <deque>
#include <vector>

// Qt includes
#include <QColor>
#include <QMutex>
#include <QPalette>
#include <QStringList>
#include <QWidget>
#include <QTextEdit>
#include <QLineEdit>

// NeL includes
#include <nel/misc/log.h>
#include <nel/misc/displayer.h>
#include <nel/misc/callback.h>
#include <nel/misc/command.h>

// Project includes

class QTextCursor;

namespace NLQT {

typedef NLMISC::CCallback<void, const std::string &> TCommandExecute;

/// The colour of a line of a type of log on a palette, as servdash's console shows a service's log (tool/servdash_gui:
/// CConsoleWidget with Icons::logColor): NeL's console colours (CWindowDisplayer: errors and asserts red, warnings dark red,
/// debug grey, the other lines in the text colour), as they are on a light palette; on a dark one a colour that would sink
/// into the background is brightened to the lightness 160, keeping its hue. Servdash is no NeL program and does not use these
/// widgets: the two derivations are kept alike by hand, servdash's being the reference.
QColor logTypeColor(NLMISC::CLog::TLogType type, const QPalette &palette);
/// The colour of what a line says besides its message, its time, and of the completion of the command line: halfway between
/// the text and the background (servdash's Icons::dimColor).
QColor logDimColor(const QPalette &palette);

/**
 * The command line of the console. As servdash's (CCommandLineEdit, reimplemented here): while a command's name is typed,
 * the rest of the first name that fits and its arguments follow in the dim colour, with its help at the right; Tab completes
 * it, Shift+Tab goes to the next name that fits; once the name is typed, its arguments and help stay at the right. The names
 * are those of NeL's command registry of the process.
 */
class CCommandLineEdit : public QLineEdit
{
public:
	CCommandLineEdit(QWidget *parent = nullptr);

	/// The completion shown and Tab taking it (on by default).
	void setCompletion(bool completion);
	bool completion() const { return m_Completion; }

	struct SCommand
	{
		std::string Name;
		NLMISC::TCommandEntryKind Kind;
		std::string Args;
		std::string Help;
	};
	/// The commands that fit the text typed, the current one at index; false when none does. naming: the name is being typed.
	bool suggestion(std::vector<SCommand> &candidates, int &index, bool &naming) const;

protected:
	void paintEvent(QPaintEvent *event) NL_OVERRIDE;
	bool focusNextPrevChild(bool next) NL_OVERRIDE;

private:
	bool m_Completion;
	int m_CompletionIndex;
};

/**
 * A log view with a line where commands are typed. Each line keeps the type of its log, so its colour follows the palette
 * (logTypeColor) and comes again when the palette changes, a light or a dark theme. Lines logged in another thread wait in a
 * queue the widget takes at once, in one edit, at its next event: a burst of lines leaves the window responsive. The menu of
 * the log has the text edit's (Copy, Select All), Clear, and the switches of wrapping, times and where each line was logged.
 * Each property has a default that keeps what the widget did before it had the property, but the colours.
 */
class CCommandLog : public QWidget
{
	Q_OBJECT

public:
	CCommandLog(QWidget *parent);
	virtual ~CCommandLog();

	void setExecCommand(const TCommandExecute &func) { m_Func = func; }
	/// From any thread.
	void doDisplay(const NLMISC::CLog::TDisplayInfo& args, const char *message);

	void clear();

	/// A line kept: the type of the log it came from (NLMISC::CLog::LOG_NO for a raw line, such as a command typed and its
	/// output), its time (empty for a raw line), the line as CWindowDisplayer says it (its level, where it was logged, its
	/// message) and the line without where it was logged (its level and its message).
	struct SLine
	{
		NLMISC::CLog::TLogType Type;
		QString Time;
		QString WithSource;
		QString Plain;
	};
	/// The lines kept, the oldest first (those logged in another thread once taken: takePending).
	const std::deque<SLine> &lines() const { return m_Lines; }
	/// Takes the lines logged in another thread that wait (the widget does at its next event).
	void takePending();

	/// The most lines kept: the oldest go past it, from the view as from the list. 5000 by default, as servdash's console; 0
	/// keeps every line.
	void setMaximumLines(int lines);
	int maximumLines() const { return m_MaximumLines; }

	/// What every line kept says before its message, its level always: its time ("[12:34:56] ", in the dim colour) when
	/// showTime is on (off by default); where it was logged (the thread, file, line and function, as CWindowDisplayer says
	/// them) when showSource is on (on by default). The menu of the log switches them too (viewOptionsChanged).
	void setShowTime(bool show);
	bool showTime() const { return m_ShowTime; }
	void setShowSource(bool show);
	bool showSource() const { return m_ShowSource; }
	/// The lines wrapped at the width of the view (on by default), the rest of a wrapped line four characters in, as
	/// servdash's console hangs them (hangingIndent, on by default).
	void setLineWrap(bool wrap);
	bool lineWrap() const { return m_LineWrap; }
	void setHangingIndent(bool hanging);
	bool hangingIndent() const { return m_HangingIndent; }

	/// The text of the log and the command line in a font of even widths (off by default: the font of the widget).
	void setFixedFont(bool fixed);
	bool fixedFont() const { return m_FixedFont; }

	/// The commands entered, the oldest first: Up and Down in the command line go through them, the line being typed coming
	/// back after the last (the last 200, a command entered twice in a row kept once).
	const QStringList &history() const { return m_History; }

	/// The line where commands are typed (its placeholder "command", its completion on) and the text of the log: a
	/// read-only text edit that never takes the focus, its text selected with the mouse and copied from its menu.
	CCommandLineEdit *commandInput() const { return m_CommandInput; }
	QTextEdit *output() const { return m_DisplayerOutput; }

	/// A type of log as its line says it ("WRN"); empty for a raw line.
	static QString levelName(NLMISC::CLog::TLogType type);

signals:
	void execCommand(const QString &cmd);
	/// A switch of the menu of the log changed showTime, showSource or lineWrap (a tool may keep them).
	void viewOptionsChanged();

protected:
	void changeEvent(QEvent *event) NL_OVERRIDE;
	void showEvent(QShowEvent *event) NL_OVERRIDE;
	bool eventFilter(QObject *watched, QEvent *event) NL_OVERRIDE;

private slots:
	void returnPressed();

private:
	void append(const SLine &line);
	void insertLine(QTextCursor &cursor, const SLine &line);
	/// Every line kept again, in the colours of the palette of now: at once while shown, else when shown.
	void requestRedraw();
	void redraw();
	void showMenu(const QPoint &pos);

	QTextEdit *m_DisplayerOutput;
	CCommandLineEdit *m_CommandInput;
	TCommandExecute m_Func;
	std::deque<SLine> m_Lines;
	int m_MaximumLines;
	bool m_ShowTime;
	bool m_ShowSource;
	bool m_LineWrap;
	bool m_HangingIndent;
	bool m_FixedFont;
	bool m_RedrawPending;
	/// The view is at its end and stays there as lines come and as it is shown or resized; scrolled up, it stays where it is.
	bool m_FollowEnd;
	/// The lines of other threads, until the widget takes them.
	QMutex m_PendingMutex;
	std::vector<SLine> m_Pending;
	bool m_TakePosted;
	QStringList m_History;
	/// Where Up and Down are in the history (-1: at the line being typed), and that line.
	int m_HistoryPos;
	QString m_Draft;

private:
	CCommandLog(const CCommandLog &);
	CCommandLog &operator=(const CCommandLog &);

}; /* class CCommandLog */

/**
 * The log view on the debug, info, warning, assert and error logs of NeL for as long as it lives. A line entered in its
 * command line runs as a command of the process, as the command line of a NeL service window runs it
 * (NLMISC::ICommand::execute): the line, after "> ", and what the command says come in the view.
 */
class CCommandLogDisplayer : public CCommandLog, public NLMISC::IDisplayer
{
	Q_OBJECT

public:
	CCommandLogDisplayer(QWidget *parent);
	virtual ~CCommandLogDisplayer();

protected:
	virtual void doDisplay(const NLMISC::CLog::TDisplayInfo& args, const char *message);

private slots:
	void execCommandLog(const QString &cmd);

private:
	NLMISC::CLog m_Log;

private:
	CCommandLogDisplayer(const CCommandLogDisplayer &);
	CCommandLogDisplayer &operator=(const CCommandLogDisplayer &);

}; /* class CCommandLogDisplayer */

} /* namespace NLQT */

#endif /* #ifndef NLQT_COMMAND_LOG_H */

/* end of file */
