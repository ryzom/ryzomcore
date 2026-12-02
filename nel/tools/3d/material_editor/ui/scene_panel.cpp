/**
 * \file scene_panel.cpp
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

#include "ui/scene_panel.h"
#include "editor_settings.h"
#include "icons.h"
#include "ui/materials_panel.h"
#include "ui/scene_tree_model.h"

#include <QAction>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <set>

namespace {

QPoint eventPoint(const QDropEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->position().toPoint();
#else
	return event->pos();
#endif
}

} // namespace

// ---------------------------------------------------------------------------------------------
// CSceneTreeView

CSceneTreeView::CSceneTreeView(QWidget *parent)
    : QTreeView(parent)
{
	setAcceptDrops(true);
	setDropIndicatorShown(false);
	setDragDropMode(QAbstractItemView::DropOnly);
}

bool CSceneTreeView::check(const QPoint &pos, const QMimeData *data, QModelIndex &index)
{
	index = indexAt(pos);
	CSceneTreeModel *tree = qobject_cast<CSceneTreeModel *>(model());
	if (!tree)
		return false;
	if (!index.isValid())
	{
		tree->setDropTarget(QModelIndex());
		emit dropHint("Drop the material on a node of the scene");
		return false;
	}
	index = index.sibling(index.row(), CSceneTreeModel::ColumnName);
	tree->setDropTarget(index);
	QString reason, material;
	const bool allowed = m_Check && m_Check(index, data, reason, material);
	const QString name = index.data(Qt::DisplayRole).toString();
	if (allowed)
		emit dropHint(QString("Drop to assign '%1' to '%2'").arg(material, name));
	else
		emit dropHint(QString("'%1' cannot take '%2': %3").arg(name, material, reason));
	return allowed;
}

void CSceneTreeView::endDrag()
{
	if (CSceneTreeModel *tree = qobject_cast<CSceneTreeModel *>(model()))
		tree->setDropTarget(QModelIndex());
}

void CSceneTreeView::dragEnterEvent(QDragEnterEvent *event)
{
	// a material is followed over the whole tree (the rows say per point whether they take it); any other drag
	// (a file from the desktop) goes on to the window
	if (!event->mimeData() || !event->mimeData()->hasFormat(QString::fromLatin1(CMaterialsPanel::DragMimeType)))
	{
		event->ignore();
		return;
	}
	QModelIndex index;
	check(eventPoint(event), event->mimeData(), index);
	event->accept();
}

void CSceneTreeView::dragMoveEvent(QDragMoveEvent *event)
{
	QModelIndex index;
	if (check(eventPoint(event), event->mimeData(), index))
		event->acceptProposedAction();
	else
		event->ignore();
}

void CSceneTreeView::dragLeaveEvent(QDragLeaveEvent *event)
{
	endDrag();
	event->accept();
}

void CSceneTreeView::dropEvent(QDropEvent *event)
{
	QModelIndex index;
	const bool allowed = check(eventPoint(event), event->mimeData(), index);
	endDrag();
	if (!allowed)
	{
		event->ignore();
		return;
	}
	event->acceptProposedAction();
	emit dropped(index, event->mimeData());
}

// ---------------------------------------------------------------------------------------------
// CScenePanel

CScenePanel::CScenePanel(CEditorSettings *settings, QWidget *parent)
    : QWidget(parent)
    , m_Settings(settings)
{
	setObjectName("scenePanelContent");
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(2);

	// what of the scene the view shows (the actions come from the window, setShowActions)
	QHBoxLayout *show = new QHBoxLayout();
	show->setContentsMargins(4, 2, 4, 0);
	show->setSpacing(0);
	m_ShowExported = new QToolButton(this);
	m_ShowExported->setObjectName("sceneShowExported");
	m_ShowEverything = new QToolButton(this);
	m_ShowEverything->setObjectName("sceneShowEverything");
	for (QToolButton *button : { m_ShowExported, m_ShowEverything })
	{
		button->setToolButtonStyle(Qt::ToolButtonTextOnly);
		button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		show->addWidget(button, 1);
	}
	layout->addLayout(show);

	// the filters: the name, the kinds, the nodes that draw
	QHBoxLayout *filters = new QHBoxLayout();
	filters->setContentsMargins(4, 2, 4, 0);
	filters->setSpacing(3);
	m_Filter = new QLineEdit(this);
	m_Filter->setObjectName("sceneFilter");
	m_Filter->setPlaceholderText("Filter by name");
	m_Filter->setClearButtonEnabled(true);
	m_Filter->setToolTip("Shows the nodes whose name holds the text (any case), with the nodes above them");
	m_KindsButton = new QToolButton(this);
	m_KindsButton->setObjectName("sceneKinds");
	m_KindsButton->setIcon(Icons::kindFilter());
	m_KindsButton->setText("Kinds");
	m_KindsButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_KindsButton->setPopupMode(QToolButton::InstantPopup);
	m_KindsButton->setAutoRaise(true);
	m_KindsMenu = new QMenu(m_KindsButton);
	m_KindsMenu->setObjectName("sceneKindsMenu");
	for (int g = 0; g < CSceneTreeModel::KindGroupCount; ++g)
	{
		QAction *action = m_KindsMenu->addAction(CSceneTreeModel::groupLabel((CSceneTreeModel::TKindGroup)g));
		action->setCheckable(true);
		action->setData(g);
		connect(action, &QAction::triggered, this, [this, g](bool on) {
			const uint mask = on ? (kindMask() | (1u << g)) : (kindMask() & ~(1u << g));
			setKindMask(mask);
		});
	}
	m_KindsMenu->addSeparator();
	connect(m_KindsMenu->addAction("Show All Kinds"), &QAction::triggered, this, [this]() { setKindMask(CSceneTreeModel::AllKinds); });
	m_KindsButton->setMenu(m_KindsMenu);
	m_MeshesOnly = new QToolButton(this);
	m_MeshesOnly->setObjectName("sceneMeshesOnly");
	m_MeshesOnly->setIcon(Icons::sceneKind(NLMTLDOC::SceneNodeMesh));
	m_MeshesOnly->setText("Meshes Only");
	m_MeshesOnly->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_MeshesOnly->setCheckable(true);
	m_MeshesOnly->setAutoRaise(true);
	m_MeshesOnly->setToolTip("Only the nodes that draw something, as a flat list in the order of the file");
	filters->addWidget(m_Filter, 1);
	filters->addWidget(m_KindsButton);
	filters->addWidget(m_MeshesOnly);
	layout->addLayout(filters);

	m_Model = new CSceneTreeModel(this);
	m_View = new CSceneTreeView(this);
	m_View->setObjectName("sceneTree");
	m_View->setModel(m_Model);
	m_View->setUniformRowHeights(true);
	m_View->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_View->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_View->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_View->setFrameShape(QFrame::NoFrame);
	m_View->setIndentation(14);
	m_View->setAllColumnsShowFocus(true);
	m_View->setContextMenuPolicy(Qt::CustomContextMenu);
	m_View->setIconSize(QSize(16, 16));
	QHeaderView *header = m_View->header();
	header->setStretchLastSection(false);
	header->setSectionResizeMode(CSceneTreeModel::ColumnName, QHeaderView::Stretch);
	header->setSectionResizeMode(CSceneTreeModel::ColumnMaterial, QHeaderView::Interactive);
	header->setSectionResizeMode(CSceneTreeModel::ColumnShown, QHeaderView::Fixed);
	// the names of the nodes are the longer ones: the material column starts narrow
	header->resizeSection(CSceneTreeModel::ColumnMaterial, 96);
	header->resizeSection(CSceneTreeModel::ColumnShown, 24);
	header->setMinimumSectionSize(20);
	m_Empty = new QLabel(this);
	m_Empty->setObjectName("sceneEmpty");
	m_Empty->setWordWrap(true);
	m_Empty->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	m_Empty->setMargin(8);
	m_Empty->setForegroundRole(QPalette::PlaceholderText);
	m_Empty->setText("No scene is open. File > Open opens a .max file or a model; its nodes are listed here.");
	m_Stack = new QStackedWidget(this);
	m_Stack->addWidget(m_View);
	m_Stack->addWidget(m_Empty);
	m_Stack->setCurrentWidget(m_Empty);
	layout->addWidget(m_Stack, 1);
	m_Summary = new QLabel(this);
	m_Summary->setObjectName("sceneSummary");
	m_Summary->setForegroundRole(QPalette::PlaceholderText);
	m_Summary->setContentsMargins(4, 0, 4, 2);
	layout->addWidget(m_Summary);

	connect(m_Filter, &QLineEdit::textChanged, this, &CScenePanel::setFilter);
	connect(m_MeshesOnly, &QToolButton::toggled, this, &CScenePanel::setMeshesOnly);
	connect(m_Model, &QAbstractItemModel::modelReset, this, [this]() {
		applyExpansion();
		updateSummary();
	});
	// a node renamed into the name filter or out of it: the selection of the scene is shown on the rows made again
	connect(m_Model, &CSceneTreeModel::refiltered, this, [this]() {
		if (scene())
			showSelection(scene()->selectedNodes());
	});
	connect(m_View->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() { onSelectionChanged(); });
	connect(m_View, &QTreeView::clicked, this, &CScenePanel::onClicked);
	connect(m_View, &QWidget::customContextMenuRequested, this, &CScenePanel::onContextMenu);
	connect(m_View, &QTreeView::expanded, this, [this](const QModelIndex &index) {
		if (m_Updating)
			return;
		m_UserExpanded.insert(m_Model->nodeAt(index));
		m_UserCollapsed.erase(m_Model->nodeAt(index));
	});
	connect(m_View, &QTreeView::collapsed, this, [this](const QModelIndex &index) {
		if (m_Updating)
			return;
		m_UserCollapsed.insert(m_Model->nodeAt(index));
		m_UserExpanded.erase(m_Model->nodeAt(index));
	});
	connect(m_View, &CSceneTreeView::dropHint, this, &CScenePanel::hint);
	m_View->setDropCheck([this](const QModelIndex &index, const QMimeData *data, QString &reason, QString &material) {
		// the name of the material the drag carries, for the hint
		TMaterialId id = 0;
		SMaterialEntry entry;
		if (CMaterialsPanel::materialOfDrag(data, m_Model->materials(), id) && m_Model->materials()->entry(id, entry))
			material = entry.Name.isEmpty() ? QString("(no name)") : entry.Name;
		if (!m_DropChecker)
		{
			reason = "No scene is open.";
			return false;
		}
		return m_DropChecker(m_Model->nodeAt(index), m_Model->primitiveAt(index), data, reason);
	});
	connect(m_View, &CSceneTreeView::dropped, this, [this](const QModelIndex &index, const QMimeData *data) {
		// the material of the Materials panel the drag carries
		TMaterialId material = 0;
		if (CMaterialsPanel::materialOfDrag(data, m_Model->materials(), material))
			emit materialDropped(m_Model->nodeAt(index), m_Model->primitiveAt(index), material);
	});

	// the kinds and Meshes Only as they were left
	const uint kinds = m_Settings ? m_Settings->sceneKinds() : CSceneTreeModel::AllKinds;
	m_Model->setKindMask(kinds);
	m_MeshesOnly->setChecked(m_Settings && m_Settings->sceneMeshesOnly());
	updateKindsMenu();
	updateSummary();
}

CScenePanel::~CScenePanel()
{
}

void CScenePanel::setScene(IEditorScene *scene, IMaterialList *materials)
{
	m_UserExpanded.clear();
	m_UserCollapsed.clear();
	m_UnfoldAll = false;
	m_Updating = true;
	m_Model->setScene(scene, materials);
	m_Updating = false;
	m_Stack->setCurrentWidget(scene ? (QWidget *)m_View : (QWidget *)m_Empty);
	updateSummary();
}

IEditorScene *CScenePanel::scene() const
{
	return m_Model->scene();
}

void CScenePanel::setEmptyText(const QString &text)
{
	m_Empty->setText(text);
}

void CScenePanel::setShownQuery(const std::function<bool(quint32)> &query)
{
	m_Model->setShownQuery(query);
}

void CScenePanel::setFilter(const QString &text)
{
	if (m_Filter->text() != text)
		m_Filter->setText(text);
	const std::vector<quint32> selected = scene() ? scene()->selectedNodes() : std::vector<quint32>();
	m_Updating = true;
	m_Model->setFilter(text);
	m_Updating = false;
	showSelection(selected);
}

void CScenePanel::setKindMask(uint mask)
{
	const std::vector<quint32> selected = scene() ? scene()->selectedNodes() : std::vector<quint32>();
	m_Updating = true;
	m_Model->setKindMask(mask);
	m_Updating = false;
	if (m_Settings)
		m_Settings->setSceneKinds(m_Model->kindMask());
	updateKindsMenu();
	showSelection(selected);
}

uint CScenePanel::kindMask() const
{
	return m_Model->kindMask();
}

void CScenePanel::setMeshesOnly(bool meshesOnly)
{
	if (m_MeshesOnly->isChecked() != meshesOnly)
		m_MeshesOnly->setChecked(meshesOnly);
	const std::vector<quint32> selected = scene() ? scene()->selectedNodes() : std::vector<quint32>();
	m_Updating = true;
	m_Model->setMeshesOnly(meshesOnly);
	m_Updating = false;
	if (m_Settings)
		m_Settings->setSceneMeshesOnly(meshesOnly);
	showSelection(selected);
}

bool CScenePanel::meshesOnly() const
{
	return m_Model->meshesOnly();
}

void CScenePanel::updateKindsMenu()
{
	const uint mask = m_Model->kindMask();
	int hidden = 0;
	for (QAction *action : m_KindsMenu->actions())
	{
		if (!action->isCheckable())
			continue;
		const bool on = (mask & (1u << action->data().toInt())) != 0;
		action->setChecked(on);
		hidden += on ? 0 : 1;
	}
	m_KindsButton->setText(hidden ? QString("Kinds (%1 hidden)").arg(hidden) : QString("Kinds"));
	m_KindsButton->setToolTip(hidden ? QString("The kinds of nodes shown: %1 kinds are left out (their children are shown under the node above them)").arg(hidden)
	                                 : QString("The kinds of nodes shown: all of them"));
}

void CScenePanel::updateSummary()
{
	IEditorScene *scene = m_Model->scene();
	if (!scene)
	{
		m_Summary->clear();
		m_Summary->hide();
		return;
	}
	const int nodes = m_Model->nodeCount();
	const size_t selected = scene->selectedNodes().size();
	QString text = QString("%1 nodes").arg(nodes);
	if (!m_Model->filter().isEmpty() || m_Model->kindMask() != CSceneTreeModel::AllKinds || m_Model->meshesOnly())
		text += QString(", %1 rows shown by the filters").arg(m_Model->rowsShown());
	if (selected)
		text += QString(", %1 selected").arg(selected);
	m_Summary->setText(text);
	m_Summary->show();
}

void CScenePanel::applyExpansion()
{
	// every row unfolded, then the bones and helpers with nothing under them that draws folded, and what the
	// user unfolded or folded while the scene stays
	m_Updating = true;
	m_View->setUpdatesEnabled(false);
	m_View->expandAll();
	if (m_UnfoldAll)
	{
		m_View->setUpdatesEnabled(true);
		m_Updating = false;
		return;
	}
	std::vector<QModelIndex> stack;
	for (int row = 0; row < m_Model->rowCount(); ++row)
		stack.push_back(m_Model->index(row, 0));
	while (!stack.empty())
	{
		const QModelIndex index = stack.back();
		stack.pop_back();
		const int children = m_Model->rowCount(index);
		if (!children)
			continue;
		const quint32 node = m_Model->nodeAt(index);
		const bool collapsed = m_UserCollapsed.count(node) || (m_Model->startsCollapsed(index) && !m_UserExpanded.count(node) && m_Model->filter().isEmpty());
		if (collapsed)
		{
			m_View->collapse(index);
			continue;
		}
		for (int row = 0; row < children; ++row)
			stack.push_back(m_Model->index(row, 0, index));
	}
	m_View->setUpdatesEnabled(true);
	m_Updating = false;
}

void CScenePanel::expandAllRows()
{
	m_UserCollapsed.clear();
	m_UnfoldAll = true;
	applyExpansion();
}

void CScenePanel::resetExpansion()
{
	m_UserExpanded.clear();
	m_UserCollapsed.clear();
	m_UnfoldAll = false;
	applyExpansion();
}

void CScenePanel::showSelection(const std::vector<quint32> &nodes)
{
	m_Updating = true;
	QItemSelection selection;
	QModelIndex first;
	for (quint32 node : nodes)
	{
		const QModelIndex index = m_Model->indexOfNode(node);
		if (!index.isValid())
			continue;
		if (!first.isValid())
			first = index;
		selection.select(index, index.sibling(index.row(), CSceneTreeModel::ColumnCount - 1));
		// the folded rows above it unfold
		for (QModelIndex parent = index.parent(); parent.isValid(); parent = parent.parent())
		{
			if (!m_View->isExpanded(parent))
				m_View->expand(parent);
		}
	}
	m_View->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	if (first.isValid())
	{
		m_View->selectionModel()->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
		m_View->scrollTo(first);
	}
	m_Updating = false;
	updateSummary();
}

std::vector<quint32> CScenePanel::selectedNodes() const
{
	std::vector<quint32> nodes;
	std::set<quint32> seen;
	for (const QModelIndex &index : m_View->selectionModel()->selectedRows(CSceneTreeModel::ColumnName))
	{
		const quint32 node = m_Model->nodeAt(index);
		if (node != 0 && seen.insert(node).second)
			nodes.push_back(node);
	}
	return nodes;
}

void CScenePanel::onSelectionChanged()
{
	if (m_Updating)
		return;
	updateSummary();
	emit nodesSelected(selectedNodes());
}

void CScenePanel::setMarkedMaterial(TMaterialId id)
{
	m_Model->setMarkedMaterial(id);
}

void CScenePanel::setShowActions(QAction *exported, QAction *everything)
{
	m_ShowExported->setDefaultAction(exported);
	m_ShowEverything->setDefaultAction(everything);
}

void CScenePanel::refreshShown()
{
	m_Model->refreshShown();
}

void CScenePanel::setDrawsQuery(const std::function<bool(quint32)> &query)
{
	m_Model->setDrawsQuery(query);
}

void CScenePanel::refreshDraws()
{
	m_Model->refreshDraws();
	updateSummary();
}

void CScenePanel::onClicked(const QModelIndex &index)
{
	// the eye of a node that draws switches it in the view
	if (!index.isValid() || index.column() != CSceneTreeModel::ColumnShown || !index.data(CSceneTreeModel::DrawsRole).toBool()
	    || index.data(CSceneTreeModel::PrimitiveRole).toInt() >= 0)
		return;
	const bool shown = index.data(CSceneTreeModel::ShownRole).toBool();
	emit shownChanged(std::vector<quint32>(1, m_Model->nodeAt(index)), !shown);
}

void CScenePanel::onContextMenu(const QPoint &pos)
{
	if (!scene())
		return;
	QMenu menu(this);
	menu.setObjectName("sceneContextMenu");
	for (QAction *action : m_ContextActions)
	{
		if (action)
			menu.addAction(action);
		else
			menu.addSeparator();
	}
	const std::vector<quint32> selected = selectedNodes();
	menu.addSeparator();
	QAction *hide = menu.addAction("&Hide Selected in the View");
	hide->setEnabled(!selected.empty());
	connect(hide, &QAction::triggered, this, [this, selected]() { emit shownChanged(selected, false); });
	QAction *show = menu.addAction("&Show Selected in the View");
	show->setEnabled(!selected.empty());
	connect(show, &QAction::triggered, this, [this, selected]() { emit shownChanged(selected, true); });
	QAction *showAll = menu.addAction("Show &All in the View");
	connect(showAll, &QAction::triggered, this, [this]() { emit shownChanged(scene()->nodeIds(), true); });
	menu.addSeparator();
	connect(menu.addAction("&Unfold All"), &QAction::triggered, this, &CScenePanel::expandAllRows);
	connect(menu.addAction("&Fold Bones and Helpers"), &QAction::triggered, this, &CScenePanel::resetExpansion);
	menu.exec(m_View->viewport()->mapToGlobal(pos));
}
