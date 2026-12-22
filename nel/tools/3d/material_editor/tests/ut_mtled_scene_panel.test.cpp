/**
 * \file ut_mtled_scene_panel.test.cpp
 * \brief The Scene panel on a model in memory: the tree of the nodes with their kinds and materials, the
 * filters, the folding of bones and helpers, the switch of the view; the selection shared by the tree, the
 * scene and the Materials panel; the assignment of a material to the selected nodes and by a drop on a row.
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

#include <QAction>
#include <QApplication>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QLabel>
#include <QMimeData>
#include <QPointer>
#include <QSettings>
#include <QStatusBar>
#include <QTreeView>
#include <QUndoStack>

#include "editor_settings.h"
#include "icons.h"
#include "memory_document.h"
#include "project.h"
#include "test_events.h"
#include "test_tree.h"
#include "ui/main_window.h"
#include "ui/material_list_model.h"
#include "ui/materials_panel.h"
#include "ui/node_page.h"
#include "ui/note_list.h"
#include "ui/scene_panel.h"
#include "ui/scene_tree_model.h"
#include "ui/session_controller.h"
#include "viewport/test_sphere.h"

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>

namespace {

/// A window on a memory session with the demo model and a rig of helpers and bones (nothing under them
/// draws), a prop under a helper (it draws), and a material on no node.
class CScenePanelFixture
{
public:
	explicit CScenePanelFixture(const QString &unplacedPacs = QString())
	    : m_Store(m_Scratch.filePath("settings.ini"), QSettings::IniFormat)
	    , m_Settings(&m_Store)
	    , Window(&m_Settings, ViewportOpenGl)
	{
		makeTestProject(m_Scratch);
		Path = m_Scratch.filePath("project/graphics/characters/fyros/fy_hof_armor.max");
		Doc = createDemoDocument(Path);
		StoneBall = 1;
		BuildingBall = 2;
		Rig = Doc->addSceneNode("rig", NLMTLDOC::SceneNodeHelper);
		Bip = Doc->addSceneNode("Bip01", NLMTLDOC::SceneNodeBone, Rig);
		Spine = Doc->addSceneNode("Bip01 Spine", NLMTLDOC::SceneNodeBone, Bip);
		Props = Doc->addSceneNode("props", NLMTLDOC::SceneNodeHelper);
		NLMISC::CMatrix matrix;
		matrix.identity();
		Lamp = Doc->addNode("lamp", buildSphereMesh(0.2f, 8, 4, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, Doc->findMaterial("glass")), Props);
		Spare = Doc->addHeldMaterial(NLMTL::newMaterialParams("spare"), "the sample slots of the 3ds Max Material Editor");
		Unbuilt = Doc->addSceneNode("unbuilt", NLMTLDOC::SceneNodeHelper, Props);
		Doc->setSceneNodeProblem(Unbuilt, "The node 'unbuilt' gives no shape: its meshes have no normals.");
		// (for one test: a PACS primitive the export does not write, with why)
		if (!unplacedPacs.isEmpty())
		{
			Unplaced = Doc->addSceneNode("PACS Box01", NLMTLDOC::SceneNodeNelObject, Props);
			Doc->setSceneNodeHelperProblem(Unplaced, unplacedPacs);
		}
		Session.addDocument(Doc);
		Window.setSession(&Session);
		controller()->setCloseQuestion([](const QStringList &) { return CSessionController::CloseDiscard; });
		Window.setProject(CProject::stated(m_Scratch.filePath("project"), QString()));
		Window.resize(1280, 800);
		Window.show();
		processEvents();
		QString error;
		Opened = Window.openFile(Path, error);
		processEvents(6);
	}
	~CScenePanelFixture() { Window.setSession(nullptr); }

	CSessionController *controller() const { return Window.controller(); }
	CScenePanel *panel() const { return Window.scenePanel(); }
	CSceneTreeModel *model() const { return panel()->model(); }
	QModelIndex cell(quint32 node, int column) const
	{
		const QModelIndex index = model()->indexOfNode(node);
		return index.sibling(index.row(), column);
	}
	QString text(quint32 node, int column, int role = Qt::DisplayRole) const { return model()->data(cell(node, column), role).toString(); }

	/// A drag of a material of the Materials panel over the row of a node, dropped when drop is true; whether the
	/// row took it
	bool dragOnto(quint32 node, TMaterialId material, bool drop)
	{
		QTreeView *view = panel()->view();
		view->scrollTo(model()->indexOfNode(node));
		const QPoint at = view->visualRect(model()->indexOfNode(node)).center();
		std::unique_ptr<QMimeData> data(CMaterialsPanel::dragData(Doc->materials(), material));
		QDragEnterEvent enter(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(view->viewport(), &enter);
		QDragMoveEvent move(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(view->viewport(), &move);
		if (!drop)
		{
			QDragLeaveEvent leave;
			QApplication::sendEvent(view->viewport(), &leave);
			return move.isAccepted();
		}
		QDropEvent dropped(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(view->viewport(), &dropped);
		processEvents();
		return dropped.isAccepted();
	}

private:
	CScratchDir m_Scratch;
	QSettings m_Store;
	CEditorSettings m_Settings;

public:
	CMemorySession Session;
	CMainWindow Window;
	QString Path;
	CMemoryDocument *Doc = nullptr;
	bool Opened = false;
	quint32 StoneBall = 0, BuildingBall = 0, Rig = 0, Bip = 0, Spine = 0, Props = 0, Lamp = 0, Unbuilt = 0, Unplaced = 0;
	TMaterialId Spare = 0;
};

} // namespace

// A PACS primitive the export does not write is not drawn in the view: its row has no eye, and the place of its eye and
// a warning on the Node page say why, with the remedy
TEST(CUTMtledScenePanel, aPacsPrimitiveThatIsNotDrawnSaysWhy)
{
	const QString why("The PACS primitive of this node is under a modifier. The PACS primitive export takes a node whose object is the primitive itself, "
	                  "so it writes nothing for this node, and the view draws nothing for it. Remove the modifiers of the node in 3ds Max.");
	CScenePanelFixture f(why);
	ASSERT_TRUE(f.Opened);
	ASSERT_NE(0u, f.Unplaced);
	ASSERT_TRUE(f.model()->indexOfNode(f.Unplaced).isValid());
	EXPECT_FALSE(f.model()->data(f.cell(f.Unplaced, CSceneTreeModel::ColumnShown), CSceneTreeModel::DrawsRole).toBool()) << "it has an eye, which shows nothing";
	EXPECT_EQ(why, f.text(f.Unplaced, CSceneTreeModel::ColumnShown, Qt::ToolTipRole));
	// a helper beside it, which draws nothing at all, says that
	EXPECT_EQ(QString("This node draws nothing in the view."), f.text(f.Rig, CSceneTreeModel::ColumnShown, Qt::ToolTipRole));
	f.controller()->selectNodes(std::vector<quint32>(1, f.Unplaced));
	f.Window.setEditPage(CMainWindow::PageNode);
	processEvents(4);
	// a warning on the Node page, with why behind it
	const CNoteList *notes = f.Window.nodePage()->noteList();
	ASSERT_FALSE(notes->lines().isEmpty());
	EXPECT_EQ(notes->lines()[0], QString("Not drawn in the view"));
	EXPECT_EQ(notes->lineLevel(0), ProblemWarning);
	EXPECT_EQ(notes->lineToolTip(0), why);
	EXPECT_TRUE(notes->hasDetails());
}

TEST(CUTMtledScenePanel, theTreeOfTheScene)
{
	CScenePanelFixture f;
	ASSERT_TRUE(f.Opened);
	ASSERT_EQ(f.controller()->activeDocument(), (IEditorDocument *)f.Doc);
	// the top: the two balls, the rig, the props
	EXPECT_EQ(f.model()->rowCount(), 4);
	EXPECT_EQ(f.text(f.StoneBall, CSceneTreeModel::ColumnName), QString("stone_ball"));
	EXPECT_EQ(f.text(f.StoneBall, CSceneTreeModel::ColumnMaterial), QString("stone_wall"));
	// the ball of the bands shows the Multi/Sub-Object its materials are the slots of
	EXPECT_EQ(f.text(f.BuildingBall, CSceneTreeModel::ColumnMaterial), QString("building"));
	EXPECT_EQ(f.model()->indexOfNode(f.Lamp).parent(), f.model()->indexOfNode(f.Props));
	// the tooltip: class, export, and why a node takes no material
	EXPECT_TRUE(f.text(f.StoneBall, CSceneTreeModel::ColumnName, Qt::ToolTipRole).contains("Editable Mesh")) << f.text(f.StoneBall, 0, Qt::ToolTipRole).toStdString();
	EXPECT_TRUE(f.text(f.StoneBall, CSceneTreeModel::ColumnName, Qt::ToolTipRole).contains("Export: a shape"));
	EXPECT_TRUE(f.text(f.Bip, CSceneTreeModel::ColumnName, Qt::ToolTipRole).contains("Takes no material: a bone draws nothing")) << f.text(f.Bip, 0, Qt::ToolTipRole).toStdString();
	EXPECT_EQ(f.text(f.Rig, CSceneTreeModel::ColumnMaterial), QString());
	// a node that gives no shape: the mark of a problem, and the reason in the tooltip
	EXPECT_TRUE(f.text(f.Unbuilt, CSceneTreeModel::ColumnName, Qt::ToolTipRole).contains("its meshes have no normals"))
	    << f.text(f.Unbuilt, 0, Qt::ToolTipRole).toStdString();
	const QIcon marked = qvariant_cast<QIcon>(f.model()->data(f.cell(f.Unbuilt, CSceneTreeModel::ColumnName), Qt::DecorationRole));
	const QIcon plain = qvariant_cast<QIcon>(f.model()->data(f.cell(f.Rig, CSceneTreeModel::ColumnName), Qt::DecorationRole));
	EXPECT_EQ(marked.cacheKey(), Icons::sceneKindProblem(NLMTLDOC::SceneNodeHelper).cacheKey());
	EXPECT_EQ(plain.cacheKey(), Icons::sceneKind(NLMTLDOC::SceneNodeHelper).cacheKey());
	// the helpers and bones with nothing that draws under them start folded; the helper over the lamp is open
	EXPECT_FALSE(f.panel()->view()->isExpanded(f.model()->indexOfNode(f.Rig)));
	EXPECT_TRUE(f.panel()->view()->isExpanded(f.model()->indexOfNode(f.Props)));
	EXPECT_FALSE(f.panel()->emptyLabel()->isVisibleTo(f.panel()));

	// the filter by name keeps the ancestors of a match, greyed as context
	f.panel()->setFilter("spine");
	ASSERT_EQ(f.model()->rowCount(), 1);
	const QModelIndex rig = f.model()->index(0, 0);
	EXPECT_EQ(f.model()->nodeAt(rig), f.Rig);
	EXPECT_TRUE(f.model()->data(rig, CSceneTreeModel::ContextRole).toBool());
	EXPECT_FALSE(f.model()->data(f.model()->indexOfNode(f.Spine), CSceneTreeModel::ContextRole).toBool());
	EXPECT_TRUE(f.panel()->view()->isExpanded(rig)) << "a match is shown";
	f.panel()->setFilter(QString());
	EXPECT_EQ(f.model()->rowCount(), 4);

	// a kind hidden lifts its children to the nearest node shown
	f.panel()->setKindMask(CSceneTreeModel::AllKinds & ~(1u << CSceneTreeModel::GroupHelpers));
	EXPECT_FALSE(f.model()->indexOfNode(f.Rig).isValid());
	ASSERT_TRUE(f.model()->indexOfNode(f.Lamp).isValid());
	EXPECT_FALSE(f.model()->indexOfNode(f.Lamp).parent().isValid());
	EXPECT_FALSE(f.model()->indexOfNode(f.Bip).parent().isValid());
	f.panel()->setKindMask(CSceneTreeModel::AllKinds);

	// Meshes Only: the nodes that draw, flat
	f.panel()->setMeshesOnly(true);
	EXPECT_EQ(f.model()->rowCount(), 3);
	EXPECT_FALSE(f.model()->indexOfNode(f.Lamp).parent().isValid());
	EXPECT_FALSE(f.model()->indexOfNode(f.Rig).isValid());
	f.panel()->setMeshesOnly(false);

	// the switch of the view: the editor's own state, no edit of the model
	const QModelIndex eye = f.cell(f.StoneBall, CSceneTreeModel::ColumnShown);
	EXPECT_TRUE(f.model()->data(eye, CSceneTreeModel::ShownRole).toBool());
	emit f.panel()->view()->clicked(eye);
	EXPECT_FALSE(f.controller()->isNodeShown(f.StoneBall));
	EXPECT_FALSE(f.model()->data(f.cell(f.StoneBall, CSceneTreeModel::ColumnShown), CSceneTreeModel::ShownRole).toBool());
	EXPECT_FALSE(f.Doc->isDirty());
	EXPECT_EQ(f.Doc->undoStack()->count(), 0);
	emit f.panel()->view()->clicked(f.cell(f.StoneBall, CSceneTreeModel::ColumnShown));
	EXPECT_TRUE(f.controller()->isNodeShown(f.StoneBall));
	// a node that draws nothing has no switch
	EXPECT_TRUE(f.text(f.Rig, CSceneTreeModel::ColumnShown, Qt::ToolTipRole).contains("draws nothing"));
	emit f.panel()->view()->clicked(f.cell(f.Rig, CSceneTreeModel::ColumnShown));
	EXPECT_TRUE(f.controller()->isNodeShown(f.Rig));

	// Close Scene: the hint of an empty window
	f.Window.closeSceneAction()->trigger();
	processEvents();
	EXPECT_EQ(f.model()->rowCount(), 0);
	EXPECT_TRUE(f.panel()->emptyLabel()->isVisibleTo(f.panel()));
	EXPECT_TRUE(f.panel()->emptyLabel()->text().contains("No scene is open"));
}

TEST(CUTMtledScenePanel, oneSelectionForTheTreeTheSceneAndTheMaterials)
{
	CScenePanelFixture f;
	ASSERT_TRUE(f.Opened);
	CMaterialsPanel *materials = f.Window.materialsPanel();
	IEditorScene *scene = f.Doc->scene();
	const TMaterialId stone = f.Doc->findMaterial("stone_wall");
	const TMaterialId building = f.Doc->findMaterial("building");

	// the tree: the scene's selection, the current material follows (the Material panel shows it)
	f.panel()->view()->selectionModel()->select(f.model()->indexOfNode(f.StoneBall), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	processEvents();
	EXPECT_EQ(scene->selectedNodes(), std::vector<quint32>(1, f.StoneBall));
	EXPECT_EQ(scene->currentMaterial(), stone);
	EXPECT_EQ(f.controller()->editedMaterial(), stone);
	quint64 selected = 0;
	ASSERT_TRUE(materials->selectedMaterial(selected));
	EXPECT_EQ(selected, stone);

	// the scene's selection (the view, the endpoint): the tree follows
	f.controller()->selectNodes(std::vector<quint32> { f.BuildingBall, f.Lamp });
	processEvents();
	std::vector<quint32> rows = f.panel()->selectedNodes();
	std::sort(rows.begin(), rows.end());
	EXPECT_EQ(rows, (std::vector<quint32> { f.BuildingBall, f.Lamp }));

	// a material of the Materials panel: the current material, the nodes that use it marked, the selection of
	// nodes stays
	ASSERT_TRUE(f.controller()->selectMaterial(stone));
	processEvents();
	EXPECT_EQ(scene->currentMaterial(), stone);
	EXPECT_TRUE(f.model()->data(f.model()->indexOfNode(f.StoneBall), CSceneTreeModel::MarkedRole).toBool());
	EXPECT_FALSE(f.model()->data(f.model()->indexOfNode(f.BuildingBall), CSceneTreeModel::MarkedRole).toBool());
	rows = f.panel()->selectedNodes();
	std::sort(rows.begin(), rows.end());
	EXPECT_EQ(rows, (std::vector<quint32> { f.BuildingBall, f.Lamp }));
	// a sub-material marks the nodes of its Multi/Sub-Object
	ASSERT_TRUE(f.controller()->selectMaterial(f.Doc->subMaterialIds(building)[1]));
	processEvents();
	EXPECT_TRUE(f.model()->data(f.model()->indexOfNode(f.BuildingBall), CSceneTreeModel::MarkedRole).toBool());
	// the material on no node: listed in its section (closed at first), its use the tooltip
	EXPECT_FALSE(materials->isSectionOpen(CMaterialsPanel::SectionNotOnNode));
	EXPECT_TRUE(materials->sectionMaterials(CMaterialsPanel::SectionNotOnNode).contains(f.Spare));
	ASSERT_TRUE(f.controller()->selectMaterial(f.Spare));
	const QPair<CSampleGridView *, int> place = materials->placesOf(f.Spare).first();
	EXPECT_TRUE(place.first->slotModel()->data(place.first->slotModel()->index(place.second), Qt::ToolTipRole).toString().contains("held by the sample slots of the 3ds Max Material Editor"));

	// a click on nothing in the tree clears the selection of nodes
	f.panel()->view()->clearSelection();
	processEvents();
	EXPECT_TRUE(scene->selectedNodes().empty());
}

TEST(CUTMtledScenePanel, anAssignmentMakesThePanelAgainOnlyWhenAMaterialMoves)
{
	CScenePanelFixture f;
	ASSERT_TRUE(f.Opened);
	CMaterialsPanel *materials = f.Window.materialsPanel();
	IEditorScene *scene = f.Doc->scene();
	const TMaterialId stone = f.Doc->findMaterial("stone_wall");
	const TMaterialId glass = f.Doc->findMaterial("glass");
	const TMaterialId building = f.Doc->findMaterial("building");
	QString error;
	// the lamp takes the stone: the glass is on no node now, the panel is made again
	QPointer<CSampleGridView> grid = materials->grids().first();
	ASSERT_TRUE(scene->assign(std::vector<quint32>(1, f.Lamp), stone, -1, error)) << error.toStdString();
	processEvents();
	EXPECT_TRUE(grid.isNull()) << "a material moved between the sections";
	EXPECT_TRUE(materials->sectionMaterials(CMaterialsPanel::SectionNotOnNode).contains(glass));
	// the lamp takes the Multi/Sub-Object of the other ball: the stone stays on the stone ball, nothing moves, the grids stay
	grid = materials->grids().first();
	ASSERT_TRUE(scene->assign(std::vector<quint32>(1, f.Lamp), building, -1, error)) << error.toStdString();
	processEvents();
	EXPECT_FALSE(grid.isNull()) << "no material moved: the panel stays";
	EXPECT_TRUE(materials->sectionMaterials(CMaterialsPanel::SectionOnNodes).contains(stone));
	// the uses of a slot are asked as they are
	const QPair<CSampleGridView *, int> place = materials->placesOf(building).first();
	const QString tip = place.first->slotModel()->data(place.first->slotModel()->index(place.second), Qt::ToolTipRole).toString();
	EXPECT_TRUE(tip.contains("on 2 nodes")) << tip.toStdString();
}

TEST(CUTMtledScenePanel, assignToTheSelectionAndByADrop)
{
	CScenePanelFixture f;
	ASSERT_TRUE(f.Opened);
	CMemoryScene *scene = f.Doc->memoryScene();
	QAction *assign = f.Window.assignAction();
	QAction *remove = f.Window.removeMaterialAction();
	const TMaterialId stone = f.Doc->findMaterial("stone_wall");
	const TMaterialId glass = f.Doc->findMaterial("glass");

	// nothing selected: disabled, with the reason
	EXPECT_FALSE(assign->isEnabled());
	EXPECT_FALSE(assign->toolTip().isEmpty());
	EXPECT_FALSE(remove->isEnabled());
	// a node that takes no material: refused with its reason
	f.controller()->selectNodes(std::vector<quint32>(1, f.Bip), stone);
	ASSERT_TRUE(f.controller()->selectMaterial(stone));
	EXPECT_FALSE(assign->isEnabled());
	EXPECT_TRUE(assign->toolTip().contains("a bone draws nothing")) << assign->toolTip().toStdString();

	// the lamp and the stone ball, the glass from the Materials panel: one undo step naming both
	f.controller()->selectNodes(std::vector<quint32> { f.Lamp, f.StoneBall }, glass);
	ASSERT_TRUE(f.controller()->selectMaterial(glass));
	ASSERT_TRUE(assign->isEnabled()) << assign->toolTip().toStdString();
	EXPECT_EQ(assign->text(), QString("&Assign 'glass' to Selection"));
	// the answer is kept while the selection and the material stay
	const int checks = scene->assignChecks();
	f.controller()->selectMaterial(glass);
	emit f.Doc->undoStack()->indexChanged(0);
	EXPECT_EQ(scene->assignChecks(), checks);
	assign->trigger();
	processEvents();
	EXPECT_EQ(scene->node(f.StoneBall)->Material, glass);
	EXPECT_EQ(f.Doc->undoStack()->count(), 1);
	EXPECT_EQ(f.Doc->undoStack()->text(0), QString("Assign 'glass' to lamp, stone_ball"));
	EXPECT_EQ(f.text(f.StoneBall, CSceneTreeModel::ColumnMaterial), QString("glass"));
	// undo puts it back
	f.Window.undoAction()->trigger();
	processEvents();
	EXPECT_EQ(scene->node(f.StoneBall)->Material, stone);
	EXPECT_EQ(f.text(f.StoneBall, CSceneTreeModel::ColumnMaterial), QString("stone_wall"));
	// Remove Material
	ASSERT_TRUE(remove->isEnabled()) << remove->toolTip().toStdString();
	remove->trigger();
	processEvents();
	EXPECT_EQ(scene->node(f.StoneBall)->Material, 0u);
	EXPECT_EQ(f.text(f.StoneBall, CSceneTreeModel::ColumnMaterial), QString("(no material)"));
	f.Window.undoAction()->trigger();

	// a drop on a row: taken by a node that takes it, one step; refused with the reason in the status bar
	EXPECT_TRUE(f.dragOnto(f.Lamp, stone, false));
	EXPECT_FALSE(f.dragOnto(f.Bip, stone, false));
	EXPECT_TRUE(f.Window.statusBar()->currentMessage().contains("a bone draws nothing")) << f.Window.statusBar()->currentMessage().toStdString();
	const int steps = f.Doc->undoStack()->index();
	EXPECT_TRUE(f.dragOnto(f.Lamp, stone, true));
	EXPECT_EQ(scene->node(f.Lamp)->Material, stone);
	EXPECT_EQ(f.Doc->undoStack()->index(), steps + 1);
	EXPECT_EQ(f.Doc->undoStack()->text(steps), QString("Assign 'stone_wall' to lamp"));
	EXPECT_FALSE(f.dragOnto(f.Bip, stone, true));
	EXPECT_EQ(f.Doc->undoStack()->index(), steps + 1);
	// the grid a drag starts from stays while the drag runs (the drop happens inside the drag); the Materials
	// panel is made again once it is over
	CMaterialsPanel *materials = f.Window.materialsPanel();
	ASSERT_FALSE(materials->placesOf(glass).isEmpty());
	const QPointer<CSampleGridView> source = materials->placesOf(glass).first().first;
	emit source->dragStarted();
	EXPECT_TRUE(f.dragOnto(f.StoneBall, glass, true));
	EXPECT_EQ(scene->node(f.StoneBall)->Material, glass);
	EXPECT_FALSE(source.isNull()) << "the grid of the drag was deleted inside it";
	emit source->dragEnded();
	EXPECT_FALSE(source.isNull()) << "made again from the event loop, not inside the drag's own mouse handler";
	processEvents();
	EXPECT_TRUE(source.isNull()) << "the panel was not made again after the drag";
	EXPECT_FALSE(materials->placesOf(glass).isEmpty());
	f.Window.undoAction()->trigger();
	processEvents();
	// a backend that cannot write an assignment: refused before the drop, with its reason
	f.Doc->setAssignRefusal("the file version stores no material per node");
	f.controller()->selectNodes(std::vector<quint32>(1, f.StoneBall), glass);
	ASSERT_TRUE(f.controller()->selectMaterial(glass));
	EXPECT_FALSE(assign->isEnabled());
	EXPECT_TRUE(assign->toolTip().contains("stores no material per node")) << assign->toolTip().toStdString();
	EXPECT_FALSE(f.dragOnto(f.StoneBall, glass, false));
}
