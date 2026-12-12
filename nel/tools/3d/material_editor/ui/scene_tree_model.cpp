/**
 * \file scene_tree_model.cpp
 * \brief The node tree of the open scene for the Scene panel.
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

#include "ui/scene_tree_model.h"
#include "icons.h"

#include <QFont>
#include <QGuiApplication>
#include <QPalette>

#include <functional>

const uint CSceneTreeModel::AllKinds = (1u << KindGroupCount) - 1;

namespace {

/// The tooltip of the place of the eye of a node the view draws nothing for now: a PACS primitive the export does not
/// write says why; a node whose categories of the view filter are unchecked names them and where the checks are; else
/// the node has nothing the view draws.
QString notDrawnToolTip(const IEditorScene *scene, const NLMTLDOC::SSceneNode &node)
{
	if (!node.HelperProblem.isEmpty())
		return node.HelperProblem;
	const uint32 categories = scene ? scene->nodeShowCategories(node.Id) : 0;
	QStringList names;
	for (int i = 0; i < ShowCategoryCount; ++i)
	{
		if (categories & showBit((TShowCategory)i))
			names << QString::fromLatin1(showCategoryText((TShowCategory)i)).remove('&');
	}
	if (names.isEmpty())
		return QString("This node draws nothing in the view.");
	return QString("Not shown: %1 %2 unchecked under Show, in the toolbar or in View > Show.").arg(names.join(" and "), names.size() == 1 ? QString("is") : QString("are"));
}

} // namespace

CSceneTreeModel::TKindGroup CSceneTreeModel::groupOf(NLMTLDOC::TSceneNodeKind kind)
{
	switch (kind)
	{
	case NLMTLDOC::SceneNodeMesh:
	case NLMTLDOC::SceneNodePatch:
		return GroupGeometry;
	case NLMTLDOC::SceneNodeShape:
		return GroupShapes;
	case NLMTLDOC::SceneNodeLight:
		return GroupLights;
	case NLMTLDOC::SceneNodeCamera:
		return GroupCameras;
	case NLMTLDOC::SceneNodeHelper:
		return GroupHelpers;
	case NLMTLDOC::SceneNodeBone:
		return GroupBones;
	case NLMTLDOC::SceneNodeParticles:
		return GroupParticles;
	case NLMTLDOC::SceneNodeTarget:
		return GroupTargets;
	case NLMTLDOC::SceneNodeXRef:
		return GroupXRefs;
	case NLMTLDOC::SceneNodeNelObject:
		return GroupNelObjects;
	default:
		return GroupOther;
	}
}

QString CSceneTreeModel::groupLabel(TKindGroup group)
{
	switch (group)
	{
	case GroupGeometry: return "Meshes and patches";
	case GroupShapes: return "Shapes (splines, text)";
	case GroupLights: return "Lights";
	case GroupCameras: return "Cameras";
	case GroupHelpers: return "Helpers";
	case GroupBones: return "Bones";
	case GroupParticles: return "Particle systems";
	case GroupTargets: return "Targets";
	case GroupXRefs: return "XRefs";
	case GroupNelObjects: return "NeL objects";
	default: return "Other nodes";
	}
}

QString CSceneTreeModel::kindLabel(NLMTLDOC::TSceneNodeKind kind)
{
	switch (kind)
	{
	case NLMTLDOC::SceneNodeMesh: return "Mesh";
	case NLMTLDOC::SceneNodePatch: return "NeL patch";
	case NLMTLDOC::SceneNodeShape: return "Shape";
	case NLMTLDOC::SceneNodeLight: return "Light";
	case NLMTLDOC::SceneNodeCamera: return "Camera";
	case NLMTLDOC::SceneNodeHelper: return "Helper";
	case NLMTLDOC::SceneNodeBone: return "Bone";
	case NLMTLDOC::SceneNodeParticles: return "Particle system";
	case NLMTLDOC::SceneNodeTarget: return "Target";
	case NLMTLDOC::SceneNodeXRef: return "XRef";
	case NLMTLDOC::SceneNodeNelObject: return "NeL object";
	case NLMTLDOC::SceneNodePlain: return "Node";
	default: return "Other";
	}
}

CSceneTreeModel::CSceneTreeModel(QObject *parent)
    : QAbstractItemModel(parent)
{
}

void CSceneTreeModel::setScene(IEditorScene *scene, IMaterialList *materials)
{
	if (m_Scene)
		disconnect(m_Scene, nullptr, this, nullptr);
	if (m_Materials)
		disconnect(m_Materials, nullptr, this, nullptr);
	m_Scene = scene;
	m_Materials = materials;
	m_MarkedMaterial = 0;
	// the problems of the view were of the scene before
	m_ViewProblems.clear();
	m_Marked.clear();
	if (scene)
	{
		connect(scene, &IEditorScene::treeChanged, this, &CSceneTreeModel::rebuild);
		// the material column of the nodes that changed, and the marks
		connect(scene, &IEditorScene::assignmentChanged, this, [this]() {
			const TMaterialId marked = m_MarkedMaterial;
			m_MarkedMaterial = 0;
			m_Marked.clear();
			setMarkedMaterial(marked);
			refreshAll(QVector<int>());
		});
		// what the export makes of a node, read again after its properties changed
		connect(scene, &IEditorScene::nodesChanged, this, [this]() { refreshAll(QVector<int>()); });
		// the mark of a node whose NeL properties have unsaved edits
		connect(scene, &IEditorScene::nodePropsChanged, this, [this]() { refreshAll(QVector<int>()); });
		// a renamed node: its name and its mark, and those of the nodes whose properties followed it; with the name filter
		// set, the rows themselves, as the node may match the filter now, or no longer
		connect(scene, &IEditorScene::nodeRenamed, this, [this]() {
			if (m_Filter.isEmpty())
			{
				refreshAll(QVector<int>());
				return;
			}
			rebuild();
			emit refiltered();
		});
		connect(scene, &QObject::destroyed, this, [this]() { rebuild(); });
	}
	if (materials)
	{
		// a renamed material
		connect(materials, &IMaterialList::listChanged, this, [this]() { refreshAll(QVector<int>()); });
	}
	rebuild();
}

void CSceneTreeModel::refreshAll(const QVector<int> &roles)
{
	if (!m_Top.isEmpty())
		emit dataChanged(index(0, 0), index(m_Top.size() - 1, ColumnCount - 1), roles);
	for (int i = 0; i < m_Items.size(); ++i)
	{
		if (m_Items[i].Children.isEmpty())
			continue;
		const QModelIndex parent = createIndex(m_Items[i].Row, 0, (quintptr)i);
		emit dataChanged(index(0, 0, parent), index(m_Items[i].Children.size() - 1, ColumnCount - 1, parent), roles);
	}
}

void CSceneTreeModel::setFilter(const QString &text)
{
	if (text == m_Filter)
		return;
	m_Filter = text;
	rebuild();
}

void CSceneTreeModel::setKindMask(uint mask)
{
	mask &= AllKinds;
	if (mask == m_KindMask)
		return;
	m_KindMask = mask;
	rebuild();
}

void CSceneTreeModel::setMeshesOnly(bool meshesOnly)
{
	if (meshesOnly == m_MeshesOnly)
		return;
	m_MeshesOnly = meshesOnly;
	rebuild();
}

bool CSceneTreeModel::kindShown(const NLMTLDOC::SSceneNode &node) const
{
	return (m_KindMask & (1u << groupOf(node.Kind))) != 0;
}

bool CSceneTreeModel::matches(const NLMTLDOC::SSceneNode &node) const
{
	return m_Filter.isEmpty() || node.Name.contains(m_Filter, Qt::CaseInsensitive);
}

int CSceneTreeModel::addItem(quint32 node, int primitive, int parent, bool context)
{
	SItem item;
	item.Node = node;
	item.Primitive = primitive;
	item.Parent = parent;
	item.Context = context;
	const int at = m_Items.size();
	if (parent >= 0)
	{
		item.Row = m_Items[parent].Children.size();
		m_Items[parent].Children.append(at);
	}
	else
	{
		item.Row = m_Top.size();
		m_Top.append(at);
	}
	m_Items.append(item);
	if (primitive < 0)
		m_ItemOfNode.insert(node, at);
	return at;
}

void CSceneTreeModel::addPrimitives(int item)
{
	// an import's node with several primitives: one row each, the material is per primitive
	const NLMTLDOC::SSceneNode *n = m_Scene->node(m_Items[item].Node);
	if (!n || n->Primitives.size() < 2)
		return;
	for (size_t k = 0; k < n->Primitives.size(); ++k)
		addItem(n->Id, (int)k, item, false);
}

void CSceneTreeModel::rebuild()
{
	beginResetModel();
	m_Items.clear();
	m_Top.clear();
	m_ItemOfNode.clear();
	m_DropItem = -1;
	m_NodeCount = 0;
	if (m_Scene)
	{
		const std::vector<quint32> ids = m_Scene->nodeIds();
		m_NodeCount = (int)ids.size();
		m_Items.reserve(m_NodeCount);
		if (m_MeshesOnly)
		{
			// the nodes that draw, flat, in the order of the file
			for (quint32 id : ids)
			{
				const NLMTLDOC::SSceneNode *n = m_Scene->node(id);
				if (!n || !draws(*n) || !kindShown(*n) || !matches(*n))
					continue;
				addPrimitives(addItem(id, -1, -1, false));
			}
		}
		else
		{
			// which nodes stay: those of a kind shown whose name matches, and their ancestors
			QHash<quint32, char> keep;
			keep.reserve(m_NodeCount);
			std::function<bool(quint32)> visit = [&](quint32 id) -> bool {
				const NLMTLDOC::SSceneNode *n = m_Scene->node(id);
				if (!n)
					return false;
				bool below = false;
				for (quint32 child : n->Children)
					below = visit(child) || below;
				const bool self = kindShown(*n) && matches(*n);
				keep.insert(id, self ? 1 : (below ? 2 : 0));
				return self || below;
			};
			const std::vector<quint32> top = m_Scene->topLevel();
			for (quint32 id : top)
				visit(id);
			// a node of a kind hidden lifts its children to the nearest node shown
			std::function<void(quint32, int)> build = [&](quint32 id, int parent) {
				const char kept = keep.value(id, 0);
				if (!kept)
					return;
				const NLMTLDOC::SSceneNode *n = m_Scene->node(id);
				int item = parent;
				if (kindShown(*n))
				{
					item = addItem(id, -1, parent, kept == 2);
					addPrimitives(item);
				}
				for (quint32 child : n->Children)
					build(child, item);
			};
			for (quint32 id : top)
				build(id, -1);
		}
		// what draws below each row: the children come after their parent
		for (int i = m_Items.size() - 1; i >= 0; --i)
		{
			const SItem &item = m_Items[i];
			const NLMTLDOC::SSceneNode *n = m_Scene->node(item.Node);
			const bool nodeDraws = item.Primitive < 0 && n && draws(*n);
			if ((nodeDraws || item.DrawsBelow) && item.Parent >= 0)
				m_Items[item.Parent].DrawsBelow = true;
		}
	}
	endResetModel();
}

void CSceneTreeModel::setViewProblems(const std::map<quint32, QString> &problems)
{
	if (problems == m_ViewProblems)
		return;
	m_ViewProblems = problems;
	refreshAll(QVector<int>() << Qt::DecorationRole << Qt::ToolTipRole);
}

void CSceneTreeModel::setMarkedMaterial(TMaterialId id)
{
	if (id == m_MarkedMaterial && (id == 0 || !m_Marked.empty()))
		return;
	m_MarkedMaterial = id;
	m_Marked.clear();
	if (id != 0 && m_Materials)
	{
		// the material, and every Multi/Sub-Object that holds it (nested ones too)
		m_Marked.insert(id);
		const QVector<TMaterialId> all = m_Materials->allMaterials();
		bool grown = true;
		while (grown)
		{
			grown = false;
			for (TMaterialId candidate : all)
			{
				if (m_Marked.count(candidate))
					continue;
				for (const SSubMaterialSlot &slot : m_Materials->subMaterials(candidate))
				{
					if (slot.Material != 0 && m_Marked.count(slot.Material))
					{
						m_Marked.insert(candidate);
						grown = true;
						break;
					}
				}
			}
		}
	}
	// every row may change its mark
	refreshAll(QVector<int>() << Qt::FontRole << Qt::BackgroundRole << MarkedRole);
}

void CSceneTreeModel::refreshShown()
{
	refreshAll(QVector<int>() << Qt::DecorationRole << Qt::ForegroundRole << Qt::ToolTipRole << ShownRole);
}

void CSceneTreeModel::setDropTarget(const QModelIndex &target)
{
	const int item = target.isValid() ? (int)target.internalId() : -1;
	if (item == m_DropItem)
		return;
	const int previous = m_DropItem;
	m_DropItem = item;
	for (int changed : { previous, item })
	{
		if (changed < 0 || changed >= m_Items.size())
			continue;
		const QModelIndex first = createIndex(m_Items[changed].Row, 0, (quintptr)changed);
		emit dataChanged(first, first.sibling(first.row(), ColumnCount - 1), QVector<int>() << Qt::BackgroundRole);
	}
}

QModelIndex CSceneTreeModel::indexOfNode(quint32 node) const
{
	const QHash<quint32, int>::const_iterator it = m_ItemOfNode.constFind(node);
	if (it == m_ItemOfNode.constEnd())
		return QModelIndex();
	return createIndex(m_Items[it.value()].Row, 0, (quintptr)it.value());
}

quint32 CSceneTreeModel::nodeAt(const QModelIndex &index) const
{
	return index.isValid() && (int)index.internalId() < m_Items.size() ? m_Items[(int)index.internalId()].Node : 0;
}

int CSceneTreeModel::primitiveAt(const QModelIndex &index) const
{
	return index.isValid() && (int)index.internalId() < m_Items.size() ? m_Items[(int)index.internalId()].Primitive : -1;
}

bool CSceneTreeModel::startsCollapsed(const QModelIndex &index) const
{
	if (!index.isValid() || !m_Scene)
		return false;
	const SItem &item = m_Items[(int)index.internalId()];
	const NLMTLDOC::SSceneNode *n = m_Scene->node(item.Node);
	if (!n || item.Primitive >= 0 || item.Children.isEmpty())
		return false;
	return (n->Kind == NLMTLDOC::SceneNodeBone || n->Kind == NLMTLDOC::SceneNodeHelper) && !item.DrawsBelow;
}

QModelIndex CSceneTreeModel::index(int row, int column, const QModelIndex &parent) const
{
	if (row < 0 || column < 0 || column >= ColumnCount)
		return QModelIndex();
	if (!parent.isValid())
		return row < m_Top.size() ? createIndex(row, column, (quintptr)m_Top[row]) : QModelIndex();
	// children hang under the first column only, as rowCount says
	const int item = (int)parent.internalId();
	if (parent.column() != 0 || item >= m_Items.size() || row >= m_Items[item].Children.size())
		return QModelIndex();
	return createIndex(row, column, (quintptr)m_Items[item].Children[row]);
}

QModelIndex CSceneTreeModel::parent(const QModelIndex &child) const
{
	if (!child.isValid() || (int)child.internalId() >= m_Items.size())
		return QModelIndex();
	const int parent = m_Items[(int)child.internalId()].Parent;
	if (parent < 0)
		return QModelIndex();
	return createIndex(m_Items[parent].Row, 0, (quintptr)parent);
}

int CSceneTreeModel::rowCount(const QModelIndex &parent) const
{
	if (!parent.isValid())
		return m_Top.size();
	if (parent.column() != 0 || (int)parent.internalId() >= m_Items.size())
		return 0;
	return m_Items[(int)parent.internalId()].Children.size();
}

int CSceneTreeModel::columnCount(const QModelIndex &parent) const
{
	Q_UNUSED(parent);
	return ColumnCount;
}

QString CSceneTreeModel::materialName(TMaterialId id) const
{
	SMaterialEntry entry;
	if (id == 0 || !m_Materials || !m_Materials->entry(id, entry))
		return QString();
	return entry.Name.isEmpty() ? QString("(no name)") : entry.Name;
}

QString CSceneTreeModel::materialText(const NLMTLDOC::SSceneNode &node, int primitive) const
{
	if (primitive >= 0)
	{
		const TMaterialId id = primitive < (int)node.Primitives.size() ? node.Primitives[primitive].Material : 0;
		return id != 0 ? materialName(id) : QString("(default material)");
	}
	if (!node.Primitives.empty())
	{
		const std::vector<NLMTLDOC::TNodeId> materials = node.materials();
		if (materials.size() == 1)
			return materialName(materials.front());
		if (materials.empty())
			return QString("(default material)");
		return QString("%1 materials").arg(materials.size());
	}
	if (!node.TakesMaterial)
		return QString();
	return node.Material != 0 ? materialName(node.Material) : QString("(no material)");
}

QString CSceneTreeModel::toolTip(const NLMTLDOC::SSceneNode &node, int primitive) const
{
	QStringList lines;
	const QString name = node.Name.isEmpty() ? QString("(no name)") : node.Name;
	if (primitive >= 0)
	{
		// a row of a primitive the node no longer has (the tree is made again right after the node changes)
		if (primitive >= (int)node.Primitives.size())
			return QString("Primitive %1 of '%2': no longer in the node").arg(primitive + 1).arg(name);
		const NLMTLDOC::SScenePrimitive &p = node.Primitives[primitive];
		lines << QString("Primitive %1 of '%2'").arg(primitive + 1).arg(name);
		if (p.FileMesh >= 0)
			lines << QString("Mesh %1, primitive %2 of the file").arg(p.FileMesh).arg(p.FilePrimitive);
		lines << QString("Material: %1").arg(materialText(node, primitive));
		return lines.join("\n");
	}
	lines << name;
	lines << QString("%1: %2").arg(kindLabel(node.Kind), node.ClassName.isEmpty() ? QString("(no class name)") : node.ClassName);
	if (!node.ExportText.isEmpty())
		lines << QString("Export: %1 (as the file was opened)").arg(node.ExportText);
	if (m_Scene && m_Scene->nodePropsEdited(node.Id))
		lines << QString("* Its NeL properties have unsaved edits (the Node page shows them).");
	if (m_Scene && m_Scene->nodeNameEdited(node.Id))
		lines << QString("* It was renamed, and the file has its old name until a save.");
	if (!node.Problem.isEmpty())
		lines << node.Problem;
	std::map<quint32, QString>::const_iterator problem = m_ViewProblems.find(node.Id);
	if (problem != m_ViewProblems.end())
		lines << problem->second;
	if (!node.Primitives.empty())
	{
		for (size_t k = 0; k < node.Primitives.size() && k < 12; ++k)
			lines << QString("Primitive %1: %2").arg(k + 1).arg(materialText(node, (int)k));
		if (node.Primitives.size() > 12)
			lines << QString("... and %1 more primitives").arg(node.Primitives.size() - 12);
	}
	else if (node.TakesMaterial)
	{
		lines << QString("Material: %1").arg(materialText(node, -1));
	}
	if (!node.TakesMaterial && !node.MaterialUnavailable.isEmpty())
		lines << QString("Takes no material: %1").arg(node.MaterialUnavailable);
	return lines.join("\n");
}

bool CSceneTreeModel::marked(const NLMTLDOC::SSceneNode &node, int primitive) const
{
	if (m_Marked.empty())
		return false;
	if (primitive >= 0)
		return primitive < (int)node.Primitives.size() && m_Marked.count(node.Primitives[primitive].Material) != 0;
	for (NLMTLDOC::TNodeId id : node.materials())
	{
		if (m_Marked.count(id))
			return true;
	}
	return false;
}

bool CSceneTreeModel::shown(quint32 node) const
{
	return !m_ShownQuery || m_ShownQuery(node);
}

bool CSceneTreeModel::draws(const NLMTLDOC::SSceneNode &node) const
{
	// (its shapes, or the helper the view draws for a light and for a PACS primitive the export writes)
	const bool can = !node.Shapes.empty() || node.FileLight || ((node.Export & NLMTLDOC::ExportPacs) != 0 && node.HelperProblem.isEmpty()) || node.Helpers != 0;
	return can && (!m_DrawsQuery || m_DrawsQuery(node.Id));
}

void CSceneTreeModel::refreshDraws()
{
	// the flat list is the nodes that draw; the tree keeps its rows, and how it was folded
	if (m_MeshesOnly)
		rebuild();
	else
		refreshShown();
}

QVariant CSceneTreeModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid() || !m_Scene || (int)index.internalId() >= m_Items.size())
		return QVariant();
	const int at = (int)index.internalId();
	const SItem &item = m_Items[at];
	const NLMTLDOC::SSceneNode *n = m_Scene->node(item.Node);
	if (!n)
		return QVariant();
	const bool draws = this->draws(*n);
	switch (role)
	{
	case Qt::DisplayRole:
		if (index.column() == ColumnName)
		{
			if (item.Primitive >= 0)
				return QString("Primitive %1").arg(item.Primitive + 1);
			// (a star after the name of a node whose NeL properties or name have unsaved edits, as the title of the window
			// has one for a scene with unsaved edits)
			const QString name = n->Name.isEmpty() ? QString("(no name)") : n->Name;
			return m_Scene->nodePropsEdited(item.Node) || m_Scene->nodeNameEdited(item.Node) ? name + " *" : name;
		}
		if (index.column() == ColumnMaterial)
			return materialText(*n, item.Primitive);
		return QVariant();
	case Qt::DecorationRole:
		if (index.column() == ColumnName)
		{
			if (item.Primitive >= 0)
				return Icons::primitive();
			// a node that gives no shape, or a problem of the view on it: the mark of a problem, the reason in the tooltip
			return n->Problem.isEmpty() && !m_ViewProblems.count(item.Node) ? Icons::sceneKind((int)n->Kind) : Icons::sceneKindProblem((int)n->Kind);
		}
		if (index.column() == ColumnShown && draws && item.Primitive < 0)
			return shown(item.Node) ? Icons::shown() : Icons::notShown();
		return QVariant();
	case Qt::ToolTipRole:
		if (index.column() == ColumnShown)
		{
			if (item.Primitive >= 0)
				return QString("This node draws nothing in the view.");
			if (!draws)
				return notDrawnToolTip(m_Scene, *n);
			return shown(item.Node) ? QString("Shown in the view: click to hide it (in the view only; not saved)")
			                        : QString("Hidden in the view: click to show it again");
		}
		return toolTip(*n, item.Primitive);
	case Qt::FontRole:
		if (marked(*n, item.Primitive))
		{
			QFont font;
			font.setBold(true);
			return font;
		}
		return QVariant();
	case Qt::ForegroundRole:
		if (item.Context || (draws && item.Primitive < 0 && !shown(item.Node)) || (index.column() == ColumnMaterial && n->Material == 0 && n->Primitives.empty()))
			return QGuiApplication::palette().brush(QPalette::Disabled, QPalette::Text);
		return QVariant();
	case Qt::BackgroundRole: {
		if (at == m_DropItem)
		{
			QColor highlight = QGuiApplication::palette().color(QPalette::Highlight);
			highlight.setAlpha(110);
			return highlight;
		}
		if (marked(*n, item.Primitive))
			return QColor(240, 170, 40, 55);
		return QVariant();
	}
	case NodeRole:
		return item.Node;
	case PrimitiveRole:
		return item.Primitive;
	case KindRole:
		return (int)n->Kind;
	case DrawsRole:
		return draws;
	case MarkedRole:
		return marked(*n, item.Primitive);
	case ShownRole:
		return shown(item.Node);
	case ContextRole:
		return item.Context;
	default:
		return QVariant();
	}
}

QVariant CSceneTreeModel::headerData(int section, Qt::Orientation orientation, int role) const
{
	if (orientation != Qt::Horizontal)
		return QVariant();
	if (role == Qt::DisplayRole)
	{
		switch (section)
		{
		case ColumnName: return QString("Node");
		case ColumnMaterial: return QString("Material");
		default: return QVariant();
		}
	}
	if (role == Qt::DecorationRole && section == ColumnShown)
		return Icons::shown();
	if (role == Qt::ToolTipRole)
	{
		switch (section)
		{
		case ColumnName: return QString("The nodes of the scene, with the icon of their kind");
		case ColumnMaterial: return QString("The material of the node, or of its primitives");
		default: return QString("Whether the view shows the node (in the view only; not saved)");
		}
	}
	return QVariant();
}

Qt::ItemFlags CSceneTreeModel::flags(const QModelIndex &index) const
{
	if (!index.isValid())
		return Qt::NoItemFlags;
	return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDropEnabled;
}
