/**
 * \file scene_panel.h
 * \brief The Scene panel: the node tree of the open scene, its filters, the selection of nodes, the
 * show and hide switches of the view, and the drop of a material on a node.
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

#ifndef NL_MATERIAL_EDITOR_SCENE_PANEL_H
#define NL_MATERIAL_EDITOR_SCENE_PANEL_H

#include "ui/edit_interfaces.h"

#include <QTreeView>
#include <QWidget>

#include <functional>
#include <set>
#include <vector>

class CEditorSettings;
class CSceneTreeModel;
class QAction;
class QLabel;
class QLineEdit;
class QMenu;
class QMimeData;
class QStackedWidget;
class QToolButton;

/// The tree of the Scene panel: the drop of a material on a row, highlighted while the drag is over it.
class CSceneTreeView : public QTreeView
{
	Q_OBJECT

public:
	/// Whether a drag can drop on a row (its node and primitive); false with the reason, shown as a hint with the
	/// name of the material the drag carries.
	typedef std::function<bool(const QModelIndex &index, const QMimeData *data, QString &reason, QString &material)> TDropCheck;

	explicit CSceneTreeView(QWidget *parent = nullptr);
	void setDropCheck(const TDropCheck &check) { m_Check = check; }

signals:
	void dropped(const QModelIndex &index, const QMimeData *data);
	void dropHint(const QString &text);

protected:
	void dragEnterEvent(QDragEnterEvent *event) override;
	void dragMoveEvent(QDragMoveEvent *event) override;
	void dragLeaveEvent(QDragLeaveEvent *event) override;
	void dropEvent(QDropEvent *event) override;

private:
	/// The row under a point, and whether it takes the drag.
	bool check(const QPoint &pos, const QMimeData *data, QModelIndex &index);
	void endDrag();

	TDropCheck m_Check;
};

/**
 * The node hierarchy of the scene (CSceneTreeModel over IEditorScene): every node with the icon of its
 * kind, its material and whether the view shows it. A filter field (by name), the kinds shown (by
 * default bones and helpers with nothing under them that draws start folded under their parents) and
 * Meshes Only (the flat list of the nodes that draw). The selection of the tree is the selection of the
 * scene's nodes (nodesSelected; showSelection follows the scene's); the nodes that use the material
 * marked (the Materials panel's) are marked. A material dragged from the Materials panel onto a row is
 * dropped on its node or primitive (materialDropped), the row highlighted while the drag is over it, a
 * refusal said as a hint.
 */
class CScenePanel : public QWidget
{
	Q_OBJECT

public:
	/// Whether a material dragged onto a node (a primitive of it, -1: the node) can be dropped there; false
	/// with the reason.
	typedef std::function<bool(quint32 node, int primitive, const QMimeData *data, QString &reason)> TDropChecker;

	explicit CScenePanel(CEditorSettings *settings, QWidget *parent = nullptr);
	~CScenePanel() override;

	/// The scene shown and the materials of its model; null shows the hint of an empty window.
	void setScene(IEditorScene *scene, IMaterialList *materials);
	IEditorScene *scene() const;
	void setDropChecker(const TDropChecker &checker) { m_DropChecker = checker; }
	/// The switch at the top of the panel: what of the scene the view shows, the two entries of View > Show (the
	/// window's actions, which are the option).
	void setShowActions(QAction *exported, QAction *everything);
	QToolButton *showExportedButton() const { return m_ShowExported; }
	QToolButton *showEverythingButton() const { return m_ShowEverything; }
	/// Whether the view shows a node (the show and hide column).
	void setShownQuery(const std::function<bool(quint32)> &query);
	/// The actions of the context menu besides the panel's own (Assign to Selection, Remove Material,
	/// Frame Selection).
	void setContextActions(const QList<QAction *> &actions) { m_ContextActions = actions; }

	/// The rows of these nodes selected (their ancestors unfolded to show them, the first scrolled to);
	/// nodesSelected is not emitted for it.
	void showSelection(const std::vector<quint32> &nodes);
	/// The nodes of the rows selected now.
	std::vector<quint32> selectedNodes() const;
	/// The nodes that use this material are marked; 0 marks none.
	void setMarkedMaterial(TMaterialId id);
	/// The view showed or hid nodes.
	void refreshShown();
	/// Whether a node draws in the view as it is switched (CSceneTreeModel::setDrawsQuery), and that the switch changed.
	void setDrawsQuery(const std::function<bool(quint32)> &query);
	void refreshDraws();

	void setFilter(const QString &text);
	/// The kinds shown (CSceneTreeModel::TKindGroup bits); the settings keep them.
	void setKindMask(uint mask);
	uint kindMask() const;
	void setMeshesOnly(bool meshesOnly);
	bool meshesOnly() const;

	CSceneTreeView *view() const { return m_View; }
	CSceneTreeModel *model() const { return m_Model; }
	QLineEdit *filterEdit() const { return m_Filter; }
	QToolButton *kindsButton() const { return m_KindsButton; }
	QToolButton *meshesOnlyButton() const { return m_MeshesOnly; }
	QLabel *summaryLabel() const { return m_Summary; }
	/// The text shown instead of the tree without a scene.
	QLabel *emptyLabel() const { return m_Empty; }
	void setEmptyText(const QString &text);

	/// Unfolds every row, or folds the rows back to how they start.
	void expandAllRows();
	void resetExpansion();

signals:
	/// The user selected nodes in the tree (a primitive's row selects its node).
	void nodesSelected(const std::vector<quint32> &nodes);
	/// The user showed or hid nodes in the view.
	void shownChanged(const std::vector<quint32> &nodes, bool shown);
	/// A material of the Materials panel was dropped on a node (a primitive of it, -1: the node).
	void materialDropped(quint32 node, int primitive, quint64 material);
	/// What a drag over the tree would do, or why it cannot.
	void hint(const QString &text);

private:
	void onSelectionChanged();
	void onClicked(const QModelIndex &index);
	void onContextMenu(const QPoint &pos);
	/// After the rows were made again: the folding they start with, and what the user unfolded or folded.
	void applyExpansion();
	void updateSummary();
	void updateKindsMenu();

	CEditorSettings *m_Settings;
	CSceneTreeModel *m_Model;
	CSceneTreeView *m_View;
	QLineEdit *m_Filter;
	QToolButton *m_KindsButton;
	QToolButton *m_ShowExported;
	QToolButton *m_ShowEverything;
	QMenu *m_KindsMenu;
	QToolButton *m_MeshesOnly;
	QLabel *m_Summary;
	QLabel *m_Empty;
	QStackedWidget *m_Stack;
	TDropChecker m_DropChecker;
	QList<QAction *> m_ContextActions;
	/// The panel selects rows itself (no nodesSelected then).
	bool m_Updating = false;
	/// What the user unfolded and folded, by node, while the scene stays.
	std::set<quint32> m_UserExpanded;
	std::set<quint32> m_UserCollapsed;
	/// Unfold All: every row unfolded, also after the filters change.
	bool m_UnfoldAll = false;
};

#endif // NL_MATERIAL_EDITOR_SCENE_PANEL_H
