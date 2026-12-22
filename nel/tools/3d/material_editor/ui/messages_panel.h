/**
 * \file messages_panel.h
 * \brief The Messages tab under the view: what the last load of the open scene said, its errors, warnings and notes in
 * groups with their counts, each line with what it is about; a line about a node or a material selects it.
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

#ifndef NL_MATERIAL_EDITOR_MESSAGES_PANEL_H
#define NL_MATERIAL_EDITOR_MESSAGES_PANEL_H

#include "ui/edit_interfaces.h"

#include <QIcon>
#include <QString>
#include <QVector>
#include <QWidget>

class QLabel;
class QTreeWidget;

class CMessagesPanel : public QWidget
{
	Q_OBJECT

public:
	explicit CMessagesPanel(QWidget *parent = nullptr);

	/// The messages of a load of the scene (its file name), in place of those of the load before.
	void setMessages(const QString &scene, const QVector<SLoadMessage> &messages);
	/// No scene is open: no message.
	void clearMessages();
	/// The file name of the scene the messages are of; empty when no scene is open.
	const QString &scene() const { return m_Scene; }
	const QVector<SLoadMessage> &messages() const { return m_Messages; }
	int count(TProblemLevel level) const;
	/// The counts in words ("1 error, 3 warnings, 2 notes"); empty for none.
	QString countText(bool notes = true) const;
	/// The most serious level of the messages; ProblemInformation also when there is none.
	TProblemLevel worstLevel() const;
	/// The mark of a level on a palette, the same wherever the window shows a level: a light in the colour of the editor's severity
	/// (NLMTLUI::severityColour), red or amber, and the blue "i" for a note.
	static QIcon levelIcon(TProblemLevel level, const QPalette &palette);

	/// The file and the counts, and the mark beside them whose tooltip says what the lines stand for (without a scene: none).
	QLabel *header() const { return m_Header; }
	QLabel *headerInfo() const { return m_HeaderInfo; }
	QTreeWidget *tree() const { return m_Tree; }

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;
	/// A theme change: the marks in the colours of the new palette.
	void changeEvent(QEvent *event) override;

signals:
	/// The list changed: a load, a close.
	void messagesChanged();
	/// A line about a node or a material was selected (the window selects them).
	void messageChosen(const SLoadMessage &message);

private:
	void rebuild();
	void onSelection();
	/// Each line as tall as its text wrapped at the width of its columns: nothing of a message is cut.
	void fitRows();

	QLabel *m_Header;
	QLabel *m_HeaderInfo;
	QTreeWidget *m_Tree;
	QString m_Scene;
	QVector<SLoadMessage> m_Messages;
	/// Making the tree selects nothing for the window.
	bool m_Building = false;
	bool m_Fitting = false;
};

#endif // NL_MATERIAL_EDITOR_MESSAGES_PANEL_H
