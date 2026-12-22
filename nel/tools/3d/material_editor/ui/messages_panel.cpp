/**
 * \file messages_panel.cpp
 * \brief The Messages tab under the view.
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

#include "ui/messages_panel.h"
#include "icons.h"
#include "widgets/severity_colours.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QStyle>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

/// The index of its message on a line of a message (the groups have none)
const int MessageRole = Qt::UserRole + 1;
/// The level of a group
const int LevelRole = Qt::UserRole + 2;

/// The widest the About column starts at: a long material name wraps there
const int MaxSubjectWidth = 260;

} // namespace

CMessagesPanel::CMessagesPanel(QWidget *parent)
    : QWidget(parent)
{
	// what was opened and how much it said; what the lines stand for is behind the mark beside it
	QWidget *head = new QWidget();
	QHBoxLayout *headRow = new QHBoxLayout(head);
	headRow->setContentsMargins(6, 4, 6, 2);
	headRow->setSpacing(6);
	m_Header = new QLabel();
	m_Header->setObjectName("messagesHeader");
	m_Header->setMinimumWidth(40);
	m_Header->setTextInteractionFlags(Qt::TextSelectableByMouse);
	headRow->addWidget(m_Header);
	m_HeaderInfo = new QLabel();
	m_HeaderInfo->setObjectName("messagesInfo");
	m_HeaderInfo->setPixmap(Icons::information().pixmap(14, 14));
	m_HeaderInfo->setToolTip("The messages of opening the file, as they were then. Only those about the skeleton follow a rename of the node Bip01, and "
	                         "those about textures and particle systems follow a change of their files on disk.\n\nThe Material panel shows the messages "
	                         "of a material as they are now, the Node page the problems of the NeL properties of the selected nodes.");
	headRow->addWidget(m_HeaderInfo);
	headRow->addStretch(1);

	m_Tree = new QTreeWidget();
	m_Tree->setObjectName("messagesTree");
	m_Tree->setColumnCount(2);
	m_Tree->setHeaderLabels(QStringList() << "About"
	                                      << "Message");
	m_Tree->setRootIsDecorated(true);
	m_Tree->setUniformRowHeights(false);
	// the whole message, wrapped in its column: nothing of it is cut
	m_Tree->setWordWrap(true);
	m_Tree->setTextElideMode(Qt::ElideNone);
	m_Tree->setSelectionMode(QAbstractItemView::SingleSelection);
	m_Tree->header()->setStretchLastSection(true);
	m_Tree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
	// a wrapped line takes the height of its text at the width of its column, as the view and the columns change width
	connect(m_Tree->header(), &QHeaderView::sectionResized, this, [this]() { fitRows(); });
	m_Tree->viewport()->installEventFilter(this);
	connect(m_Tree, &QTreeWidget::itemSelectionChanged, this, &CMessagesPanel::onSelection);

	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	// (at the top, also while there is no list under it)
	layout->addWidget(head, 0, Qt::AlignTop);
	layout->addWidget(m_Tree, 1);
	rebuild();
}

void CMessagesPanel::setMessages(const QString &scene, const QVector<SLoadMessage> &messages)
{
	m_Scene = scene;
	m_Messages = messages;
	rebuild();
	emit messagesChanged();
}

void CMessagesPanel::clearMessages()
{
	if (m_Scene.isEmpty() && m_Messages.isEmpty())
		return;
	m_Scene.clear();
	m_Messages.clear();
	rebuild();
	emit messagesChanged();
}

int CMessagesPanel::count(TProblemLevel level) const
{
	int n = 0;
	for (const SLoadMessage &message : m_Messages)
		n += message.Level == level ? 1 : 0;
	return n;
}

QString CMessagesPanel::countText(bool withNotes) const
{
	QStringList parts;
	const int errors = count(ProblemError);
	const int warnings = count(ProblemWarning);
	const int notes = count(ProblemInformation);
	if (errors)
		parts << QString("%1 %2").arg(errors).arg(errors == 1 ? "error" : "errors");
	if (warnings)
		parts << QString("%1 %2").arg(warnings).arg(warnings == 1 ? "warning" : "warnings");
	if (notes && withNotes)
		parts << QString("%1 %2").arg(notes).arg(notes == 1 ? "note" : "notes");
	return parts.join(", ");
}

TProblemLevel CMessagesPanel::worstLevel() const
{
	TProblemLevel worst = ProblemInformation;
	for (const SLoadMessage &message : m_Messages)
		worst = message.Level > worst ? message.Level : worst;
	return worst;
}

QIcon CMessagesPanel::levelIcon(TProblemLevel level, const QPalette &palette)
{
	// the editor's severities, apart from the colours of NeL's log levels; a note has the "i" of information
	if (level == ProblemInformation)
		return Icons::information();
	return QIcon(Icons::light(NLMTLUI::severityColour(palette, level == ProblemError ? NLMTLUI::TSeverity::Error : NLMTLUI::TSeverity::Warning), 12));
}

void CMessagesPanel::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	if (event->type() != QEvent::PaletteChange)
		return;
	for (int t = 0; t < m_Tree->topLevelItemCount(); ++t)
	{
		QTreeWidgetItem *top = m_Tree->topLevelItem(t);
		top->setIcon(0, levelIcon((TProblemLevel)top->data(0, LevelRole).toInt(), palette()));
	}
}

void CMessagesPanel::rebuild()
{
	m_Building = true;
	m_Tree->clear();
	// what the opening said, which edits since do not change but for what it said of the skeleton (a rename of Bip01) and of the files
	// the view reads from disk (a change of them): the panels at the right show what is wrong now
	if (m_Scene.isEmpty())
		m_Header->setText("No scene is open.");
	else
		m_Header->setText(QString("%1: %2").arg(m_Scene, m_Messages.isEmpty() ? QString("no errors, warnings or notes") : countText()));
	m_HeaderInfo->setVisible(!m_Scene.isEmpty());
	m_Tree->setVisible(!m_Messages.isEmpty());
	struct SGroup
	{
		TProblemLevel Level;
		const char *One;
		const char *Many;
	};
	const SGroup groups[] = { { ProblemError, "Error", "Errors" }, { ProblemWarning, "Warning", "Warnings" }, { ProblemInformation, "Note", "Notes" } };
	int widest = 0;
	for (const SGroup &group : groups)
	{
		const int n = count(group.Level);
		if (n == 0)
			continue;
		QTreeWidgetItem *top = new QTreeWidgetItem(m_Tree);
		top->setText(0, QString("%1 (%2)").arg(n == 1 ? group.One : group.Many).arg(n));
		top->setIcon(0, levelIcon(group.Level, palette()));
		top->setData(0, LevelRole, (int)group.Level);
		QFont bold = top->font(0);
		bold.setBold(true);
		top->setFont(0, bold);
		top->setFlags(Qt::ItemIsEnabled);
		top->setFirstColumnSpanned(true);
		for (int i = 0; i < m_Messages.size(); ++i)
		{
			const SLoadMessage &message = m_Messages[i];
			if (message.Level != group.Level)
				continue;
			QTreeWidgetItem *line = new QTreeWidgetItem(top);
			const QString subject = message.subject();
			line->setText(0, subject);
			line->setText(1, message.Text);
			// a wrapped message and what it is about start on the same line
			line->setTextAlignment(0, Qt::AlignLeft | Qt::AlignTop);
			line->setTextAlignment(1, Qt::AlignLeft | Qt::AlignTop);
			line->setData(0, MessageRole, i);
			// what the path rules said in full, and how a click on it selects what it is about
			QString tip = message.Text;
			if (!message.Detail.isEmpty())
				tip += "\n\n" + message.Detail;
			if (message.Material != 0)
				tip += QString("\n\nA click selects the material '%1'.").arg(message.MaterialName);
			else if (!message.Node.isEmpty())
				tip += QString("\n\nA click selects the node '%1' in the scene.").arg(message.Node);
			line->setToolTip(0, tip);
			line->setToolTip(1, tip);
			widest = qMax(widest, m_Tree->fontMetrics().horizontalAdvance(subject));
		}
		top->setExpanded(true);
	}
	// the About column fits its subjects, up to a width that leaves the messages their room
	if (!m_Messages.isEmpty())
		m_Tree->header()->resizeSection(0, qMin(MaxSubjectWidth, widest + m_Tree->indentation() + 32));
	m_Building = false;
	fitRows();
}

void CMessagesPanel::fitRows()
{
	if (m_Fitting)
		return;
	m_Fitting = true;
	// the margins the style leaves on each side of an item's text, and a little more: a line breaks a word early rather than late
	const int margin = 2 * (m_Tree->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, m_Tree) + 1) + 4;
	const int messageWidth = qMax(40, m_Tree->header()->sectionSize(1) - margin);
	const int subjectWidth = qMax(40, m_Tree->header()->sectionSize(0) - 2 * m_Tree->indentation() - margin);
	const QFontMetrics metrics(m_Tree->font());
	for (int t = 0; t < m_Tree->topLevelItemCount(); ++t)
	{
		QTreeWidgetItem *top = m_Tree->topLevelItem(t);
		for (int c = 0; c < top->childCount(); ++c)
		{
			QTreeWidgetItem *line = top->child(c);
			const int text = metrics.boundingRect(QRect(0, 0, messageWidth, 1 << 20), Qt::TextWordWrap, line->text(1)).height();
			const int subject = metrics.boundingRect(QRect(0, 0, subjectWidth, 1 << 20), Qt::TextWordWrap, line->text(0)).height();
			const QSize hint(m_Tree->header()->sectionSize(1), qMax(text, subject) + 6);
			if (line->sizeHint(1) != hint)
			{
				line->setSizeHint(0, QSize(m_Tree->header()->sectionSize(0), hint.height()));
				line->setSizeHint(1, hint);
			}
		}
	}
	m_Fitting = false;
}

bool CMessagesPanel::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == m_Tree->viewport() && event->type() == QEvent::Resize)
		fitRows();
	return QWidget::eventFilter(watched, event);
}

void CMessagesPanel::onSelection()
{
	if (m_Building)
		return;
	const QList<QTreeWidgetItem *> selected = m_Tree->selectedItems();
	if (selected.isEmpty())
		return;
	const QVariant index = selected.first()->data(0, MessageRole);
	if (!index.isValid() || index.toInt() < 0 || index.toInt() >= m_Messages.size())
		return;
	const SLoadMessage &message = m_Messages[index.toInt()];
	if (message.Material != 0 || !message.Node.isEmpty())
		emit messageChosen(message);
}
