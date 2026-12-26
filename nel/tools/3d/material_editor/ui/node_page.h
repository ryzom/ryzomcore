/**
 * \file node_page.h
 * \brief The Node page of the right-hand panel: the NeL properties of the selected nodes of the scene.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#ifndef NL_MATERIAL_EDITOR_NODE_PAGE_H
#define NL_MATERIAL_EDITOR_NODE_PAGE_H

#include "ui/edit_interfaces.h"

#include <QHash>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <functional>
#include <vector>

class CInfoSplit;
class CNoteList;
class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

namespace NLMTLUI {
class CRolloutLayout;
class CRolloutStack;
class IRolloutStateStore;
}

/**
 * The NeL properties of the nodes selected in the scene (IEditorScene::selectedNodes), as rollouts named
 * after the pages of the node properties dialog of the reference exporter plugin, in its order, with its
 * group boxes and captions. Every control is made from the property table (NLSCENEPROPS: the type, the
 * range, the items, the caption, the rollout and the group of each row); the page adds the layout of the
 * rows that need one (the LOD list, the wind tree levels) and the rules of the dialog that grey a row.
 *
 * Only what applies is shown: a row when the export reads it on one of the selected nodes, a group and a
 * rollout when they have a row to show. The rollouts are built again when the kinds of the selected nodes
 * change. Values a node stores of rows the export does not read on it are counted in the last line of the
 * page, which lists them on request, each with Remove.
 *
 * Several nodes are edited at once: a control whose nodes hold different values shows the mixed state,
 * and an edit gives the value to every selected node the export reads the row on (one undo step). A value
 * that is not stored is the default the export uses, and its caption is in italics; Reset in the menu of a
 * caption gives the default back (offered where it changes something). Edits apply at once, and the row shows
 * what the nodes hold after each; a gesture (a spinner drag, a session of the Color Selector) is one undo step.
 */
class CNodePage : public QWidget
{
	Q_OBJECT

public:
	/// The open state of each rollout is kept in the store (not owned; may be null). scale: of the rollout
	/// layouts; 0 is 1.
	explicit CNodePage(NLMTLUI::IRolloutStateStore *store, QWidget *parent = nullptr, double scale = 0.0);
	~CNodePage() override;

	/// The scene whose selection the page shows; null shows none.
	void setScene(IEditorScene *scene);
	IEditorScene *scene() const { return m_Scene; }
	/// The nodes shown: the selection of the scene.
	const std::vector<quint32> &nodes() const { return m_Nodes; }

	/// The name of the node (one node), or how many are selected with the first names. For one node that takes a new name
	/// (IEditorScene::canRenameNode) it is a field: Enter renames the node (one undo step with the references by name that
	/// follow it), Esc gives the name back; a refusal is said in the status bar (hint) and at the field, which shows the name
	/// the node has. Read-only otherwise: with the reason as its tooltip for a node that takes no name, with the names of the
	/// nodes for several.
	QLineEdit *nameEdit() const { return m_Name; }
	/// Renames the node shown as the field does when its text is taken; false when it is not renamed: refused, with the
	/// reason said as the field says it, or not wanted after all. A rename that changes more for the export of this file than
	/// the name of the node (IEditorScene::checkRenameNode gives the consequences, and how many of them are general) is
	/// asked first (setRenameQuestion), and is made when the answer is yes. The general sentence, that another file may show
	/// the node as an XRef object, does not make the page ask by itself: it is in the tooltip of the field, and the last
	/// line of a question that is asked.
	bool requestRename(const QString &name);
	/// The question before a rename that has consequences: the name the node has, the new one, and the consequences, a
	/// sentence each, the general ones last; true renames. A message box with renameQuestionText by default; the tests
	/// answer.
	typedef std::function<bool(const QString &from, const QString &to, const QStringList &consequences)> TRenameQuestion;
	void setRenameQuestion(const TRenameQuestion &question) { m_RenameQuestion = question; }
	/// The question as the message box asks it.
	static QString renameQuestionText(const QString &from, const QString &to, const QStringList &consequences);
	/// The class of the node, or how many kinds the selected nodes are.
	QLabel *kindLabel() const { return m_Kind; }
	/// What the export makes of the node, in a few words (SSceneNode::ExportLabel): the tooltip has the whole of it, which a mark
	/// before the line tells, a warning's for a node that gives no shape or a particle system the view draws none of. It asks
	/// for no width: the panel is as wide whatever the node is.
	QLabel *exportLabel() const { return m_Export; }
	QLabel *exportMark() const { return m_ExportMark; }
	/// What there is to say of the nodes, in full, a line each: why the view draws nothing for one, the problems of the
	/// properties, why the nodes take no edit, what to know about nodes of this kind; empty when none. The page shows each in a
	/// few words (noteList).
	QString messageText() const { return m_MessageText; }
	/// The lines under the header.
	CNoteList *noteList() const { return m_NoteList; }
	/// The rollouts right under the name, and under them the section of what there is to say of the nodes: the notes, what the
	/// export makes of them, their class, and the stored properties without an effect. It is shown while a node is selected.
	CInfoSplit *infoSplit() const { return m_Split; }
	/// The most serious level of what is wrong with the nodes (information for nothing), for a mark on the tab of the page.
	TProblemLevel noticeLevel() const { return m_NoticeLevel; }
	QLabel *placeholder() const { return m_Placeholder; }
	NLMTLUI::CRolloutStack *rolloutStack() const { return m_Stack; }
	/// The titles of the rollouts shown, in order.
	QStringList rolloutTitles() const;
	/// The control of a row; null while the page does not show the row.
	QWidget *control(NLSCENEPROPS::TNodeProp prop) const;
	/// The rows the page shows, in the order of the rollouts.
	QVector<NLSCENEPROPS::TNodeProp> shownProps() const;

