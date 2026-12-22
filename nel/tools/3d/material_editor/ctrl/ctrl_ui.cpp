/**
 * \file ctrl_ui.cpp
 * \brief The ui methods of the control endpoint: the widgets of the window as a tree with ids, the
 * controls of the Material panel, pictures of the window, of a panel and of a sample, the dialogs,
 * and input at the level of the widgets: clicks, typing, spinner drags, drop-down items, keys, menu
 * actions, rollouts, the Select Texture dialog and the Colour Selector.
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

// before the NeL headers, which bring the X11 ones on Linux
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QKeySequence>
#include <QLabel>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QTabBar>
#include <QTextBlock>
#include <QTextDocument>
#include <QLineEdit>
#include <QListWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QTreeView>
#include <QUndoStack>

#include "ctrl/ctrl_input.h"
#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "ui/lighting_panel.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/material_rollouts.h"
#include "ui/node_page.h"
#include "ui/scene_panel.h"
#include "ui/scene_tree_model.h"
#include "ui/session_controller.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_field.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/elided_label.h"
#include "widgets/group_box.h"
#include "widgets/map_button.h"
#include "widgets/rollout.h"
#include "widgets/rollout_layout.h"
#include "widgets/spinner.h"
#include "widgets/texture_browser.h"
#include "widgets/texture_select_dialog.h"

#include <nel/3d/material.h>

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

namespace {

// ---------------------------------------------------------------------------------------------
// Ids: the path of a widget from its window, a segment a level: its object name when no sibling
// has the same, else its class and its index among the siblings of that class ("QLabel#2")

QList<QWidget *> visibleTopLevels()
{
	QList<QWidget *> list;
	for (QWidget *widget : QApplication::topLevelWidgets())
	{
		if (widget->isVisible())
			list.append(widget);
	}
	return list;
}

QList<QWidget *> siblingsOf(QWidget *widget)
{
	return widget->parentWidget() ? widget->parentWidget()->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly) : visibleTopLevels();
}

QString segmentOf(QWidget *widget)
{
	const QList<QWidget *> siblings = siblingsOf(widget);
	const QString name = widget->objectName();
	if (!name.isEmpty())
	{
		int same = 0;
		for (QWidget *sibling : siblings)
			same += sibling->objectName() == name ? 1 : 0;
		if (same == 1)
			return name;
	}
	const QString className = QString::fromLatin1(widget->metaObject()->className());
	int index = 0;
	for (QWidget *sibling : siblings)
	{
		if (sibling == widget)
			break;
		if (QString::fromLatin1(sibling->metaObject()->className()) == className && (name.isEmpty() || sibling->objectName() == name))
			++index;
	}
	return QString("%1#%2").arg(name.isEmpty() ? className : name).arg(index);
}

QString widgetId(QWidget *widget)
{
	QStringList segments;
	for (QWidget *w = widget; w; w = w->isWindow() ? nullptr : w->parentWidget())
		segments.prepend(segmentOf(w));
	return segments.join('/');
}

QWidget *widgetById(const QString &id, QString &error)
{
	const QStringList segments = id.split('/', Qt::SkipEmptyParts);
	QList<QWidget *> candidates = visibleTopLevels();
	QWidget *found = nullptr;
	for (const QString &segment : segments)
	{
		found = nullptr;
		for (QWidget *candidate : candidates)
		{
			if (segmentOf(candidate) == segment)
			{
				found = candidate;
				break;
			}
		}
		if (!found)
		{
			error = QString("no widget '%1' (at '%2'): ui.tree gives the ids of the widgets shown now").arg(id, segment);
			return nullptr;
		}
		candidates = found->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
	}
	if (!found)
		error = "the id is empty";
	return found;
}

QString plainText(QString text)
{
	// the mnemonic of a caption, and the shortcut after a tab in a menu entry
	const int tab = text.indexOf('\t');
	if (tab >= 0)
		text = text.left(tab);
	text.replace("&&", "\x01");
	text.remove('&');
	text.replace('\x01', '&');
	return text;
}

// ---------------------------------------------------------------------------------------------
// The controls of the Material panel: their parameter, their control id in the script, their caption

struct SPanelControl
{
	QString Param;
	QString Control;
	QString Caption;
	QString Rollout;
};

/// The rollouts of the Material panel with their layouts: those of the script, and the Maps of the page of a
/// Standard material
std::vector<std::pair<NLMTLUI::CRollout *, NLMTLUI::CRolloutLayout *>> panelRollouts(CMaterialRollouts *rollouts)
{
	std::vector<std::pair<NLMTLUI::CRollout *, NLMTLUI::CRolloutLayout *>> list;
	for (int id = 0; id < CMaterialRollouts::RolloutCount; ++id)
		list.push_back(std::make_pair(rollouts->rollout((CMaterialRollouts::TRolloutId)id), rollouts->layout((CMaterialRollouts::TRolloutId)id)));
	list.push_back(std::make_pair(rollouts->standardMapsRollout(), rollouts->standardMapsLayout()));
	return list;
}

QHash<QWidget *, SPanelControl> panelControls(CEditorCtrl &ctrl)
{
	QHash<QWidget *, SPanelControl> map;
	CMaterialRollouts *rollouts = ctrl.window()->materialPanel()->rollouts();
	for (const std::pair<NLMTLUI::CRollout *, NLMTLUI::CRolloutLayout *> &entry : panelRollouts(rollouts))
	{
		NLMTLUI::CRolloutLayout *layout = entry.second;
		NLMTLUI::CRollout *rollout = entry.first;
		if (!layout)
			continue;
		for (const QString &controlId : layout->ids())
		{
			QWidget *widget = layout->widget(controlId);
			if (!widget)
				continue;
			SPanelControl &control = map[widget];
			control.Control = controlId;
			if (NLMTLUI::CElidedLabel *caption = layout->caption(controlId))
				control.Caption = caption->text();
			if (rollout)
				control.Rollout = rollout->title();
		}
	}
	for (const NLMTL::CParamKey &key : rollouts->boundKeys())
	{
		if (QWidget *widget = rollouts->control(key))
			map[widget].Param = fromUtf8(keyName(key));
	}
	return map;
}

CJsonValue colourJson(const QColor &colour)
{
	CJsonValue rgb = CJsonValue::array();
	rgb.push(CJsonValue((sint32)colour.red()));
	rgb.push(CJsonValue((sint32)colour.green()));
	rgb.push(CJsonValue((sint32)colour.blue()));
	return rgb;
}

/// The rows an item view shows, in the order shown (a tree as it is unfolded), at most max: the text of each
/// column, the row's depth, whether it is selected; for the Scene tree its node, kind, whether the view shows
/// it and whether it uses the material marked
CJsonValue itemRowsJson(CEditorCtrl &ctrl, QAbstractItemView *view, int max)
{
	CJsonValue rows = CJsonValue::array();
	QAbstractItemModel *model = view->model();
	QTreeView *tree = qobject_cast<QTreeView *>(view);
	QItemSelectionModel *selection = view->selectionModel();
	std::vector<std::pair<QModelIndex, int>> stack;
	for (int row = model->rowCount(view->rootIndex()) - 1; row >= 0; --row)
		stack.push_back(std::make_pair(model->index(row, 0, view->rootIndex()), 0));
	while (!stack.empty() && (int)rows.size() < max)
	{
		const QModelIndex index = stack.back().first;
		const int depth = stack.back().second;
		stack.pop_back();
		CJsonValue r = CJsonValue::object();
		QStringList columns;
		for (int column = 0; column < model->columnCount(index.parent()); ++column)
			columns << index.sibling(index.row(), column).data().toString();
		r.set("text", windowJson(ctrl, columns.size() == 1 ? columns.first() : columns.join(" | ")));
		if (tree)
			r.set("depth", depth);
		if (selection && selection->isSelected(index))
			r.set("selected", true);
		if (qobject_cast<CSceneTreeView *>(view))
		{
			r.set("node", (uint32)index.data(CSceneTreeModel::NodeRole).toUInt());
			const int primitive = index.data(CSceneTreeModel::PrimitiveRole).toInt();
			if (primitive >= 0)
				r.set("primitive", primitive);
			r.set("kind", NLMTLDOC::sceneNodeKindName((NLMTLDOC::TSceneNodeKind)index.data(CSceneTreeModel::KindRole).toInt()));
			if (index.data(CSceneTreeModel::DrawsRole).toBool())
				r.set("shown", index.data(CSceneTreeModel::ShownRole).toBool());
			if (index.data(CSceneTreeModel::MarkedRole).toBool())
				r.set("marked", true);
		}
		rows.push(r);
		if (tree && tree->isExpanded(index))
		{
			for (int row = model->rowCount(index) - 1; row >= 0; --row)
				stack.push_back(std::make_pair(model->index(row, 0, index), depth + 1));
		}
	}
	return rows;
}

/// What a widget shows and holds, without its children
CJsonValue widgetJson(CEditorCtrl &ctrl, QWidget *widget, const QHash<QWidget *, SPanelControl> &panel, bool geometry)
{
	CJsonValue w = CJsonValue::object();
	w.set("id", toJson(widgetId(widget)));
	w.set("class", widget->metaObject()->className());
	if (!widget->objectName().isEmpty())
		w.set("name", toJson(widget->objectName()));
	if (widget->isWindow() && !widget->windowTitle().isEmpty())
		w.set("title", windowJson(ctrl, widget->windowTitle()));
	const QHash<QWidget *, SPanelControl>::const_iterator control = panel.constFind(widget);
	if (control != panel.constEnd())
	{
		if (!control->Param.isEmpty())
			w.set("param", toJson(control->Param));
		if (!control->Control.isEmpty())
			w.set("control", toJson(control->Control));
		if (!control->Caption.isEmpty())
			w.set("label", windowJson(ctrl, control->Caption));
		if (!control->Rollout.isEmpty())
			w.set("rollout", windowJson(ctrl, control->Rollout));
	}
	if (NLMTLUI::CSpinner *spinner = qobject_cast<NLMTLUI::CSpinner *>(widget))
	{
		w.set("value", spinner->value());
		w.set("text", windowJson(ctrl, spinner->lineEdit()->text()));
		w.set("range", CJsonValue::object().set("min", spinner->minimum()).set("max", spinner->maximum()).set("step", spinner->singleStep()));
	}
	else if (NLMTLUI::CColorSwatch *swatch = qobject_cast<NLMTLUI::CColorSwatch *>(widget))
	{
		w.set("value", colourJson(swatch->color()));
		if (!swatch->label().isEmpty())
			w.set("label", windowJson(ctrl, swatch->label()));
	}
	else if (NLMTLUI::CMapButton *map = qobject_cast<NLMTLUI::CMapButton *>(widget))
	{
		w.set("text", windowJson(ctrl, map->displayText()));
		if (!map->file().isEmpty())
			w.set("file", windowJson(ctrl, map->file()));
		if (map->hasError())
			w.set("error", windowJson(ctrl, map->errorMessage()));
		w.set("expanded", map->isExpanded());
	}
	else if (NLMTLUI::CRollout *rollout = qobject_cast<NLMTLUI::CRollout *>(widget))
	{
		w.set("title", windowJson(ctrl, rollout->title()));
		if (!rollout->remark().isEmpty())
			w.set("remark", windowJson(ctrl, rollout->remark()));
		w.set("open", rollout->isOpen());
	}
	else if (NLMTLUI::CGroupBox *group = qobject_cast<NLMTLUI::CGroupBox *>(widget))
	{
		w.set("title", windowJson(ctrl, group->title()));
	}
	else if (NLMTLUI::CElidedLabel *label = qobject_cast<NLMTLUI::CElidedLabel *>(widget))
	{
		w.set("text", windowJson(ctrl, label->text()));
	}
	else if (QAbstractButton *button = qobject_cast<QAbstractButton *>(widget))
	{
		w.set("text", windowJson(ctrl, plainText(button->text())));
		if (button->isCheckable())
			w.set("checked", button->isChecked());
	}
	else if (QLabel *label = qobject_cast<QLabel *>(widget))
	{
		if (!label->text().isEmpty())
			w.set("text", windowJson(ctrl, label->text()));
	}
	else if (QLineEdit *edit = qobject_cast<QLineEdit *>(widget))
	{
		w.set("text", windowJson(ctrl, edit->echoMode() == QLineEdit::Normal ? edit->text() : QString(edit->text().size(), '*')));
	}
	else if (QComboBox *combo = qobject_cast<QComboBox *>(widget))
	{
		w.set("value", (sint32)combo->currentIndex());
		w.set("text", windowJson(ctrl, combo->currentText()));
		CJsonValue items = CJsonValue::array();
		for (int i = 0; i < combo->count() && i < 64; ++i)
			items.push(windowJson(ctrl, combo->itemText(i)));
		w.set("items", items);
	}
	else if (QAbstractItemView *view = qobject_cast<QAbstractItemView *>(widget))
	{
		if (view->model())
		{
			w.set("rows", (sint32)view->model()->rowCount(view->rootIndex()));
			if (view->currentIndex().isValid())
				w.set("current", windowJson(ctrl, view->currentIndex().data().toString()));
			// the rows shown, first ones first (the Scene tree as unfolded, the slots of a grid of the Materials panel)
			w.set("shown_rows", itemRowsJson(ctrl, view, 40));
		}
	}
	else if (QSplitter *splitter = qobject_cast<QSplitter *>(widget))
	{
		CJsonValue sizes = CJsonValue::array();
		for (int size : splitter->sizes())
			sizes.push(CJsonValue((sint32)size));
		w.set("sizes", sizes);
	}
	else if (QStatusBar *status = qobject_cast<QStatusBar *>(widget))
	{
		w.set("text", windowJson(ctrl, status->currentMessage()));
	}
	else if (QTabBar *tabs = qobject_cast<QTabBar *>(widget))
	{
		// the tabs (the Messages tab with its count), the one shown
		CJsonValue list = CJsonValue::array();
		for (int i = 0; i < tabs->count(); ++i)
			list.push(windowJson(ctrl, tabs->tabText(i)));
		w.set("tabs", list);
		w.set("current", (sint32)tabs->currentIndex());
	}
	else if (qobject_cast<QPlainTextEdit *>(widget) || qobject_cast<QTextEdit *>(widget))
	{
		// the last lines of a text (the Console tab, a list of failures): the log of the window is window text
		QPlainTextEdit *plain = qobject_cast<QPlainTextEdit *>(widget);
		const QTextDocument *document = plain ? plain->document() : qobject_cast<QTextEdit *>(widget)->document();
		w.set("lines", (sint32)document->blockCount());
		QStringList last;
		for (QTextBlock block = document->lastBlock(); block.isValid() && last.size() < 40; block = block.previous())
			last.prepend(block.text());
		w.set("text", windowJson(ctrl, last.join("\n")));
	}
	if (!widget->isEnabled())
		w.set("enabled", false);
	if (!widget->isVisible())
		w.set("visible", false);
	if (!widget->toolTip().isEmpty())
		w.set("tooltip", windowJson(ctrl, widget->toolTip()));
	if (widget->hasFocus())
		w.set("focus", true);
	if (geometry)
	{
		const QPoint at = widget->mapTo(widget->window(), QPoint(0, 0));
		CJsonValue rect = CJsonValue::array();
		rect.push(CJsonValue((sint32)at.x()));
		rect.push(CJsonValue((sint32)at.y()));
		rect.push(CJsonValue((sint32)widget->width()));
		rect.push(CJsonValue((sint32)widget->height()));
		w.set("rect", rect);
	}
	return w;
}

struct STreeBudget
{
	uint Left = 0;
	bool Truncated = false;
};

/// The node of a widget with its children down to a depth; every node, the cut ones too, counts once
CJsonValue treeJson(CEditorCtrl &ctrl, QWidget *widget, const QHash<QWidget *, SPanelControl> &panel, int depth, bool visibleOnly, bool geometry, STreeBudget &budget)
{
	--budget.Left;
	CJsonValue node = widgetJson(ctrl, widget, panel, geometry);
	const QList<QWidget *> children = widget->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
	if (children.isEmpty())
		return node;
	if (depth <= 0)
	{
		node.set("children_not_shown", (sint32)children.size());
		return node;
	}
	CJsonValue list = CJsonValue::array();
	for (QWidget *child : children)
	{
		if (child->isWindow() || (visibleOnly && !child->isVisible()))
			continue;
		if (budget.Left == 0)
		{
			budget.Truncated = true;
			break;
		}
		list.push(treeJson(ctrl, child, panel, depth - 1, visibleOnly, geometry, budget));
	}
	if (list.size() > 0)
		node.set("children", list);
	return node;
}

// ---------------------------------------------------------------------------------------------
// Targets

/// The rollouts of a page by the argument panel: material (the default), node or lights
NLMTLUI::CRolloutStack *rolloutStackOf(CEditorCtrl &ctrl, const CCtrlCall &call)
{
	const QString panel = argText(call, "panel");
	if (panel == QLatin1String("node"))
		return ctrl.window()->nodePage()->rolloutStack();
	if (panel == QLatin1String("lights"))
		return ctrl.window()->lightingPanel()->rolloutStack();
	return ctrl.window()->materialPanel()->rolloutStack();
}

/// A rollout of a page by its title, or null with its page and the titles it has
NLMTLUI::CRollout *findRollout(CEditorCtrl &ctrl, const CCtrlCall &call, const QString &title, QString &error)
{
	NLMTLUI::CRolloutStack *stack = rolloutStackOf(ctrl, call);
	NLMTLUI::CRollout *rollout = stack->rollout(title);
	if (rollout)
		return rollout;
	QStringList titles;
	for (int i = 0; i < stack->count(); ++i)
		titles << stack->rolloutAt(i)->title();
	const QString panel = argText(call, "panel");
	error = QString("no rollout '%1' in the %2 panel; its rollouts are: %3").arg(title, panel.isEmpty() ? QString("Material") : panel.left(1).toUpper() + panel.mid(1), titles.join(", "));
	return nullptr;
}

/// The widget an input or a query is about. The forms, by argument: id (a path of ui.tree), name (an
/// object name, which must be unique among what is shown), param (the control of a parameter of the
/// Material panel), control (a control id of the NeL Material script), text (a button by its caption,
/// in dialog or the window), rollout (the title bar of a rollout, of the page panel names).
QWidget *findTarget(CEditorCtrl &ctrl, const CCtrlCall &call, QString &error)
{
	const QString id = argText(call, "id");
	if (!id.isEmpty())
		return widgetById(id, error);
	const QString param = argText(call, "param");
	if (!param.isEmpty())
	{
		NLMTL::CParamKey key;
		if (!parseKey(toUtf8(param), key))
		{
			error = QString("there is no parameter '%1' in the catalogue").arg(param);
			return nullptr;
		}
		QWidget *control = ctrl.window()->materialPanel()->rollouts()->control(key);
		if (!control)
			error = QString("'%1' has no control of its own in the Material panel").arg(param);
		return control;
	}
	const QString controlId = argText(call, "control");
	if (!controlId.isEmpty())
	{
		CMaterialRollouts *rollouts = ctrl.window()->materialPanel()->rollouts();
		for (const std::pair<NLMTLUI::CRollout *, NLMTLUI::CRolloutLayout *> &entry : panelRollouts(rollouts))
		{
			if (entry.second && entry.second->widget(controlId))
				return entry.second->widget(controlId);
		}
		error = QString("no control '%1' in the rollouts of the Material panel (ui.panel_controls lists them)").arg(controlId);
		return nullptr;
	}
	const QString rolloutTitle = argText(call, "rollout");
	if (!rolloutTitle.isEmpty())
	{
		NLMTLUI::CRollout *rollout = findRollout(ctrl, call, rolloutTitle, error);
		return rollout ? rollout->titleButton() : nullptr;
	}
	// the window, or one dialog, and what is shown in it
	QList<QWidget *> scopes;
	const QString dialog = argText(call, "dialog");
	if (!dialog.isEmpty())
	{
		for (QWidget *top : visibleTopLevels())
		{
			if (top->windowTitle() == dialog || QString::fromLatin1(top->metaObject()->className()) == dialog || top->objectName() == dialog || widgetId(top) == dialog)
				scopes.append(top);
		}
		if (scopes.isEmpty())
		{
			error = QString("no dialog '%1' is shown (ui.dialogs lists them)").arg(dialog);
			return nullptr;
		}
	}
	else
	{
		QWidget *modal = CEditorCtrl::modalDialog();
		scopes = modal ? QList<QWidget *>() << modal : visibleTopLevels();
	}
	const QString name = argText(call, "name");
	const QString text = argText(call, "text");
	if (name.isEmpty() && text.isEmpty())
	{
		error = "give the widget by id, name, param, control, text (and dialog) or rollout";
		return nullptr;
	}
	QList<QWidget *> found;
	for (QWidget *scope : scopes)
	{
		QList<QWidget *> all = scope->findChildren<QWidget *>();
		all.prepend(scope);
		for (QWidget *widget : all)
		{
			if (!widget->isVisible())
				continue;
			if (!name.isEmpty() && widget->objectName() != name)
				continue;
			if (!text.isEmpty())
			{
				QAbstractButton *button = qobject_cast<QAbstractButton *>(widget);
				if (!button || plainText(button->text()) != text)
					continue;
			}
			found.append(widget);
		}
	}
	if (found.isEmpty())
	{
		error = name.isEmpty() ? QString("no button '%1' is shown%2").arg(text, dialog.isEmpty() ? QString() : " in " + dialog)
		                       : QString("no widget named '%1' is shown").arg(name);
		return nullptr;
	}
	if (found.size() > 1)
	{
		QStringList ids;
		for (QWidget *widget : found)
			ids << widgetId(widget);
		error = QString("%1 widgets match: %2; give one by id").arg(found.size()).arg(ids.join(", "));
		return nullptr;
	}
	return found.first();
}

CSchema targetArgs(CSchema schema = CSchema())
{
	return schema.str("id", "The widget by its id (ui.tree gives them).", false, 2048)
	    .str("name", "The widget by its object name, unique among what is shown.", false, 256)
	    .str("param", "The control of a parameter of the Material panel (cDiffuse, tTexture_1, tTexture_1.uOffset).", false, 128)
	    .str("control", "A control of the Material panel by the id of the NeL Material script (cpAmbient...).", false, 128)
	    .str("text", "A button by its caption (Save, Discard...).", false, 256)
	    .str("dialog", "Where text and name look: a dialog by its title or class (the dialog that takes the input, else the window, by default).", false, 256)
	    .str("rollout", "The title bar of a rollout, by its title, in the panel given by panel.", false, 128)
	    .choice("panel", "material|node|lights", "Where rollout looks: the Material page (the default), the Node page or the Lights tab.");
}

/// The state of a widget after an input, for the answer
CJsonValue afterJson(CEditorCtrl &ctrl, QWidget *widget)
{
	CJsonValue r = CJsonValue::object();
	if (widget)
		r.set("widget", widgetJson(ctrl, widget, panelControls(ctrl), false));
	if (CSessionController *controller = ctrl.controller())
	{
		if (IEditorDocument *active = controller->activeDocument())
		{
			if (active->undoStack())
				r.set("undo_text", windowJson(ctrl, active->undoStack()->undoText()));
			r.set("dirty", active->isDirty());
		}
	}
	return r;
}

/// A job of one step: the input at a point of the widget, checked again as it is delivered
TInputJob clickJob(CEditorCtrl &ctrl, QWidget *target, const QPoint &pos, Qt::MouseButton button, Qt::KeyboardModifiers modifiers, bool doubleClick)
{
	TInputJob job(new SInputJob());
	QPointer<QWidget> guarded(target);
	CEditorCtrl *c = &ctrl;
	job->Steps.push_back([guarded, pos, button, modifiers, doubleClick, c](SInputJob &j) {
		if (!guarded)
		{
			j.Error = "the widget went away before the click";
			return false;
		}
		QWidget *hit = nullptr;
		QString reason;
		if (!reachPoint(guarded, pos, hit, reason))
		{
			j.Error = reason;
			return false;
		}
		j.Result = afterJson(*c, nullptr);
		j.Result.set("clicked", toJson(widgetId(guarded)));
		if (hit != guarded)
			j.Result.set("hit", toJson(widgetId(hit)));
		sendClick(hit, hit->mapFrom(guarded->window(), guarded->mapTo(guarded->window(), pos)), button, modifiers, doubleClick);
		return true;
	});
	job->Finish = [guarded, c](SInputJob &j) {
		CJsonValue r = afterJson(*c, guarded);
		r.set("clicked", j.Result.get("clicked"));
		if (j.Result.has("hit"))
			r.set("hit", j.Result.get("hit"));
		j.Result = r;
	};
	return job;
}

QPoint callPoint(const CCtrlCall &call, QWidget *widget)
{
	if (call.getArgs().get("x").isNull())
		return widget->rect().center();
	return QPoint((int)argInt(call, "x", 0), (int)argInt(call, "y", 0));
}

// ---------------------------------------------------------------------------------------------
// Methods: looking

void methodTree(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QWidget *root = ctrl.window();
	const QString rootArg = argText(call, "root");
	if (!rootArg.isEmpty())
	{
		QString error;
		root = widgetById(rootArg, error);
		if (!root)
		{
			// an object name, as a shortcut
			for (QWidget *top : visibleTopLevels())
			{
				if (top->objectName() == rootArg)
					root = top;
				else if (QWidget *child = top->findChild<QWidget *>(rootArg))
					root = root ? root : child;
			}
		}
		if (!root)
		{
			failCall(ctrl, call, error);
			return;
		}
	}
	STreeBudget budget;
	budget.Left = (uint)argInt(call, "max", 300);
	const CJsonValue tree = treeJson(ctrl, root, panelControls(ctrl), (int)argInt(call, "depth", 4), argBool(call, "visible_only", true), argBool(call, "geometry", true), budget);
	CJsonValue r = CJsonValue::object();
	r.set("tree", tree);
	r.set("truncated", budget.Truncated);
	CJsonValue tops = CJsonValue::array();
	for (QWidget *top : visibleTopLevels())
		tops.push(toJson(widgetId(top)));
	r.set("windows", tops);
	call.reply(r);
}

void methodPanelControls(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CMaterialPanel *panel = ctrl.window()->materialPanel();
	CMaterialRollouts *rollouts = panel->rollouts();
	const QHash<QWidget *, SPanelControl> map = panelControls(ctrl);
	CJsonValue controls = CJsonValue::array();
	const bool shownOnly = argBool(call, "shown_only", false);
	for (const NLMTL::CParamKey &key : rollouts->boundKeys())
	{
		QWidget *widget = rollouts->control(key);
		if (!widget || (shownOnly && !widget->isVisible()))
			continue;
		CJsonValue c = widgetJson(ctrl, widget, map, false);
		// a control in a closed rollout is not shown: ui.rollout opens it
		c.set("shown", widget->isVisible());
		controls.push(c);
	}
	CJsonValue buttons = CJsonValue::array();
	QList<QPushButton *> list;
	for (int i = 0; i < 3; ++i)
		list << rollouts->alphaPresetButton((NLMTL::TAlphaPreset)i);
	list << rollouts->stagePresetButton() << panel->convertButton();
	for (QPushButton *button : list)
	{
		if (button && (!shownOnly || button->isVisible()))
			buttons.push(widgetJson(ctrl, button, map, false).set("shown", button->isVisible()));
	}
	CJsonValue rolloutList = CJsonValue::array();
	for (const std::pair<NLMTLUI::CRollout *, NLMTLUI::CRolloutLayout *> &entry : panelRollouts(rollouts))
	{
		NLMTLUI::CRollout *rollout = entry.first;
		if (rollout)
			rolloutList.push(CJsonValue::object().set("title", windowJson(ctrl, rollout->title())).set("open", rollout->isOpen()).set("shown", rollout->isVisible()));
	}
	CJsonValue r = CJsonValue::object();
	r.set("title", windowJson(ctrl, panel->title()));
	if (!panel->useLabel()->isHidden())
		r.set("uses", windowJson(ctrl, panel->useLabel()->text()));
	r.set("message", windowJson(ctrl, panel->messageText()));
	r.set("rollouts", rolloutList);
	r.set("controls", controls);
	r.set("buttons", buttons);
	call.reply(r);
}

void methodGrab(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QWidget *target = ctrl.window();
	const bool wholeWindow = argText(call, "id").isEmpty() && argText(call, "name").isEmpty() && argText(call, "param").isEmpty() && argText(call, "control").isEmpty()
	    && argText(call, "text").isEmpty() && argText(call, "rollout").isEmpty() && argText(call, "dialog").isEmpty();
	QString error;
	if (!wholeWindow)
	{
		target = argText(call, "dialog").isEmpty() || !argText(call, "name").isEmpty() || !argText(call, "text").isEmpty() ? findTarget(ctrl, call, error) : nullptr;
		if (!target && !argText(call, "dialog").isEmpty() && error.isEmpty())
		{
			for (QWidget *top : visibleTopLevels())
			{
				if (top->windowTitle() == argText(call, "dialog") || QString::fromLatin1(top->metaObject()->className()) == argText(call, "dialog"))
					target = top;
			}
			if (!target)
				error = QString("no dialog '%1' is shown").arg(argText(call, "dialog"));
		}
		if (!target)
		{
			failCall(ctrl, call, error);
			return;
		}
	}
	CJsonValue r = CJsonValue::object();
	r.set("widget", toJson(widgetId(target)));
	QImage image;
	QString viewError;
	if (target == ctrl.window())
	{
		image = ctrl.window()->grabWindow(&viewError);
	}
	else
	{
		image = target->grab().toImage();
		// the view's place holds nothing in a picture of the widgets: the driver draws its window itself
		CViewportWidget *view = ctrl.window()->viewport();
		if ((target == view || target->isAncestorOf(view)) && view->isVisible())
		{
			const QImage frame = view->grabShownFrame(&viewError);
			if (!frame.isNull())
			{
				QImage composed = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
				QImage placed = frame;
				placed.setDevicePixelRatio(image.devicePixelRatio());
				QPainter painter(&composed);
				painter.drawImage(view->mapTo(target, QPoint(0, 0)), placed);
				painter.end();
				image = composed;
			}
		}
	}
	if (!viewError.isEmpty())
		r.set("view_error", windowJson(ctrl, viewError));
	r.set("device_pixel_ratio", image.devicePixelRatio());
	replyWithImage(call, image, r);
}

void methodSample(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	const TMaterialId id = callMaterial(ctrl, call, document);
	if (id == 0)
		return;
	NL3D::CMaterial material;
	QString error;
	if (!document->materials()->sampleMaterial(id, material, error))
	{
		failCall(ctrl, call, "the material has no sample: " + error);
		return;
	}
	CViewportWidget *view = ctrl.window()->viewport();
	if (!view->isReady())
	{
		call.fail("the samples are drawn with the driver of the 3D view, which has none yet");
		return;
	}
	const QImage image = view->samples().renderImage(material, (int)argInt(call, "size", 128), error);
	if (image.isNull())
	{
		failCall(ctrl, call, "the sample could not be drawn: " + error);
		return;
	}
	replyWithImage(call, image, CJsonValue::object().set("material", (uint64)id));
}

CJsonValue buttonsJson(CEditorCtrl &ctrl, QWidget *dialog)
{
	CJsonValue list = CJsonValue::array();
	for (QAbstractButton *button : dialog->findChildren<QAbstractButton *>())
	{
		if (!button->isVisible() || button->text().isEmpty())
			continue;
		CJsonValue b = CJsonValue::object();
		b.set("text", windowJson(ctrl, plainText(button->text())));
		b.set("id", toJson(widgetId(button)));
		if (!button->isEnabled())
			b.set("enabled", false);
		list.push(b);
	}
	return list;
}

void methodDialogs(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CJsonValue list = CJsonValue::array();
	for (QWidget *top : visibleTopLevels())
	{
		if (top == ctrl.window())
			continue;
		CJsonValue d = CJsonValue::object();
		d.set("id", toJson(widgetId(top)));
		d.set("class", top->metaObject()->className());
		d.set("title", windowJson(ctrl, top->windowTitle()));
		d.set("modal", top == CEditorCtrl::modalDialog());
		if (qobject_cast<NLMTLUI::CTextureSelectDialog *>(top))
			d.set("kind", "select_texture");
		else if (qobject_cast<NLMTLUI::CColorSelectorDialog *>(top))
			d.set("kind", "color_selector");
		else if (QMessageBox *box = qobject_cast<QMessageBox *>(top))
		{
			d.set("kind", "message_box");
			d.set("text", windowJson(ctrl, box->text()));
		}
		else if (QMenu *menu = qobject_cast<QMenu *>(top))
		{
			d.set("kind", "menu");
			CJsonValue items = CJsonValue::array();
			for (QAction *action : menu->actions())
			{
				if (action->isSeparator() || !action->isVisible())
					continue;
				CJsonValue a = CJsonValue::object().set("text", windowJson(ctrl, plainText(action->text())));
				if (!action->isEnabled())
					a.set("enabled", false);
				items.push(a);
			}
			d.set("items", items);
		}
		else if (top->windowType() == Qt::Popup)
			d.set("kind", "popup");
		else
			d.set("kind", "dialog");
		d.set("buttons", buttonsJson(ctrl, top));
		list.push(d);
	}
	call.reply(CJsonValue::object().set("dialogs", list).set("modal", CEditorCtrl::modalDialog() ? windowJson(ctrl, CEditorCtrl::describe(CEditorCtrl::modalDialog())) : CJsonValue()));
}

// ---------------------------------------------------------------------------------------------
// Methods: input

void methodClick(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString error;
	QWidget *target = findTarget(ctrl, call, error);
	if (!target)
	{
		failCall(ctrl, call, error);
		return;
	}
	const QPoint pos = callPoint(call, target);
	QWidget *hit = nullptr;
	if (!reachPoint(target, pos, hit, error))
	{
		failCall(ctrl, call, error);
		return;
	}
	const QString button = argText(call, "button", "left");
	const Qt::MouseButton mouse = button == "right" ? Qt::RightButton : (button == "middle" ? Qt::MiddleButton : Qt::LeftButton);
	startInput(ctrl, call, clickJob(ctrl, target, pos, mouse, argModifiers(call), argBool(call, "double", false)));
}

/// The text field of a target: itself, the field of a spinner, or the one field inside it
QLineEdit *fieldOf(QWidget *target)
{
	if (QLineEdit *edit = qobject_cast<QLineEdit *>(target))
		return edit;
	if (NLMTLUI::CSpinner *spinner = qobject_cast<NLMTLUI::CSpinner *>(target))
		return spinner->lineEdit();
	const QList<QLineEdit *> edits = target->findChildren<QLineEdit *>();
	return edits.size() == 1 ? edits.first() : nullptr;
}

/// The steps of typing into a field as a user does: a click into it, Ctrl+A when the text is replaced,
/// the characters, and Enter
void typeSteps(SInputJob &job, QPointer<QLineEdit> edit, const QString &text, bool clear, bool submit)
{
	job.Steps.push_back([edit](SInputJob &j) {
		if (!edit)
		{
			j.Error = "the text field went away";
			return false;
		}
		QWidget *hit = nullptr;
		QString reason;
		if (!reachPoint(edit, edit->rect().center(), hit, reason))
		{
			j.Error = reason;
			return false;
		}
		sendClick(hit, hit->mapFrom(edit, edit->rect().center()), Qt::LeftButton, Qt::NoModifier, false);
		return true;
	});
	job.Steps.push_back([edit, text, clear, submit](SInputJob &j) {
		if (!edit)
		{
			j.Error = "the text field went away";
			return false;
		}
		if (clear)
			sendKey(edit, Qt::Key_A, Qt::ControlModifier, QString());
		for (const QChar c : text)
		{
			if (!edit)
				break;
			sendKey(edit, Qt::Key_unknown, Qt::NoModifier, QString(c));
		}
		if (submit && edit)
			sendKey(edit, Qt::Key_Return, Qt::NoModifier, QString("\r"));
		return true;
	});
}

void methodType(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString error;
	QWidget *target = findTarget(ctrl, call, error);
	if (!target)
	{
		failCall(ctrl, call, error);
		return;
	}
	QLineEdit *edit = fieldOf(target);
	if (!edit)
	{
		failCall(ctrl, call, QString("%1 has no text field to type into").arg(CEditorCtrl::describe(target)));
		return;
	}
	const QString text = argText(call, "text");
	for (const QChar c : text)
	{
		if (c.unicode() < 0x20)
		{
			call.fail("the text has a control character: Enter is submit, the other keys are ui.key");
			return;
		}
	}
	QWidget *hit = nullptr;
	if (!reachPoint(edit, edit->rect().center(), hit, error))
	{
		failCall(ctrl, call, error);
		return;
	}
	TInputJob job(new SInputJob());
	typeSteps(*job, edit, text, argBool(call, "clear", true), argBool(call, "submit", true));
	QPointer<QWidget> guarded(target);
	CEditorCtrl *c = &ctrl;
	job->Finish = [guarded, c](SInputJob &j) { j.Result = afterJson(*c, guarded); };
	startInput(ctrl, call, job);
}

void methodSpinnerDrag(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString error;
	QWidget *target = findTarget(ctrl, call, error);
	NLMTLUI::CSpinner *spinner = target ? qobject_cast<NLMTLUI::CSpinner *>(target) : nullptr;
	if (!spinner)
	{
		failCall(ctrl, call, target ? QString("%1 is not a spinner").arg(CEditorCtrl::describe(target)) : error);
		return;
	}
	const bool down = argText(call, "arrow", "up") == "down";
	const QPoint from = (down ? spinner->downArrowRect() : spinner->upArrowRect()).center();
	QWidget *hit = nullptr;
	if (!reachPoint(spinner, from, hit, error))
	{
		failCall(ctrl, call, error);
		return;
	}
	const int pixels = (int)argInt(call, "pixels", 0);
	const QString fine = argText(call, "fine", "none");
	const Qt::KeyboardModifiers modifiers = fine == "ctrl" ? Qt::ControlModifier : (fine == "alt" ? Qt::AltModifier : Qt::NoModifier);
	TInputJob job(new SInputJob());
	QPointer<NLMTLUI::CSpinner> guarded(spinner);
	job->Steps.push_back([guarded, from, pixels, modifiers](SInputJob &j) {
		if (!guarded)
		{
			j.Error = "the spinner went away";
			return false;
		}
		QWidget *at = nullptr;
		QString reason;
		if (!reachPoint(guarded, from, at, reason))
		{
			j.Error = reason;
			return false;
		}
		// up the screen raises the value; the whole drag in one go, so nothing stays held
		sendDrag(guarded, from, from - QPoint(0, pixels), Qt::LeftButton, modifiers);
		return true;
	});
	CEditorCtrl *c = &ctrl;
	job->Finish = [guarded, c](SInputJob &j) { j.Result = afterJson(*c, guarded); };
	startInput(ctrl, call, job);
}

void methodChoose(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString error;
	QWidget *target = findTarget(ctrl, call, error);
	QComboBox *combo = target ? qobject_cast<QComboBox *>(target) : nullptr;
	if (!combo)
	{
		failCall(ctrl, call, target ? QString("%1 is not a drop-down list").arg(CEditorCtrl::describe(target)) : error);
		return;
	}
	int index = -1;
	if (!call.getArgs().get("index").isNull())
		index = (int)argInt(call, "index", 0);
	else
		index = combo->findText(argText(call, "item"), Qt::MatchExactly);
	if (index < 0 || index >= combo->count())
	{
		QStringList items;
		for (int i = 0; i < combo->count(); ++i)
			items << combo->itemText(i);
		failCall(ctrl, call, QString("the drop-down has no such item; its items are: %1").arg(items.join(", ")));
		return;
	}
	QWidget *hit = nullptr;
	if (!reachPoint(combo, combo->rect().center(), hit, error))
	{
		failCall(ctrl, call, error);
		return;
	}
	TInputJob job(new SInputJob());
	QPointer<QComboBox> guarded(combo);
	// the press opens the list, as a user's
	job->Steps.push_back([guarded](SInputJob &j) {
		if (!guarded)
		{
			j.Error = "the drop-down went away";
			return false;
		}
		QWidget *at = nullptr;
		QString reason;
		if (!reachPoint(guarded, guarded->rect().center(), at, reason))
		{
			j.Error = reason;
			return false;
		}
		sendMouse(guarded, QEvent::MouseButtonPress, guarded->rect().center(), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		return true;
	});
	job->Steps.push_back([guarded, index](SInputJob &j) {
		if (!guarded || !guarded->view() || !guarded->view()->isVisible())
		{
			j.Error = "the list of the drop-down did not open, or closed before the item was clicked";
			return false;
		}
		QAbstractItemView *view = guarded->view();
		const QModelIndex item = view->model()->index(index, guarded->modelColumn(), view->rootIndex());
		view->scrollTo(item);
		const QRect rect = view->visualRect(item);
		if (!rect.isValid())
		{
			j.Error = "the item is not shown in the open list";
			return false;
		}
		sendMouse(view->viewport(), QEvent::MouseMove, rect.center(), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
		sendClick(view->viewport(), rect.center(), Qt::LeftButton, Qt::NoModifier, false);
		return true;
	});
	// the open list takes no release for a double click interval after it opened, as it would take the one of the
	// click that opened it
	job->Delays.push_back(0);
	job->Delays.push_back(QApplication::doubleClickInterval() + 50);
	CEditorCtrl *c = &ctrl;
	job->Finish = [guarded, c](SInputJob &j) {
		j.Result = afterJson(*c, guarded);
		if (guarded && guarded->view() && guarded->view()->isVisible())
			j.Result.set("note", "the list is still open");
	};
	startInput(ctrl, call, job);
}

/// A key by its name, as QKeySequence reads it ("Z", "Ctrl+S", "Escape", "Return", "F2")
bool parseKeyName(const QString &name, int &key, Qt::KeyboardModifiers &modifiers)
{
	const QKeySequence sequence = QKeySequence::fromString(name, QKeySequence::PortableText);
	if (sequence.count() != 1)
		return false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	const QKeyCombination combination = sequence[0];
	key = (int)combination.key();
	modifiers = combination.keyboardModifiers();
#else
	const int combined = sequence[0];
	key = combined & ~Qt::KeyboardModifierMask;
	modifiers = Qt::KeyboardModifiers(combined & Qt::KeyboardModifierMask);
#endif
	return key != 0 && key != Qt::Key_unknown;
}

void methodKey(CEditorCtrl &ctrl, CCtrlCall &call)
{
	int key = 0;
	Qt::KeyboardModifiers modifiers;
	const QString name = argText(call, "key");
	if (!parseKeyName(name, key, modifiers))
	{
		failCall(ctrl, call, QString("'%1' is not a key: a name as Z, Ctrl+S, Shift+Z, Escape, Return, Tab, Up, F2").arg(name));
		return;
	}
	QWidget *target = nullptr;
	QString error;
	const bool given = !argText(call, "id").isEmpty() || !argText(call, "name").isEmpty() || !argText(call, "param").isEmpty() || !argText(call, "control").isEmpty()
	    || !argText(call, "text").isEmpty() || !argText(call, "dialog").isEmpty();
	if (given)
	{
		target = findTarget(ctrl, call, error);
		if (!target && !argText(call, "dialog").isEmpty() && argText(call, "name").isEmpty() && argText(call, "text").isEmpty())
		{
			for (QWidget *top : visibleTopLevels())
			{
				if (top->windowTitle() == argText(call, "dialog") || QString::fromLatin1(top->metaObject()->className()) == argText(call, "dialog"))
					target = top;
			}
		}
	}
	else
	{
		// what has the focus: in the dialog that takes the input, else in the window
		QWidget *popup = QApplication::activePopupWidget();
		QWidget *modal = CEditorCtrl::modalDialog();
		QWidget *window = popup ? popup : (modal ? modal : ctrl.window());
		target = window->focusWidget() ? window->focusWidget() : window;
	}
	if (!target)
	{
		failCall(ctrl, call, error.isEmpty() ? QString("no such widget is shown") : error);
		return;
	}
	QWidget *modal = CEditorCtrl::modalDialog();
	if (modal && target->window() != modal && !QApplication::activePopupWidget())
	{
		failCall(ctrl, call, QString("the dialog %1 takes the input: the key goes to it or nowhere").arg(CEditorCtrl::describe(modal)));
		return;
	}
	QString text = argText(call, "text");
	if (text.isEmpty() && modifiers == Qt::NoModifier && name.size() == 1)
		text = name.toLower();
	TInputJob job(new SInputJob());
	QPointer<QWidget> guarded(target);
	job->Steps.push_back([guarded, key, modifiers, text](SInputJob &j) {
		if (!guarded)
		{
			j.Error = "the widget went away before the key";
			return false;
		}
		sendKey(guarded, key, modifiers, text);
		return true;
	});
	CEditorCtrl *c = &ctrl;
	const QString targetId = widgetId(target);
	job->Finish = [guarded, c, targetId](SInputJob &j) {
		j.Result = afterJson(*c, guarded);
		j.Result.set("sent_to", toJson(targetId));
	};
	startInput(ctrl, call, job);
}

/// An entry of a menu by its text: the same text, else the one entry whose text goes on after it (Undo
/// <the edit>)
QAction *entryOf(const QList<QAction *> &actions, const QString &text)
{
	QAction *startsWith = nullptr;
	int starts = 0;
	for (QAction *action : actions)
	{
		if (action->isSeparator())
			continue;
		const QString shown = plainText(action->text());
		if (shown == text)
			return action;
		if (shown.startsWith(text + " "))
		{
			startsWith = action;
			++starts;
		}
	}
	return starts == 1 ? startsWith : nullptr;
}

QAction *findAction(CEditorCtrl &ctrl, const QString &given, QString &error)
{
	CMainWindow *window = ctrl.window();
	const QStringList path = given.split('/', Qt::SkipEmptyParts);
	if (path.size() >= 2)
	{
		// a menu of the menu bar, its sub-menus, then the entry
		QList<QAction *> actions = window->menuBar()->actions();
		QAction *found = nullptr;
		for (int level = 0; level < path.size(); ++level)
		{
			found = entryOf(actions, path[level]);
			if (!found)
			{
				error = QString("no menu entry '%1' in '%2'").arg(path[level], path.mid(0, level).join('/'));
				return nullptr;
			}
			if (level + 1 < path.size())
			{
				if (!found->menu())
				{
					error = QString("'%1' is not a menu").arg(path.mid(0, level + 1).join('/'));
					return nullptr;
				}
				actions = found->menu()->actions();
			}
		}
		return found;
	}
	QList<QAction *> matches;
	for (QAction *action : window->findChildren<QAction *>())
	{
		if (action->isSeparator() || action->menu())
			continue;
		if (action->objectName() == given || plainText(action->text()) == given)
		{
			if (!matches.contains(action))
				matches.append(action);
		}
	}
	if (matches.size() == 1)
		return matches.first();
	error = matches.isEmpty() ? QString("no action '%1': give its text as in the menus (Save, Frame All) or its menu path (View/Lighting/View Lights/Key)").arg(given)
	                          : QString("several actions are '%1': give the menu path (File/Save)").arg(given);
	return nullptr;
}

void methodAction(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString error;
	QAction *action = findAction(ctrl, argText(call, "action"), error);
	if (!action)
	{
		failCall(ctrl, call, error);
		return;
	}
	if (!action->isEnabled())
	{
		failCall(ctrl, call, QString("'%1' is disabled%2").arg(plainText(action->text()), action->toolTip().isEmpty() ? QString() : ": " + action->toolTip()));
		return;
	}
	const CJsonValue &checked = call.getArgs().get("checked");
	if (checked.isBool() && !action->isCheckable())
	{
		failCall(ctrl, call, QString("'%1' is not an on/off entry").arg(plainText(action->text())));
		return;
	}
	TInputJob job(new SInputJob());
	QPointer<QAction> guarded(action);
	const bool hasChecked = checked.isBool();
	const bool wanted = checked.getBool(false);
	job->Steps.push_back([guarded, hasChecked, wanted](SInputJob &j) {
		if (!guarded)
		{
			j.Error = "the action went away";
			return false;
		}
		if (!guarded->isEnabled())
		{
			j.Error = "the action became disabled";
			return false;
		}
		if (hasChecked && guarded->isChecked() == wanted)
			return true;
		// as its menu entry or its toolbar button
		guarded->trigger();
		return true;
	});
	CEditorCtrl *c = &ctrl;
	job->Finish = [guarded, c](SInputJob &j) {
		j.Result = afterJson(*c, nullptr);
		if (guarded)
		{
			j.Result.set("action", windowJson(*c, plainText(guarded->text())));
			if (guarded->isCheckable())
				j.Result.set("checked", guarded->isChecked());
		}
	};
	startInput(ctrl, call, job);
}

void methodMenu(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QMenu *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
	if (!menu)
	{
		call.fail("no menu is open: a right click (ui.click button right) opens the menu of a control");
		return;
	}
	const QString item = argText(call, "item");
	QAction *found = nullptr;
	for (QAction *action : menu->actions())
	{
		if (!action->isSeparator() && action->isVisible() && plainText(action->text()) == item)
			found = action;
	}
	if (!found)
	{
		QStringList items;
		for (QAction *action : menu->actions())
		{
			if (!action->isSeparator() && action->isVisible())
				items << plainText(action->text());
		}
		failCall(ctrl, call, QString("the menu has no entry '%1'; its entries are: %2").arg(item, items.join(", ")));
		return;
	}
	if (!found->isEnabled())
	{
		failCall(ctrl, call, QString("'%1' is disabled%2").arg(item, found->toolTip().isEmpty() || found->toolTip() == plainText(found->text()) ? QString() : ": " + found->toolTip()));
		return;
	}
	TInputJob job(new SInputJob());
	QPointer<QMenu> guardedMenu(menu);
	QPointer<QAction> guarded(found);
	job->Steps.push_back([guardedMenu, guarded](SInputJob &j) {
		if (!guardedMenu || !guarded || !guardedMenu->isVisible())
		{
			j.Error = "the menu closed before its entry was clicked";
			return false;
		}
		const QRect rect = guardedMenu->actionGeometry(guarded);
		sendMouse(guardedMenu, QEvent::MouseMove, rect.center(), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
		sendClick(guardedMenu, rect.center(), Qt::LeftButton, Qt::NoModifier, false);
		return true;
	});
	CEditorCtrl *c = &ctrl;
	job->Finish = [c, item](SInputJob &j) {
		j.Result = afterJson(*c, nullptr);
		j.Result.set("chosen", toJson(item));
	};
	startInput(ctrl, call, job);
}

void methodRollout(CEditorCtrl &ctrl, CCtrlCall &call)
{
	const QString title = argText(call, "title");
	QString error;
	NLMTLUI::CRollout *rollout = findRollout(ctrl, call, title, error);
	if (!rollout)
	{
		failCall(ctrl, call, error);
		return;
	}
	const bool open = argBool(call, "open", true);
	// no input reaches the panel, and the state the panel keeps for the next start is the user's: this run only
	rolloutStackOf(ctrl, call)->setOpenUnsaved(rollout, open);
	if (rollout->isOpen() != open)
	{
		call.fail("the rollout did not open or close");
		return;
	}
	call.reply(CJsonValue::object().set("title", windowJson(ctrl, title)).set("open", rollout->isOpen()));
}

// ---------------------------------------------------------------------------------------------
// The Select Texture dialog

NLMTLUI::CTextureSelectDialog *textureDialog()
{
	for (QWidget *top : visibleTopLevels())
	{
		if (NLMTLUI::CTextureSelectDialog *dialog = qobject_cast<NLMTLUI::CTextureSelectDialog *>(top))
			return dialog;
	}
	return nullptr;
}

void methodTextureDialog(CEditorCtrl &ctrl, CCtrlCall &call)
{
	NLMTLUI::CTextureSelectDialog *dialog = textureDialog();
	if (!dialog)
	{
		call.fail("the Select Texture dialog is not open: a click on a map button opens it (ui.click param tTexture_1)");
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("title", windowJson(ctrl, dialog->windowTitle()));
	CJsonValue folders = CJsonValue::array();
	for (int row = 0; row < dialog->folderRowCount(); ++row)
	{
		CJsonValue f = CJsonValue::object();
		f.set("row", (sint32)row);
		f.set("text", windowJson(ctrl, dialog->folderText(row)));
		if (!dialog->folderGroup(row).isEmpty())
			f.set("group", windowJson(ctrl, dialog->folderGroup(row)));
		if (!dialog->folderMarks(row).isEmpty())
			f.set("marks", windowJson(ctrl, dialog->folderMarks(row)));
		if (dialog->isFolderRowHidden(row))
			f.set("hidden", true);
		if (row == dialog->browseRow())
			f.set("browse", true);
		folders.push(f);
	}
	r.set("groups", windowJson(ctrl, dialog->groups()));
	r.set("folders", folders);
	r.set("current_folder_row", (sint32)dialog->currentFolderRow());
	r.set("folder_filter", windowJson(ctrl, dialog->folderFilterEdit()->text()));
	r.set("notes", windowJson(ctrl, dialog->notes()));
	r.set("not_understood", (sint32)dialog->noteDetails().size());
	r.set("directory", windowJson(ctrl, relativeToGraphics(ctrl, dialog->currentDirectory())));
	r.set("filter", windowJson(ctrl, dialog->filterEdit()->text()));
	NLMTLUI::CTextureBrowser *browser = dialog->browser();
	NLMTLUI::CTextureListModel *model = browser->textureModel();
	QSortFilterProxyModel *proxy = browser->filterModel();
	CJsonValue files = CJsonValue::array();
	const int max = (int)argInt(call, "max", 500);
	for (int row = 0; row < proxy->rowCount() && row < max; ++row)
	{
		const QModelIndex source = proxy->mapToSource(proxy->index(row, 0));
		CJsonValue f = CJsonValue::object();
		f.set("name", windowJson(ctrl, source.data(Qt::DisplayRole).toString()));
		if (source.data(NLMTLUI::CTextureListModel::BrokenRole).toBool())
			f.set("broken", true);
		if (!source.data(NLMTLUI::CTextureListModel::LoadedRole).toBool())
			f.set("thumbnail", "not made yet");
		else if (!source.data(NLMTLUI::CTextureListModel::BrokenRole).toBool())
		{
			f.set("alpha", source.data(NLMTLUI::CTextureListModel::HasAlphaRole).toBool());
			f.set("color", source.data(NLMTLUI::CTextureListModel::HasColorRole).toBool());
		}
		files.push(f);
	}
	r.set("split_channels", dialog->splitChannels());
	r.set("files", files);
	r.set("file_count", (sint32)proxy->rowCount());
	r.set("listed", (sint32)model->rowCount());
	const QModelIndex current = browser->currentIndex();
	r.set("selected", current.isValid() ? windowJson(ctrl, current.data(Qt::DisplayRole).toString()) : CJsonValue());
	r.set("select_enabled", dialog->selectButton()->isEnabled());
	call.reply(r);
}

void methodTextureDialogDo(CEditorCtrl &ctrl, CCtrlCall &call)
{
	NLMTLUI::CTextureSelectDialog *dialog = textureDialog();
	if (!dialog)
	{
		call.fail("the Select Texture dialog is not open");
		return;
	}
	const QString action = argText(call, "action");
	QPointer<NLMTLUI::CTextureSelectDialog> guarded(dialog);
	TInputJob job(new SInputJob());
	if (action == "folder")
	{
		const int row = (int)argInt(call, "row", -1);
		QTreeWidget *list = dialog->folderList();
		if (row < 0 || row >= dialog->folderRowCount())
		{
			call.fail(NLMISC::toString("row is 0 to %d (ui.texture_dialog lists the folders)", dialog->folderRowCount() - 1));
			return;
		}
		if (dialog->isFolderRowHidden(row))
		{
			call.fail("the filter of the folders hides that row: clear it first (action folder_filter with an empty text)");
			return;
		}
		// its group opened and the row scrolled to, as a user opens and scrolls the list first
		QTreeWidgetItem *item = dialog->folderItem(row);
		if (item->parent())
			item->parent()->setExpanded(true);
		list->scrollToItem(item);
		job = clickJob(ctrl, list->viewport(), list->visualItemRect(item).center(), Qt::LeftButton, Qt::NoModifier, false);
	}
	else if (action == "folder_filter")
	{
		typeSteps(*job, dialog->folderFilterEdit(), argText(call, "text"), true, false);
	}
	else if (action == "refresh")
	{
		job = clickJob(ctrl, dialog->refreshButton(), dialog->refreshButton()->rect().center(), Qt::LeftButton, Qt::NoModifier, false);
	}
	else if (action == "file" || action == "open_file")
	{
		const QString name = argText(call, "file");
		NLMTLUI::CTextureBrowser *browser = dialog->browser();
		QSortFilterProxyModel *proxy = browser->filterModel();
		QModelIndex found;
		for (int row = 0; row < proxy->rowCount() && !found.isValid(); ++row)
		{
			const QModelIndex index = proxy->index(row, 0);
			if (index.data(Qt::DisplayRole).toString().compare(name, Qt::CaseInsensitive) == 0)
				found = index;
		}
		if (!found.isValid())
		{
			failCall(ctrl, call, QString("the grid shows no file '%1' (ui.texture_dialog lists them; a filter may hide it)").arg(name));
			return;
		}
		browser->scrollTo(found);
		job = clickJob(ctrl, browser->viewport(), browser->visualRect(found).center(), Qt::LeftButton, Qt::NoModifier, action == "open_file");
	}
	else if (action == "filter")
	{
		typeSteps(*job, dialog->filterEdit(), argText(call, "text"), true, false);
	}
	else if (action == "split_channels")
	{
		// a click on the switch when it is not as asked (without checked, a click)
		QCheckBox *box = dialog->splitChannelsCheck();
		if (argBool(call, "checked", !box->isChecked()) != box->isChecked())
			job = clickJob(ctrl, box, box->rect().center(), Qt::LeftButton, Qt::NoModifier, false);
	}
	else if (action == "accept" || action == "cancel")
	{
		QPushButton *button = action == "accept" ? dialog->selectButton() : dialog->cancelButton();
		if (!button->isEnabled())
		{
			call.fail("Select is disabled, as the dialog has no selected texture: select one (action file), or choose one with a double click (action open_file)");
			return;
		}
		job = clickJob(ctrl, button, button->rect().center(), Qt::LeftButton, Qt::NoModifier, false);
	}
	CEditorCtrl *c = &ctrl;
	job->Finish = [guarded, c, action](SInputJob &j) {
		CJsonValue r = afterJson(*c, nullptr);
		r.set("action", toJson(action));
		r.set("dialog_open", guarded && guarded->isVisible());
		if (guarded && guarded->isVisible())
		{
			const QModelIndex current = guarded->browser()->currentIndex();
			r.set("selected", current.isValid() ? windowJson(*c, current.data(Qt::DisplayRole).toString()) : CJsonValue());
			r.set("directory", windowJson(*c, relativeToGraphics(*c, guarded->currentDirectory())));
			r.set("split_channels", guarded->splitChannels());
		}
		j.Result = r;
	};
	startInput(ctrl, call, job);
}

// ---------------------------------------------------------------------------------------------
// The Colour Selector

NLMTLUI::CColorSelectorDialog *colorDialog()
{
	for (QWidget *top : visibleTopLevels())
	{
		if (NLMTLUI::CColorSelectorDialog *dialog = qobject_cast<NLMTLUI::CColorSelectorDialog *>(top))
			return dialog;
	}
	return nullptr;
}

CJsonValue colorDialogJson(CEditorCtrl &ctrl, NLMTLUI::CColorSelectorDialog *dialog)
{
	CJsonValue r = CJsonValue::object();
	r.set("title", windowJson(ctrl, dialog->windowTitle()));
	if (dialog->target())
		r.set("swatch", windowJson(ctrl, dialog->target()->label()));
	r.set("color", colourJson(dialog->color()));
	r.set("original", colourJson(dialog->originalColor()));
	CJsonValue channels = CJsonValue::object();
	static const char *const s_Channels[] = { "red", "green", "blue", "hue", "sat", "value" };
	for (int i = 0; i < 6; ++i)
		channels.set(s_Channels[i], (sint32)dialog->spinner(i)->intValue());
	r.set("channels", channels);
	return r;
}

void methodColorDialog(CEditorCtrl &ctrl, CCtrlCall &call)
{
	Q_UNUSED(ctrl);
	NLMTLUI::CColorSelectorDialog *dialog = colorDialog();
	if (!dialog)
	{
		call.fail("the Color Selector is not open: a click on a color swatch opens it (ui.click param cDiffuse)");
		return;
	}
	call.reply(colorDialogJson(ctrl, dialog));
}

void methodColorDialogDo(CEditorCtrl &ctrl, CCtrlCall &call)
{
	NLMTLUI::CColorSelectorDialog *dialog = colorDialog();
	if (!dialog)
	{
		call.fail("the Color Selector is not open");
		return;
	}
	const QString action = argText(call, "action");
	QPointer<NLMTLUI::CColorSelectorDialog> guarded(dialog);
	TInputJob job(new SInputJob());
	if (action == "rgb" || action == "hsv")
	{
		const CJsonValue &value = call.getArgs().get("value");
		if (value.size() != 3)
		{
			failCall(ctrl, call, action + " needs value, three numbers 0 to 255");
			return;
		}
		// typed into the three spinners, as a user types them
		const int first = action == "rgb" ? 0 : 3;
		for (int i = 0; i < 3; ++i)
			typeSteps(*job, dialog->spinner(first + i)->lineEdit(), QString::number((int)value.at(i).getInt(0)), true, true);
	}
	else if (action == "reset" || action == "close")
	{
		QPushButton *button = action == "reset" ? dialog->resetButton() : dialog->closeButton();
		job = clickJob(ctrl, button, button->rect().center(), Qt::LeftButton, Qt::NoModifier, false);
	}
	else
	{
		// the half of the two-part swatch with the colour the dialog opened with
		NLMTLUI::CColorCompare *compare = dialog->compare();
		job = clickJob(ctrl, compare, compare->originalRect().center(), Qt::LeftButton, Qt::NoModifier, false);
	}
	CEditorCtrl *c = &ctrl;
	job->Finish = [guarded, c](SInputJob &j) {
		CJsonValue r = afterJson(*c, nullptr);
		r.set("dialog_open", guarded && guarded->isVisible());
		if (guarded && guarded->isVisible())
			r.set("selector", colorDialogJson(*c, guarded));
		j.Result = r;
	};
	startInput(ctrl, call, job);
}

} // namespace

void registerUiMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	const uint looking = MethodReadOnly | MethodWithDialog;
	const uint input = MethodPrivileged | MethodWithDialog;
	const TStep pollInputStep = [c](CCtrlCall &call) { pollInput(*c, call); };
	const TStep cancelInputStep = [](CCtrlCall &call) { cancelInput(call); };

	addMethod(ctrl, "ui.tree",
	    "The widgets of the window (or of a dialog, or under one widget: root, an id or an object name) as a tree: id (the path to give back to the other ui "
	    "methods), class, object name, text or value, enabled, visible, tooltip, focus, rectangle in pixels of its window; the controls of the Material panel with "
	    "their parameter, script control id, caption and rollout; the rows of a list or a tree with their text, a row of the Scene panel with its node id and "
	    "for a primitive its index in the node, from 0, as scene.nodes gives it (the row's text counts from 1); the tabs of a tab bar and the one shown, counted from 0 (bottomTabs: "
	    "Materials, Messages, Console; editTabs: Material, Node; leftTabs: Scene, Lights); the last 40 lines of a text view and its count of lines (commandLogOutput: the Console tab, whose command line is commandLogInput). depth and max bound it; truncated says when they cut it.",
	    CSchema()
	        .str("root", "Where the tree starts: an id or an object name (the window by default).", false, 2048)
	        .integer("depth", "Levels under the root, 0 to 40 (4 by default).", 0, 40)
	        .integer("max", "The most widgets, 1 to 5000 (300 by default).", 1, 5000)
	        .boolean("visible_only", "Only the widgets shown (true, the default).")
	        .boolean("geometry", "With the rectangles (true, the default)."),
	    looking, [c](CCtrlCall &call) { methodTree(*c, call); });
	addMethod(ctrl, "ui.panel_controls",
	    "The controls of the Material panel, one per parameter: parameter, script control id, caption, rollout, value as the control shows it (spinners in shown "
	    "units: percent, degrees), enabled, whether it is shown (its rollout open), tooltip (the reason when it is disabled) and id; the preset buttons and "
	    "Convert; the rollouts with their state, the title of the panel, where the material is used and the text under it.",
	    CSchema().boolean("shown_only", "Only the controls shown now."), looking, [c](CCtrlCall &call) { methodPanelControls(*c, call); });
	addMethod(ctrl, "ui.grab",
	    "A picture of the window as the user sees it, the frame of the 3D view drawn into its place (the default), or of one widget or dialog (a panel by name: "
	    "scenePanel, materialsPanel, materialPanel, multiSubPanel, bottomPanel, startPage...). Picture pixels times scale are pixels of the window.",
	    imageArgs(targetArgs()), looking, [c](CCtrlCall &call) { methodGrab(*c, call); });
	addMethod(ctrl, "ui.sample", "The sample sphere of a material as the Materials grid draws it, at a size in pixels (the view's driver draws it; at most the view's size).",
	    imageArgs(materialArgs()).integer("size", "The side of the sample, 16 to 1024 (128 by default).", 16, 1024), looking,
	    [c](CCtrlCall &call) { methodSample(*c, call); });
	addMethod(ctrl, "ui.dialogs",
	    "The dialogs, menus and lists open over the window: id, class, title, kind (select_texture, color_selector, message_box with its text, menu with its "
	    "entries, popup, dialog), whether it takes the input (modal), and its buttons.",
	    CSchema(), looking, [c](CCtrlCall &call) { methodDialogs(*c, call); });
	addMethod(ctrl, "ui.click", "Clicks a widget as a user's mouse does, through Qt events on the editor's own widget (no input of the system): at its centre or at x, y of it, left, right "
	                            "(with its context menu) or middle, double, with ctrl, shift, alt. It is refused, with the reason, for a widget that is not shown (a closed rollout), disabled "
	                            "(its tooltip), behind a dialog that takes the input, or covered at the point; a widget of a scroll area is scrolled to first. The answer comes after the "
	                            "click was handled, or as soon as it opened a dialog or a menu (answer it next). Privileged: it reaches every control of the window, Save among them.",
	    targetArgs().choice("button", "left|right|middle", "The button (left by default).").boolean("double", "A double click.").boolean("ctrl", "With Ctrl held.").boolean("shift", "With Shift held.").boolean("alt", "With Alt held.").integer("x", "The point in the widget, from its left (its centre by default).", 0, 16384).integer("y", "The point in the widget, from its top.", 0, 16384), input, [c](CCtrlCall &call) { methodClick(*c, call); }, pollInputStep, cancelInputStep);
	addMethod(ctrl, "ui.type", "Types into a text field (a spinner's field, the filter of a dialog) as a user does: a click into it, Ctrl+A to replace the text (clear, the default), the "
	                           "characters, then Enter (submit, the default), which a spinner takes as its value. Privileged.",
	    targetArgs().str("text", "What to type (no control characters).", true, 1024).boolean("clear", "Replace the text (true).").boolean("submit", "Press Enter after (true)."), input, [c](CCtrlCall &call) { methodType(*c, call); }, pollInputStep, cancelInputStep);
	addMethod(ctrl, "ui.spinner_drag", "Drags a spinner from its up or down arrow by a number of pixels, as a user does (up raises the value, one step a pixel; fine ctrl a tenth, alt a hundredth): "
	                                   "one gesture, one undo step. Privileged.",
	    targetArgs().integer("pixels", "Pixels of the drag, up positive, -2000 to 2000.", -2000, 2000, true).choice("arrow", "up|down", "The arrow the drag starts on (up by default).").choice("fine", "none|ctrl|alt", "The modifier of a fine drag."), input, [c](CCtrlCall &call) { methodSpinnerDrag(*c, call); }, pollInputStep, cancelInputStep);
	addMethod(ctrl, "ui.choose", "Chooses an item of a drop-down list as a user does: a press on it opens its list, a click on the item chooses it (the shader type, a blend factor, the "
	                             "texture set...). Privileged.",
	    targetArgs().str("item", "The item by its text.", false, 256).integer("index", "The item by its index from 0.", 0, 1000), input, [c](CCtrlCall &call) { methodChoose(*c, call); }, pollInputStep, cancelInputStep);
	addMethod(ctrl, "ui.key", "Presses a key on a widget (the one with the focus in the dialog that takes the input, else in the window, by default), as the keyboard does: Z, Shift+Z, "
	                          "Ctrl+Z, Escape, Return, Tab, Up, F2... Privileged.",
	    targetArgs().str("key", "The key and its modifiers, as Qt names them (Ctrl+S).", true, 64).str("text", "The text the key gives, for a key of a character.", false, 8), input, [c](CCtrlCall &call) { methodKey(*c, call); }, pollInputStep, cancelInputStep);
	addMethod(ctrl, "ui.action", "Triggers an entry of the menus or of the toolbar as a click on it does (by its text, Save, Frame All, or its menu path, View/Lighting/Key Light; an entry "
	                             "whose text goes on after the one given, as Edit/Undo for Undo <the edit>, matches when it is the only one); checked sets an on/off entry. Refused with its "
	                             "tooltip when it is disabled. The answer comes when it was handled, or when it opened a dialog. Privileged.",
	    CSchema().str("action", "The entry: its text, or its menu path.", true, 256).boolean("checked", "For an on/off entry: the state wanted."), input, [c](CCtrlCall &call) { methodAction(*c, call); }, pollInputStep, cancelInputStep);
	addMethod(ctrl, "ui.menu", "Chooses an entry of the menu that is open (the context menu of a map button...), as a click on it. Privileged.", CSchema().str("item", "The entry by its text.", true, 256), input, [c](CCtrlCall &call) { methodMenu(*c, call); }, pollInputStep, cancelInputStep);
	addMethod(ctrl, "ui.rollout", "Opens or closes a rollout of the Material page, of the Node page or of the Lights tab (panel) for this run, without input to the window: the "
	                              "state the panel keeps for the next start stays the user's. The rollouts of the Lights tab: Lighting, Lightmaps, View Lights, Scene Lights, File "
	                              "Lights, and Lightmap Layers once a calculation has them; each has in ui.tree what its title bar says at its end (remark): the light that is the "
	                              "sun, the progress of the lightmaps, how many of its lights are on.",
	    CSchema().str("title", "The title of the rollout (NeL Textures...).", true, 128).boolean("open", "Open (true, the default) or closed.", false).choice("panel", "material|node|lights", "The Material page (the default), the Node page or the Lights tab."), 0,
	    [c](CCtrlCall &call) { methodRollout(*c, call); });
	addMethod(ctrl, "ui.texture_dialog",
	    "The Select Texture dialog that is open: its groups (the projects of the build workspace, the one that exports the model first; the texture search paths "
	    "of nel.cfg), its folders by row with their group, their marks (map, uncompressed, panoply, water, missing) and whether the filter of the folders hides "
	    "them (the row of the free browse entry marked), what it says about the folders (notes; the number of workspace entries not understood), the folder "
	    "shown, the filters, whether Split RGB and Alpha is on (split_channels), the files of the grid (broken ones marked; once a thumbnail is made, whether "
	    "the file has an alpha channel and color channels: a grey picture is read as an alpha texture without color), the selected file, and whether Select is "
	    "enabled.",
	    CSchema().integer("max", "The most files listed, 1 to 5000 (500 by default).", 1, 5000), looking, [c](CCtrlCall &call) { methodTextureDialog(*c, call); });
	addMethod(ctrl, "ui.texture_dialog_do", "Acts in the Select Texture dialog as a user does: folder (a click on a row of the folder list, its group opened), folder_filter (typed into the filter of "
	                                        "the folders), refresh (Refresh: the folders read again), file (a click on a file of the grid), open_file (a double click: "
	                                        "select and close), filter (typed into the filter of the file names), split_channels (a click on Split RGB and Alpha when it "
	                                        "is not as checked says; without checked, a click), accept (Select), cancel (Cancel). Privileged.",
	    CSchema().choice("action", "folder|folder_filter|refresh|file|open_file|filter|split_channels|accept|cancel", "What to do.", true).integer("row", "The row of the folder list, from 0 (ui.texture_dialog lists them).", 0, 10000).str("file", "The file of the grid by its name.", false, 256).str("text", "The filter.", false, 256).boolean("checked", "For split_channels: the color and the alpha side by side (true) or the textures with their alpha (false)."), input, [c](CCtrlCall &call) { methodTextureDialogDo(*c, call); }, pollInputStep, cancelInputStep);
	addMethod(ctrl, "ui.color_dialog",
	    "The Color Selector that is open: the swatch it edits, its color and the one it opened with ([r, g, b] 0 to 255), and the values of its six spinners.",
	    CSchema(), looking, [c](CCtrlCall &call) { methodColorDialog(*c, call); });
	addMethod(ctrl, "ui.color_dialog_do", "Acts in the Color Selector as a user does: rgb or hsv (the three values typed into its spinners; the material follows live), reset (Reset), original (a "
	                                      "click on the color it opened with), close (Close: the session is one undo step). Privileged.",
	    CSchema().choice("action", "rgb|hsv|reset|original|close", "What to do.", true).numbers("value", "Three values 0 to 255 for rgb and hsv.", 3, 3, 0, 255), input, [c](CCtrlCall &call) { methodColorDialogDo(*c, call); }, pollInputStep, cancelInputStep);
}

} // namespace NLMTLCTRL
