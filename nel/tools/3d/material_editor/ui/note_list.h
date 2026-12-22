/**
 * \file note_list.h
 * \brief What a panel has to say about what it shows, a short line each with the mark of its
 * severity: the whole text of a line is its tooltip, and all of them are behind Details.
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

#ifndef NL_MATERIAL_EDITOR_NOTE_LIST_H
#define NL_MATERIAL_EDITOR_NOTE_LIST_H

#include "ui/edit_interfaces.h"

#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QGridLayout;
class QLabel;
class QPlainTextEdit;
class QToolButton;

namespace NLMTLUI {
class CElidedLabel;
}

/// The note of what cannot be edited: "Read-only: " and what the reason says first, its paths by the names of their files; the
/// reason in full behind it.
SNote readOnlyNote(const QString &reason);
/// What a reason says first, up to the why and the remedy, its paths by the names of their files.
QString shortReason(const QString &reason);

/**
 * The notes of a panel above its controls: the errors, then the warnings, then the information, a line each, never wrapped,
 * so that the controls keep their place whatever there is to say. A line has the mark of its level (the lights of the Messages
 * tab for errors and warnings, an "i" for information), its text cut at the width of the panel, and the whole of it as its
 * tooltip, which a click on the line shows at once. Past MaxLines errors, or warnings, the last line counts the others; more than
 * MaxInformation notes of information are one line that counts them. Details, offered where a line stands for more than it
 * says and that is an error, a warning or a count, opens a box under the lines with every text in full, to read and to copy.
 * Without a note the list is hidden.
 */
class CNoteList : public QWidget
{
	Q_OBJECT

public:
	static const int MaxLines = 4;
	static const int MaxInformation = 2;
	/// The characters of a line a panel may cut: the details have such an error or warning too.
	static const int LongLine = 45;

	/// The lines, the marks, Details and its box are named after the list: "<name>Line0", "<name>Mark0", "<name>Details",
	/// "<name>Texts".
	explicit CNoteList(const QString &name, QWidget *parent = nullptr);

	void setNotes(const QVector<SNote> &notes);
	const QVector<SNote> &notes() const { return m_Notes; }

	/// Every note in full, in the order they were given.
	QString fullText() const;
	/// The lines shown, whole (a label cuts what its width does not hold), and the tooltip and the level of one.
	QStringList lines() const;
	QString lineToolTip(int line) const;
	TProblemLevel lineLevel(int line) const { return m_Lines[line].Level; }
	NLMTLUI::CElidedLabel *lineLabel(int line) const { return m_Lines[line].Text; }
	QLabel *lineMark(int line) const { return m_Lines[line].Mark; }

	/// Whether Details is offered, whether its box is open, and the box.
	bool hasDetails() const { return m_HasDetails; }
	bool areDetailsShown() const { return m_DetailsShown; }
	void setDetailsShown(bool shown);
	QToolButton *detailsButton() const { return m_DetailsButton; }
	QPlainTextEdit *detailsBox() const { return m_DetailsBox; }

	/// The mark of a level: the light of an error or a warning (CMessagesPanel::levelIcon), the "i" of information.
	static QPixmap mark(TProblemLevel level, const QPalette &palette);

protected:
	/// A theme change: the marks in the colours of the new palette.
	void changeEvent(QEvent *event) override;
	/// A click on a line: its tooltip at once.
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	struct SLine
	{
		TProblemLevel Level = ProblemInformation;
		QLabel *Mark = nullptr;
		NLMTLUI::CElidedLabel *Text = nullptr;
	};

	void rebuild();
	void addLine(TProblemLevel level);
	void updateDetails();

	QString m_Name;
	QVector<SNote> m_Notes;
	QVector<SLine> m_Lines;
	QGridLayout *m_Grid;
	QToolButton *m_DetailsButton;
	QPlainTextEdit *m_DetailsBox;
	bool m_HasDetails = false;
	bool m_DetailsShown = false;
};

#endif // NL_MATERIAL_EDITOR_NOTE_LIST_H