	/// A row as the page shows it.
	struct SRowState
	{
		bool Shown = false;
		/// The control takes edits; Reason says why not (the file, or a rule of the dialog).
		bool Enabled = false;
		QString Reason;
		/// The selected nodes the export reads the row on hold different values.
		bool Mixed = false;
		/// How many of those nodes there are, and how many store the row.
		int Nodes = 0;
		int Stored = 0;
		/// What the export of this file does not make of a change of the row (a glTF saved from a .max file holds
		/// outputs as they were written then; the export of another model reads few rows); empty when it follows
		/// the row as in a .max file. A row with a note has its caption in the color of a warning.
		QString Note;
		/// What the export makes of the value of the row, where it follows a change of it (the texture animation of a material
		/// that does not play while Export animated materials is off); empty when there is nothing to say. A row with such a
		/// note has its caption underlined. With several nodes, Note and Consequence are the text all of them have, else a line
		/// that says that it differs and names the nodes that have one.
		QString Consequence;
		QString ToolTip;
	};
	SRowState rowState(NLSCENEPROPS::TNodeProp prop) const;

	/// Takes a row out of the selected nodes the export reads it on that store it (the Reset of the menu of its caption).
	void requestReset(NLSCENEPROPS::TNodeProp prop);
	/// Takes the three levels of a wind tree value ( first: its level 0) out of the selected nodes that store them,
	/// as one undo step (the Reset of the menu of the name of the value). False when nothing changes: no node stores
	/// one of them, or the nodes take no edit.
	bool requestLevelsReset(NLSCENEPROPS::TNodeProp first);
	/// The name of a wind tree value above its three levels ( first: its level 0); null while the page does not
	/// show it.
	QWidget *levelsLabel(NLSCENEPROPS::TNodeProp first) const { return m_LevelLabels.value((int)first, nullptr); }
	/// Whether that Reset changes something, as its menu entry is offered: false with the reason (nothing is stored, the
	/// file cannot take the row out and it holds its default already, the file takes no edit). keepsStored: the row stays
	/// stored with its default (a file that keeps it in one entry with others).
	bool resetChanges(NLSCENEPROPS::TNodeProp prop, QString &reason, bool *keepsStored = nullptr) const;
	/// Gives a row a value on the selected nodes the export reads it on, as its control does.
	void requestValue(NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value);

	/// The last line of the page: how many values the nodes store of rows the export does not read on them; the
	/// button that lists them, and the list (a row per property, with Remove).
	QLabel *unreadLabel() const { return m_UnreadLabel; }
	QPushButton *unreadButton() const { return m_UnreadButton; }
	QWidget *unreadList() const { return m_UnreadList; }

