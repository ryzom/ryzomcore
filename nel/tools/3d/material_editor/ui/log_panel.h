/**
 * \file log_panel.h
 * \brief The Log tab under the view: the NeL log of the editor from the window's start, each line in the colour of its
 * level, as the panoply preview's console shows it, without a command line.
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

#ifndef NL_MATERIAL_EDITOR_LOG_PANEL_H
#define NL_MATERIAL_EDITOR_LOG_PANEL_H

#include "theme.h"

#include <QMutex>
#include <QString>
#include <QWidget>

#include <deque>
#include <memory>
#include <vector>

class QPlainTextEdit;

/**
 * A displayer on the debug, info, warning, assert and error logs of NeL for as long as the panel lives. A line can come from
 * any thread (the loads and the calculations log from theirs): it waits in a queue the panel takes in the window's thread.
 * The panel keeps the last MaxLines lines, and colours them again when the theme changes. It has no command line: the
 * commands of the editor are the control endpoint's, under its rules (ctrl.run_command), and a field here would be a way
 * around them.
 */
class CLogPanel : public QWidget
{
	Q_OBJECT

public:
	explicit CLogPanel(QWidget *parent = nullptr);
	/// Leaves the logs first: no line comes after.
	~CLogPanel() override;

	struct SLine
	{
		TMessageTone Tone = ToneInformation;
		QString Text;
	};
	static const int MaxLines = 5000;

	/// The lines shown, the oldest first.
	const std::deque<SLine> &lines() const { return m_Lines; }
	QPlainTextEdit *view() const { return m_View; }
	/// Takes the lines that wait now (the tests; the window takes them at its next event).
	void flush();

protected:
	void changeEvent(QEvent *event) override;

private:
	class CDisplayer;
	friend class CDisplayer;

	/// From any thread: a line for the next flush.
	void post(TMessageTone tone, const QString &text);
	void append(const SLine &line);
	/// Every line again, in the colours of the palette.
	void redraw();

	QPlainTextEdit *m_View;
	std::unique_ptr<CDisplayer> m_Displayer;
	QMutex m_Mutex;
	std::vector<SLine> m_Pending;
	bool m_FlushPosted = false;
	std::deque<SLine> m_Lines;
};

#endif // NL_MATERIAL_EDITOR_LOG_PANEL_H
