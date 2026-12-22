/**
 * \file materials_panel.h
 * \brief The Materials panel: every material of the open model as sample slots, in sections (on nodes,
 * not on a node), each Multi/Sub-Object with its sub-materials in a group of its own.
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

#ifndef NL_MATERIAL_EDITOR_MATERIALS_PANEL_H
#define NL_MATERIAL_EDITOR_MATERIALS_PANEL_H

#include "ui/edit_interfaces.h"
#include "ui/material_list_model.h"

#include <QFrame>
#include <QHash>
#include <QListView>
#include <QPair>
#include <QPointer>
#include <QSet>
#include <QStyledItemDelegate>
#include <QWidget>

class CEditorSettings;
class CNoteList;
class CSampleCache;
class QAction;
class QLabel;
class QMimeData;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

/// The sample slot of the legacy material editor: a square with a frame around the sample, white
/// for the selected slot, the name under it, a mark in a corner for a Multi/Sub-Object (top right) and
/// for a material that cannot be edited (bottom right), and the ID of the slot of a sub-material (top
/// left).
class CSampleSlotDelegate : public QStyledItemDelegate
{
	Q_OBJECT

public:
	explicit CSampleSlotDelegate(QObject *parent = nullptr);

	void setSampleSize(int size) { m_SampleSize = size; }
	int sampleSize() const { return m_SampleSize; }
	/// The square of the sample in a cell.
	QRect slotRect(const QRect &cell) const;

	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
	int m_SampleSize = 64;
};

/// A grid of sample slots as high as its rows (the panel scrolls, not the grid); a slot is dragged as the
/// material it shows.
class CSampleGridView : public QListView
{
	Q_OBJECT

public:
	explicit CSampleGridView(QWidget *parent = nullptr);
	CMaterialListModel *slotModel() const;
	/// The height the slots take at a width.
	int heightFor(int width) const;

signals:
	/// A drag of a slot runs (the drop it ends with happens inside it), and is over.
	void dragStarted();
	void dragEnded();

protected:
	void resizeEvent(QResizeEvent *event) override;
	void startDrag(Qt::DropActions supportedActions) override;

private:
	void fitHeight();
};

/**
 * Every material of the open model (IMaterialList::allMaterials), in two sections that fold:
 * - On Nodes: the materials nodes use themselves, in a grid; each Multi/Sub-Object among them in a group
 *   of its own, a frame with its name, its own slot first and each of its slots after it, the ID of the
 *   slot on the sample (the same material as the slot: an edit of either is an edit of both); a group
 *   folds to its title (isGroupOpen);
 * - Not on a Node: the materials the file holds that no node uses (the material editor's sample slots, the
 *   scene material library, an object of another class; a glTF's materials no primitive uses), folded
 *   by default; the settings keep how each section was left.
 * A material listed in several places (on several Multi/Sub-Objects, on a node and in a slot) is the same
 * material in each: all its places are selected together. A slot is dragged as its material (onto a node
 * of the Scene panel, a surface of the view). The small toolbar has Assign to Selection and Remove
 * Material (the window's actions).
 */
class CMaterialsPanel : public QWidget
{
	Q_OBJECT

public:
	enum TSection
	{
		SectionOnNodes,
		SectionNotOnNode,
		SectionCount
	};

	/// The format of the drag of a slot: "<list>:<material>".
	static const char *DragMimeType;
	/// The drag data of a material of a list.
	static QMimeData *dragData(IMaterialList *list, TMaterialId id);
	/// The material a drag carries, when it is one of this list; false otherwise.
	static bool materialOfDrag(const QMimeData *data, IMaterialList *list, TMaterialId &id);

	explicit CMaterialsPanel(CEditorSettings *settings, QWidget *parent = nullptr);

	/// The cache the samples come from (not taken).
	void setSamples(CSampleCache *samples);
	/// The materials shown; null empties the panel.
	void setList(IMaterialList *list);
	IMaterialList *list() const { return m_List; }
	/// The sections made again; the selection stays.
	void refresh() { rebuild(); }
	/// The uses of the materials changed (an assignment, its undo): the sections are made again only when a material
	/// moves between them or a group comes or goes; otherwise the grids stay (their tooltips ask the uses as they
	/// are). True when the panel was made again.
	bool refreshUses();
	/// The window's actions on the toolbar of the panel.
	void setActions(QAction *assign, QAction *remove);

	/// The side of the samples, in device independent pixels.
	void setSampleSize(int size);
	int sampleSize() const { return m_SampleSize; }
	/// Samples are drawn at the sample size times this.
	void setPixelRatio(qreal ratio);

	/// The panel lists the material.
	bool hasMaterial(quint64 id) const;
	/// Selects every place of a material; false when the panel does not list it.
	bool selectMaterial(quint64 id);
	/// The selected material; false when none is.
	bool selectedMaterial(quint64 &id) const;
	/// Scrolls to the first place shown of the selected material (the panel got another width, and its rows other places).
	void revealSelected();
	void clearSelection();