	/// Takes the selection and every value from the scene again.
	void refresh();

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;
	/// Another theme: the header takes the colours of the new palette
	void changeEvent(QEvent *event) override;

signals:
	/// A passing message for the status bar (why an edit or a rename was refused).
	void hint(const QString &text);
	void noticeLevelChanged(TProblemLevel level);
	/// The user asked for a node by a name of the LOD list.
	void selectNodeRequested(quint32 node);

private:
	struct SRow;
	class CLodList;

	void buildRollouts(uint32 kinds);
	void addRow(NLMTLUI::CRolloutLayout *layout, NLSCENEPROPS::TNodeProp prop);
	void refreshHeader();
	void setNoticeLevel(TProblemLevel level);
	/// The name field taken (Enter, or the focus leaving it with a text typed)
	void commitName();
	void refreshRows();
	void refreshRow(SRow &row);
	void refreshUnread();
	/// The selected nodes the export reads a row on.
	std::vector<quint32> nodesOf(NLSCENEPROPS::TNodeProp prop) const;
	/// Of those, the nodes that store it.
	std::vector<quint32> storingNodes(NLSCENEPROPS::TNodeProp prop) const;
	/// The note of a row on those nodes (consequence: nodePropConsequence, else nodePropNote): the note every one of them has,
	/// else a line that says on which of them it differs, with their number and the first of their names.
	QString rowNote(NLSCENEPROPS::TNodeProp prop, bool consequence) const;
	/// The rule of the dialog that greys a row for the values of the selected nodes, in words; empty when none does.
	QString ruleReason(NLSCENEPROPS::TNodeProp prop) const;
	bool anyNode(NLSCENEPROPS::TNodeProp prop, const std::function<bool(const NLSCENEPROPS::CPropValue &)> &test) const;
	void send(NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value, const SInteraction &interaction);
	void refused(NLSCENEPROPS::TNodeProp prop, const QString &error);
	void showMenu(NLSCENEPROPS::TNodeProp prop, QWidget *widget, const QPoint &pos);
	/// The menu of the name of a wind tree value: Reset to Default for its three levels, as one step.
	void showLevelsMenu(NLSCENEPROPS::TNodeProp first, QWidget *widget, const QPoint &pos);
	void onNodePropsChanged(const QList<quint32> &nodes);
	SRow *rowOf(NLSCENEPROPS::TNodeProp prop);
	const SRow *rowOf(NLSCENEPROPS::TNodeProp prop) const;

	QPointer<IEditorScene> m_Scene;
	std::vector<quint32> m_Nodes;
	double m_Scale;
	/// The kinds of node the rollouts are built for (NLSCENEPROPS::TNodeKinds); ~0 before the first build
	uint32 m_BuiltKinds = 0xffffffffu;
	QLineEdit *m_Name;
	QLabel *m_Kind;
	QWidget *m_ExportRow;
	QLabel *m_ExportMark;
	QLabel *m_Export;
	CInfoSplit *m_Split;
	CNoteList *m_NoteList;
	TProblemLevel m_NoticeLevel = ProblemInformation;
	QString m_MessageText;
	QLabel *m_Placeholder;
	NLMTLUI::CRolloutStack *m_Stack;
	QVector<SRow> m_Rows;
	QHash<int, int> m_RowOf;
	/// The names of the wind tree values, by the row of their level 0
	QHash<int, QWidget *> m_LevelLabels;
	QWidget *m_UnreadRow;
	QLabel *m_UnreadLabel;
	QPushButton *m_UnreadButton;
	QWidget *m_UnreadList;
	QVBoxLayout *m_UnreadLayout;
	bool m_UnreadOpen = false;
	/// The controls are being given their values: what they signal is no edit
	bool m_Refreshing = false;
	/// A rename of the name field is being made: the header it refreshes keeps no text typed
	bool m_Renaming = false;
	TRenameQuestion m_RenameQuestion;
	/// The constructor made every widget of the page (a palette change before that has nothing to refresh)
	bool m_Built = false;
};

#endif // NL_MATERIAL_EDITOR_NODE_PAGE_H
