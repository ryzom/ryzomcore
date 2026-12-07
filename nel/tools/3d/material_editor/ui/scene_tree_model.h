/**
 * \file scene_tree_model.h
 * \brief The node tree of the open scene for the Scene panel: every node with its kind, its material
 * (or the materials of its primitives) and whether the view shows it, filtered by name and kind, as a
 * tree or as the flat list of the nodes that draw.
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

#ifndef NL_MATERIAL_EDITOR_SCENE_TREE_MODEL_H
#define NL_MATERIAL_EDITOR_SCENE_TREE_MODEL_H

#include "ui/edit_interfaces.h"

#include <QAbstractItemModel>
#include <QHash>
#include <QPointer>
#include <QString>
#include <QVector>

#include <functional>
#include <map>
#include <set>

/**
 * One row per node shown, and under a node of an import with several primitives one row per primitive
 * (a material is per primitive there). Columns: the name with the icon of the kind, the material, and
 * whether the view shows the node (for the nodes that draw). The rows are rebuilt from the scene when a
 * filter changes (thousands of nodes take a few milliseconds); the data comes from the scene as it is.
 *
 * In the tree, a node the kind filter hides lifts its children to the nearest node shown; the name
 * filter keeps the nodes whose name holds the text and their ancestors (the ancestors greyed). Meshes
 * only lists the nodes that draw, flat, in the order of the file.
 */
class CSceneTreeModel : public QAbstractItemModel
{
	Q_OBJECT

public:
	enum TColumn
	{
		ColumnName,
		ColumnMaterial,
		ColumnShown,
		ColumnCount
	};

	enum TRole
	{
		/// quint32: the node of the row.
		NodeRole = Qt::UserRole + 1,
		/// int: the primitive of the row, -1 for a node.
		PrimitiveRole,
		/// int: the node's NLMTLDOC::TSceneNodeKind.
		KindRole,
		/// bool: the node draws something (it builds shapes).
		DrawsRole,
		/// bool: the node uses the material marked (setMarkedMaterial).
		MarkedRole,
		/// bool: the view shows the node.
		ShownRole,
		/// bool: the row is only there for a match under it (the name filter).
		ContextRole
	};

	/// The groups of kinds the kind filter shows or hides (a mask of their bits).
	enum TKindGroup
	{
		GroupGeometry,
		GroupShapes,
		GroupLights,
		GroupCameras,
		GroupHelpers,
		GroupBones,
		GroupParticles,
		GroupTargets,
		GroupXRefs,
		GroupNelObjects,
		GroupOther,
		KindGroupCount
	};
	static const uint AllKinds = (1u << KindGroupCount) - 1;
	static TKindGroup groupOf(NLMTLDOC::TSceneNodeKind kind);
	static QString groupLabel(TKindGroup group);
	/// The kind in words ("Mesh", "Light", "Bone", "XRef"...).
	static QString kindLabel(NLMTLDOC::TSceneNodeKind kind);

	explicit CSceneTreeModel(QObject *parent = nullptr);

	/// The scene shown, and the materials of its model (names); null shows nothing.
	void setScene(IEditorScene *scene, IMaterialList *materials);
	IEditorScene *scene() const { return m_Scene; }
	IMaterialList *materials() const { return m_Materials; }

	/// The name filter (a part of the name, any case); empty shows every node.
	void setFilter(const QString &text);
	const QString &filter() const { return m_Filter; }
	/// The groups of kinds shown (TKindGroup bits).
	void setKindMask(uint mask);
	uint kindMask() const { return m_KindMask; }
	/// The flat list of the nodes that draw.
	void setMeshesOnly(bool meshesOnly);
	bool meshesOnly() const { return m_MeshesOnly; }