	bool isSectionOpen(TSection section) const;
	void setSectionOpen(TSection section, bool open);
	/// The materials of a section, in its order (plain slots first, then each group).
	QVector<TMaterialId> sectionMaterials(TSection section) const;
	/// Every grid: the plain grid of each section, then the grid of each group that was opened (a folded group makes its
	/// grid when it is first opened).
	QList<CSampleGridView *> grids() const;
	/// The grids and rows that show a material (not the groups whose grid is not made yet).
	QList<QPair<CSampleGridView *, int>> placesOf(quint64 id) const;
	/// The frame of the group of a Multi/Sub-Object (in the section it is listed in); null when none.
	QFrame *groupOf(quint64 multi) const;
	/// A group shows its slots, or only its title (folded). A group of more than FoldSlotsAbove slots, and every
	/// group of a file whose groups hold more than FoldGroupsAbove slots in all, starts folded; what is opened or
	/// folded by hand stays while the file is open. Selecting a material that is shown nowhere else opens the
	/// first group that holds it.
	bool isGroupOpen(quint64 multi) const;
	void setGroupOpen(quint64 multi, bool open);
	static constexpr int FoldSlotsAbove = 40;
	static constexpr int FoldGroupsAbove = 400;
	QScrollArea *scrollArea() const { return m_Scroll; }
	QToolButton *assignButton() const { return m_AssignButton; }
	QToolButton *removeButton() const { return m_RemoveButton; }

signals:
	void materialSelected(quint64 id);
	void selectionCleared();

private:
	struct SGroup
	{
		TMaterialId Multi = 0;
		QFrame *Frame = nullptr;
		QVBoxLayout *Layout = nullptr;
		QToolButton *Fold = nullptr;
		/// Made when the group is first open (ensureGrid).
		CSampleGridView *Grid = nullptr;
		QVector<CMaterialListModel::SSlot> Slots;
	};
	/// What the sections list: the plain materials and the groups of each.
	struct SLayout
	{
		QVector<TMaterialId> PlainOn, MultisOn, PlainOthers, MultisOthers;
		bool operator==(const SLayout &o) const
		{
			return PlainOn == o.PlainOn && MultisOn == o.MultisOn && PlainOthers == o.PlainOthers && MultisOthers == o.MultisOthers;
		}
	};
	struct SSection
	{
		QToolButton *Header = nullptr;
		QWidget *Body = nullptr;
		QVBoxLayout *Layout = nullptr;
		CSampleGridView *Plain = nullptr;
		QVector<SGroup> Groups;
		QVector<TMaterialId> Materials;
		/// The same, to look up (a file lists twenty thousand slots).
		QSet<TMaterialId> Listed;
	};

	void rebuild();
	void clearSections();
	CSampleGridView *makeGrid(QWidget *parent);
	void fillSection(TSection section, const QVector<TMaterialId> &plain, const QVector<TMaterialId> &multis);
	void onGridCurrent(CSampleGridView *grid, const QModelIndex &index);
	void updateHeaders();
	SLayout computeLayout() const;
	/// The grid of a group, made with the selection of the panel in it when it is not there yet.
	CSampleGridView *ensureGrid(SGroup &group);
	/// The samples of slots no grid shows yet, asked for after those shown.
	void prefetch(const QVector<CMaterialListModel::SSlot> &slots_);

	CEditorSettings *m_Settings;
	QPointer<IMaterialList> m_List;
	QPointer<CSampleCache> m_Samples;
	CSampleSlotDelegate *m_Delegate;
	QScrollArea *m_Scroll;
	QWidget *m_Content;
	QVBoxLayout *m_ContentLayout;
	QLabel *m_Empty;
	/// In its place where the scene says why it lists nothing (IMaterialList::emptyNote).
	CNoteList *m_EmptyNote;
	QToolButton *m_AssignButton;
	QToolButton *m_RemoveButton;
	QLabel *m_Count;
	SSection m_Sections[SectionCount];
	int m_SampleSize = 64;
	qreal m_PixelRatio = 1.0;
	TMaterialId m_Selected = 0;
	bool m_Updating = false;
	/// A drag from a grid runs: the grids stay until it is over (a drop that assigns the material changes the
	/// list inside the drag of the grid it started from); the rebuild asked meanwhile runs after it.
	int m_Dragging = 0;
	bool m_RebuildPending = false;
	/// The groups opened or folded by hand in the open file (by Multi/Sub-Object), kept across the rebuilds.
	QHash<TMaterialId, bool> m_GroupOpen;
	/// The slots of all the groups of the file, counted when the panel is made: above FoldGroupsAbove every group
	/// starts folded.
	int m_GroupSlots = 0;
	/// What the sections list since the last rebuild (refreshUses compares).
	SLayout m_Layout;
	/// The materials whose sample a rebuild asked for already (a material in many groups is asked once).
	QSet<TMaterialId> m_Prefetched;
};

#endif // NL_MATERIAL_EDITOR_MATERIALS_PANEL_H