	/// The nodes that use this material (themselves or through a Multi/Sub-Object holding it) are marked;
	/// 0 marks none.
	void setMarkedMaterial(TMaterialId id);
	TMaterialId markedMaterial() const { return m_MarkedMaterial; }
	/// Problems of the view on nodes, beside those of the document (SSceneNode::Problem): a lightmap receiver whose
	/// calculation failed, while the preview is on. The node shows the mark of a problem and the text in its tooltip.
	void setViewProblems(const std::map<quint32, QString> &problems);
	const std::map<quint32, QString> &viewProblems() const { return m_ViewProblems; }
	/// Whether the view shows a node; every node by default.
	void setShownQuery(const std::function<bool(quint32)> &query) { m_ShownQuery = query; }
	/// The view showed or hid nodes: the column follows.
	void refreshShown();
	/// Whether a node with shapes, a light or a PACS primitive draws something in the view as its filter is set (View >
	/// Show leaves the categories of some nodes out); every node with shapes by default.
	void setDrawsQuery(const std::function<bool(quint32)> &query) { m_DrawsQuery = query; }
	/// The view was switched: other nodes draw.
	void refreshDraws();
	/// The row a drag would drop on, highlighted; an invalid index highlights none.
	void setDropTarget(const QModelIndex &index);

	/// The row of a node (its name column); invalid when the filter leaves it out.
	QModelIndex indexOfNode(quint32 node) const;
	quint32 nodeAt(const QModelIndex &index) const;
	int primitiveAt(const QModelIndex &index) const;
	/// The rows shown (nodes and primitives) and the nodes of the scene.
	int rowsShown() const { return m_Items.size(); }
	int nodeCount() const { return m_NodeCount; }
	/// A row that starts collapsed: a bone or a helper with nothing under it that draws (the thousands of
	/// bones of a character, the helpers of a city fold away under their parents).
	bool startsCollapsed(const QModelIndex &index) const;

	QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
	QModelIndex parent(const QModelIndex &child) const override;
	int rowCount(const QModelIndex &parent = QModelIndex()) const override;
	int columnCount(const QModelIndex &parent = QModelIndex()) const override;
	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
	QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
	Qt::ItemFlags flags(const QModelIndex &index) const override;

signals:
	/// The rows were made again by the model itself: a node was renamed while the name filter is set, into the filter or out
	/// of it. The selection the view had is that of the rows before.
	void refiltered();

private:
	struct SItem
	{
		quint32 Node = 0;
		int Primitive = -1;
		int Parent = -1;
		int Row = 0;
		QVector<int> Children;
		/// Kept for a match below it (the name filter).
		bool Context = false;
		/// Something under it draws.
		bool DrawsBelow = false;
	};

	void rebuild();
	/// Every row told changed (these roles; empty: any).
	void refreshAll(const QVector<int> &roles);
	int addItem(quint32 node, int primitive, int parent, bool context);
	void addPrimitives(int item);
	bool kindShown(const NLMTLDOC::SSceneNode &node) const;
	bool matches(const NLMTLDOC::SSceneNode &node) const;
	QString materialName(TMaterialId id) const;
	QString materialText(const NLMTLDOC::SSceneNode &node, int primitive) const;
	QString toolTip(const NLMTLDOC::SSceneNode &node, int primitive) const;
	bool marked(const NLMTLDOC::SSceneNode &node, int primitive) const;
	bool shown(quint32 node) const;
	bool draws(const NLMTLDOC::SSceneNode &node) const;

	QPointer<IEditorScene> m_Scene;
	QPointer<IMaterialList> m_Materials;
	QString m_Filter;
	uint m_KindMask = AllKinds;
	bool m_MeshesOnly = false;
	TMaterialId m_MarkedMaterial = 0;
	std::map<quint32, QString> m_ViewProblems;
	/// The marked material and the Multi/Sub-Objects that hold it.
	std::set<TMaterialId> m_Marked;
	std::function<bool(quint32)> m_ShownQuery;
	std::function<bool(quint32)> m_DrawsQuery;
	int m_DropItem = -1;

	QVector<SItem> m_Items;
	QVector<int> m_Top;
	QHash<quint32, int> m_ItemOfNode;
	int m_NodeCount = 0;
};

#endif // NL_MATERIAL_EDITOR_SCENE_TREE_MODEL_H
