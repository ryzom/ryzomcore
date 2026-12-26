/**
 * \file ut_mtled_node_page.it.cpp
 * \brief The Node page of the window on .max files of the graphics folder: the rows the page shows for
 * the kinds of the selected nodes, an edit through a control as one undo step that the Scene panel and
 * the view follow, several nodes with mixed values, a value that is not stored and its Reset, the rules
 * that grey a row, the LOD list, the values the export does not read on a node, and the name field that renames
 * a node.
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

#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QStatusBar>
#include <QUndoStack>

#include "doc/document.h"
#include "doc/node_props.h"
#include "integration_support.h"
#include "test_events.h"
#include "ui/lighting_controller.h"
#include "ui/main_window.h"
#include "ui/messages_panel.h"
#include "ui/node_page.h"
#include "ui/note_list.h"
#include "ui/scene_panel.h"
#include "ui/scene_tree_model.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_swatch.h"
#include "widgets/rollout.h"
#include "widgets/severity_colours.h"
#include "widgets/spinner.h"

using namespace NLSCENEPROPS;

namespace {

QString reviewNodeDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_APP_OUTPUT) + "/display";
	QDir().mkpath(dir);
	return dir;
}

quint32 nodeNamed(const NLMTLDOC::CDocument *doc, const char *name)
{
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Name.compare(QString::fromUtf8(name), Qt::CaseInsensitive) == 0)
			return (quint32)id;
	return 0;
}

quint32 firstOfKind(const NLMTLDOC::CDocument *doc, NLMTLDOC::TSceneNodeKind kind, quint32 after = 0)
{
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		if ((quint32)id > after && doc->sceneNode(id)->Kind == kind)
			return (quint32)id;
	return 0;
}

} // namespace

// One node of a .max file on the Node page: the header, the rollouts of the dialog in its order, an edit through
// the control of a row as one undo step that the Scene panel's words and the view follow, a value that is not stored
// in italics and its Reset, a rule of the dialog that greys a row
TEST(CUTMtledNodePage, aNodeOfAMaxFile)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	CNodePage *page = window->nodePage();
	// nothing selected: the page says what to do
	EXPECT_EQ(CMainWindow::PageMaterial, window->editPage());
	window->setEditPage(CMainWindow::PageNode);
	EXPECT_EQ(CMainWindow::PageNode, window->editPage());
	EXPECT_TRUE(page->placeholder()->isVisibleTo(page));
	EXPECT_TRUE(page->shownProps().isEmpty() || !page->rolloutStack()->isVisibleTo(page));

	const quint32 node = nodeNamed(doc, "FY_Acc_Table_B_1");
	ASSERT_NE(0u, node);
	f.controller()->selectNodes(std::vector<quint32>(1, node));
	f.settle(300);
	EXPECT_FALSE(page->placeholder()->isVisibleTo(page));
	EXPECT_EQ("FY_Acc_Table_B_1", page->nameEdit()->text().toStdString());
	EXPECT_EQ(doc->sceneNode(node)->ClassName.toStdString(), page->kindLabel()->text().toStdString());
	EXPECT_TRUE(page->exportLabel()->text().startsWith("Export: a shape")) << page->exportLabel()->text().toStdString();
	// the pages of the dialog, in its order
	EXPECT_EQ("LOD & MRM|Accelerator|Instance|Lighting|LMC|Vegetable|VertexProgram|Misc|Animation", page->rolloutTitles().join("|").toStdString());
	// a mesh has no row of a light or of a bone
	EXPECT_TRUE(page->control(DontExport) != nullptr);
	EXPECT_TRUE(page->control(LodDistMax) != nullptr);
	EXPECT_TRUE(page->control(LightGroup) == nullptr);
	EXPECT_TRUE(page->control(BoneLodDistance) == nullptr);
	EXPECT_TRUE(page->control(FloatingObject) == nullptr);

	// the switch Don't export: the click is one undo step, and the words of the node and the view follow
	QCheckBox *dontExport = qobject_cast<QCheckBox *>(page->control(DontExport));
	ASSERT_TRUE(dontExport);
	EXPECT_FALSE(dontExport->isChecked());
	const int steps = doc->undoStack()->count();
	const int shape = doc->sceneNode(node)->Shapes.empty() ? -1 : doc->sceneNode(node)->Shapes[0];
	ASSERT_GE(shape, 0);
	// (the number of nodes an entry of the Show menu carries; 0 for an entry without one)
	const auto shown = [window](TShowCategory category) {
		const QString text = window->showAction(category)->text();
		const int open = text.indexOf('(');
		return open < 0 ? 0 : text.mid(open + 1).section(QRegularExpression("[^0-9]"), 0, 0).toInt();
	};
	const int exportedBefore = shown(ShowExported), otherBefore = shown(ShowOther);
	EXPECT_GT(exportedBefore, 0);
	dontExport->click();
	EXPECT_EQ(steps + 1, doc->undoStack()->count());
	EXPECT_TRUE(doc->nodeProps(node)->value(DontExport).asBool());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_TRUE(dontExport->isChecked());
	EXPECT_TRUE(page->exportLabel()->text().contains("flagged not to export")) << page->exportLabel()->text().toStdString();
	EXPECT_EQ(NLMTLDOC::ShapeNotExported, doc->shapes()[shape].Role);
	// the view shows the exported shapes: the table left it
	EXPECT_FALSE(f.controller()->activeDocument()->scene()->nodeDraws(node, ShowExportedOnly));
	EXPECT_TRUE(f.controller()->activeDocument()->scene()->nodeDraws(node, ShowEverything));
	// the numbers of the Show menu follow the edit: the table is one of the other shapes now
	EXPECT_EQ(exportedBefore - 1, shown(ShowExported)) << window->showAction(ShowExported)->text().toStdString();
	EXPECT_EQ(otherBefore + 1, shown(ShowOther)) << window->showAction(ShowOther)->text().toStdString();
	// and the place of its eye says why it has none: its category is unchecked
	{
		const QModelIndex row = window->scenePanel()->model()->indexOfNode(node);
		ASSERT_TRUE(row.isValid());
		const QString eye = row.sibling(row.row(), CSceneTreeModel::ColumnShown).data(Qt::ToolTipRole).toString();
		EXPECT_EQ(QString("Not shown: Other Shapes is unchecked under Show, in the toolbar or in View > Show."), eye);
	}
	EXPECT_TRUE(window->grabWindow().save(QString("%1/node_page_flagged_off.png").arg(reviewNodeDir())));
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_FALSE(dontExport->isChecked());
	EXPECT_TRUE(f.controller()->activeDocument()->scene()->nodeDraws(node, ShowExportedOnly));
	EXPECT_EQ(exportedBefore, shown(ShowExported)) << "the numbers follow an undo";
	EXPECT_EQ(otherBefore, shown(ShowOther));
	// the Meshes Only list of the Scene panel, the nodes that draw, follows such an edit too
	window->scenePanel()->setMeshesOnly(true);
	EXPECT_TRUE(window->scenePanel()->model()->indexOfNode(node).isValid());
	doc->undoStack()->redo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_FALSE(window->scenePanel()->model()->indexOfNode(node).isValid()) << "a node the view no longer draws stays in the Meshes Only list";
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_TRUE(window->scenePanel()->model()->indexOfNode(node).isValid());
	window->scenePanel()->setMeshesOnly(false);
	// a collision mesh is of another category again
	const int interiorsBefore = shown(ShowCollisionInterior);
	page->requestValue(Collision, CPropValue::fromBool(true));
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_EQ(NLMTLDOC::ShapeCollision, doc->shapes()[shape].Role);
	EXPECT_EQ(exportedBefore - 1, shown(ShowExported)) << window->showAction(ShowExported)->text().toStdString();
	EXPECT_EQ(interiorsBefore + 1, shown(ShowCollisionInterior)) << window->showAction(ShowCollisionInterior)->text().toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_EQ(exportedBefore, shown(ShowExported));
	EXPECT_EQ(interiorsBefore, shown(ShowCollisionInterior));

	// a number: the range of the table, a typed value is one step, a value outside the range is not taken
	NLMTLUI::CSpinner *distMax = qobject_cast<NLMTLUI::CSpinner *>(page->control(LodDistMax));
	ASSERT_TRUE(distMax);
	EXPECT_EQ(0.0, distMax->minimum());
	page->requestValue(LodDistMax, CPropValue::fromFloat(150.f));
	EXPECT_EQ(150.f, doc->nodeProps(node)->value(LodDistMax).asFloat());
	EXPECT_EQ(150.0, distMax->value());
	EXPECT_EQ(1, page->rowState(LodDistMax).Stored);
	QString hint;
	QObject::connect(page, &CNodePage::hint, [&hint](const QString &text) { hint = text; });
	page->requestValue(LodDistMax, CPropValue::fromFloat(-5.f));
	EXPECT_FALSE(hint.isEmpty());
	EXPECT_EQ(150.f, doc->nodeProps(node)->value(LodDistMax).asFloat());

	// stored against default: Reset takes the value out of the file again, and the tooltip says which it is
	page->requestReset(LodDistMax);
	EXPECT_FALSE(doc->nodeProps(node)->state(LodDistMax).Stored);
	EXPECT_EQ(0, page->rowState(LodDistMax).Stored);
	EXPECT_TRUE(page->rowState(LodDistMax).ToolTip.contains("Not stored in the file")) << page->rowState(LodDistMax).ToolTip.toStdString();
	EXPECT_EQ(1000.0, distMax->value());

	// a rule of the dialog: Collision mesh exterior goes with a collision mesh
	ASSERT_FALSE(doc->nodeProps(node)->value(Collision).asBool());
	ASSERT_FALSE(doc->nodeProps(node)->value(CollisionExterior).asBool());
	EXPECT_FALSE(page->rowState(CollisionExterior).Enabled);
	EXPECT_TRUE(page->rowState(CollisionExterior).Reason.contains("switch Collision mesh on first")) << page->rowState(CollisionExterior).Reason.toStdString();
	page->requestValue(Collision, CPropValue::fromBool(true));
	EXPECT_TRUE(page->rowState(CollisionExterior).Enabled);
	doc->undoStack()->undo();

	// a text the file stores otherwise than typed: the field shows it as stored, also when the same text typed again
	// changes nothing
	QLineEdit *instanceName = qobject_cast<QLineEdit *>(page->control(InstanceName));
	ASSERT_TRUE(instanceName);
	const QString typed = QString::fromUtf8("caf\xc3\xa9 \xe6\x97\xa5");
	for (int time = 0; time < 2; ++time)
	{
		const int before = doc->undoStack()->index();
		instanceName->setFocus();
		instanceName->selectAll();
		typeText(instanceName, typed);
		keyClick(instanceName, Qt::Key_Return);
		EXPECT_EQ(before + (time == 0 ? 1 : 0), doc->undoStack()->index()) << "time " << time;
		EXPECT_EQ("caf\xc3\xa9 _", doc->nodeProps(node)->value(InstanceName).asString());
		EXPECT_EQ(QString::fromUtf8("caf\xc3\xa9 _").toStdString(), instanceName->text().toStdString()) << "time " << time;
	}
	// a number typed with more digits than the file keeps (six): as it reads back, also when typed again
	for (int time = 0; time < 2; ++time)
	{
		QLineEdit *field = distMax->lineEdit();
		field->setFocus();
		field->selectAll();
		typeText(field, "1234.5678");
		keyClick(field, Qt::Key_Return);
		const float stored = doc->nodeProps(node)->value(LodDistMax).asFloat();
		EXPECT_NEAR(1234.57, stored, 1e-3) << "time " << time;
		EXPECT_NEAR((double)stored, distMax->value(), 1e-5) << "time " << time;
		EXPECT_EQ("1234.570", field->text().toStdString()) << "time " << time;
	}

	// the instance group: a name that cannot name its file is refused with the reason, the control goes back
	hint.clear();
	page->requestValue(InstanceGroup, CPropValue::fromString("a/b"));
	EXPECT_TRUE(hint.contains("'/'")) << hint.toStdString();
	QComboBox *group = qobject_cast<QComboBox *>(page->control(InstanceGroup));
	ASSERT_TRUE(group);
	EXPECT_EQ(doc->nodeProps(node)->value(InstanceGroup).asString(), group->currentText().toStdString());

	// every rollout open, for the picture
	for (int i = 0; i < page->rolloutStack()->count(); ++i)
		page->rolloutStack()->setOpenUnsaved(page->rolloutStack()->rolloutAt(i), i < 3);
	f.settle(200);
	EXPECT_TRUE(window->grabWindow().save(QString("%1/node_page_mesh.png").arg(reviewNodeDir())));
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	EXPECT_FALSE(doc->isDirty());
}

// Several nodes of a building at once: a light shows the rows of a light, a selection of two kinds says how many of
// its nodes a rollout is about, values that differ show the mixed state, and one edit is one step over the nodes the
// export reads the row on
TEST(CUTMtledNodePage, severalNodesAndKinds)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_cn_smokehouse.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	CNodePage *page = window->nodePage();
	window->setEditPage(CMainWindow::PageNode);

	const quint32 meshA = firstOfKind(doc, NLMTLDOC::SceneNodeMesh);
	const quint32 meshB = firstOfKind(doc, NLMTLDOC::SceneNodeMesh, meshA);
	const quint32 light = firstOfKind(doc, NLMTLDOC::SceneNodeLight);
	ASSERT_NE(0u, meshA);
	ASSERT_NE(0u, meshB);

	// two meshes whose Dist Max differs: the mixed state, then one edit for both
	ASSERT_TRUE(doc->setNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, meshA), LodDistMax, CPropValue::fromFloat(77.f), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, meshB), LodDistMax, CPropValue::fromFloat(88.f), 0, &error)) << error.toStdString();
	f.controller()->selectNodes({ meshA, meshB });
	f.settle(200);
	EXPECT_TRUE(page->nameEdit()->text().startsWith("2 nodes: ")) << page->nameEdit()->text().toStdString();
	NLMTLUI::CSpinner *distMax = qobject_cast<NLMTLUI::CSpinner *>(page->control(LodDistMax));
	ASSERT_TRUE(distMax);
	EXPECT_TRUE(page->rowState(LodDistMax).Mixed);
	EXPECT_EQ(2, page->rowState(LodDistMax).Nodes);
	EXPECT_EQ("(several values)", distMax->lineEdit()->placeholderText().toStdString());
	EXPECT_TRUE(distMax->lineEdit()->text().isEmpty());
	EXPECT_TRUE(page->rowState(LodDistMax).ToolTip.contains("Several values")) << page->rowState(LodDistMax).ToolTip.toStdString();
	const int steps = doc->undoStack()->count();
	page->requestValue(LodDistMax, CPropValue::fromFloat(99.f));
	EXPECT_EQ(steps + 1, doc->undoStack()->count());
	EXPECT_EQ(99.f, doc->nodeProps(meshA)->value(LodDistMax).asFloat());
	EXPECT_EQ(99.f, doc->nodeProps(meshB)->value(LodDistMax).asFloat());
	EXPECT_FALSE(page->rowState(LodDistMax).Mixed);
	EXPECT_EQ(99.0, distMax->value());
	EXPECT_TRUE(doc->undoStack()->undoText().endsWith("on 2 nodes")) << doc->undoStack()->undoText().toStdString();
	// mixed again: the value of the first node typed into the field is an edit of both
	doc->undoStack()->undo();
	f.settle(100);
	ASSERT_TRUE(page->rowState(LodDistMax).Mixed);
	EXPECT_TRUE(distMax->isMixed());
	const int index = doc->undoStack()->index();
	distMax->lineEdit()->setFocus();
	typeText(distMax->lineEdit(), "77");
	keyClick(distMax->lineEdit(), Qt::Key_Return);
	EXPECT_EQ(index + 1, doc->undoStack()->index());
	EXPECT_EQ(77.f, doc->nodeProps(meshA)->value(LodDistMax).asFloat());
	EXPECT_EQ(77.f, doc->nodeProps(meshB)->value(LodDistMax).asFloat());
	EXPECT_FALSE(page->rowState(LodDistMax).Mixed);
	EXPECT_EQ("77.000", distMax->lineEdit()->text().toStdString());
	// a switch that differs: partly checked, a click switches it on for both
	ASSERT_TRUE(doc->setNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, meshA), DontAddToScene, CPropValue::fromBool(!doc->nodeProps(meshB)->value(DontAddToScene).asBool()), 0, &error));
	f.settle(100);
	QCheckBox *dontAdd = qobject_cast<QCheckBox *>(page->control(DontAddToScene));
	ASSERT_TRUE(dontAdd);
	EXPECT_EQ(Qt::PartiallyChecked, dontAdd->checkState());
	dontAdd->click();
	EXPECT_TRUE(doc->nodeProps(meshA)->value(DontAddToScene).asBool());
	EXPECT_TRUE(doc->nodeProps(meshB)->value(DontAddToScene).asBool());
	EXPECT_EQ(Qt::Checked, dontAdd->checkState());

	// the values a node stores of rows the export does not read on it: the last line of the page, the list, Remove
	ASSERT_NE(0u, light) << file.toStdString() << " has a light";
	// (the dialog of the plugin wrote every entry on every node it was confirmed for: the light stores Dist Max)
	ASSERT_TRUE(doc->nodeProps(light)->state(LodDistMax).Stored);
	{
		f.controller()->selectNodes(std::vector<quint32>(1, light));
		f.settle(200);
		EXPECT_TRUE(page->control(LightGroup) != nullptr);
		EXPECT_TRUE(page->control(RealtimeLight) != nullptr);
		EXPECT_TRUE(page->control(LodDistMax) == nullptr);
		EXPECT_TRUE(page->control(Vegetable) == nullptr);
		EXPECT_EQ("Instance|Lighting|Animation", page->rolloutTitles().join("|").toStdString());
		EXPECT_TRUE(page->unreadLabel()->isVisibleTo(page));
		EXPECT_TRUE(page->unreadLabel()->text().contains("no effect on a light")) << page->unreadLabel()->text().toStdString();
		page->unreadButton()->click();
		QPushButton *remove = page->unreadList()->findChild<QPushButton *>("nodeUnreadRemove:lod.dist_max");
		ASSERT_TRUE(remove);
		EXPECT_TRUE(remove->isEnabled()) << remove->toolTip().toStdString();
		remove->click();
		EXPECT_FALSE(doc->nodeProps(light)->state(LodDistMax).Stored);
		EXPECT_TRUE(page->unreadList()->findChild<QPushButton *>("nodeUnreadRemove:lod.dist_max") == nullptr);
		doc->undoStack()->undo();
		// a Remove that would change nothing is not offered: a part of an entry of several properties, at its default
		for (QPushButton *button : page->unreadList()->findChildren<QPushButton *>())
		{
			const TNodeProp prop = findNodeProp(button->objectName().section(':', 1).toStdString());
			ASSERT_NE(NodePropCount, prop) << button->objectName().toStdString();
			const bool kept = nodePropDesc(prop).MaxMask != 0 && doc->nodeProps(light)->value(prop) == nodePropDefault(prop);
			EXPECT_EQ(!kept, button->isEnabled()) << nodePropDesc(prop).Key << ": " << button->toolTip().toStdString();
			if (kept)
				EXPECT_TRUE(button->toolTip().contains("cannot take it out alone")) << button->toolTip().toStdString();
		}
		page->unreadButton()->click();

		// the File set of the lighting follows the switches of the light (a directional light lights in realtime as the sun)
		CLightingController *lighting = window->lighting();
		const std::string lightName = doc->sceneNode(light)->Name.toStdString();
		const auto fileLight = [&]() -> const SLight * {
			for (const SLight &l : lighting->lighting().Lights)
				if (l.Set == LightSetFile && l.Name == lightName)
					return &l;
			return nullptr;
		};
		ASSERT_TRUE(fileLight()) << lightName;
		const bool realtime = fileLight()->Realtime;
		const TNodeProp lightSwitch = fileLight()->Kind == LightDirectional && fileLight()->Decoded ? SunLight : RealtimeLight;
		page->requestValue(lightSwitch, CPropValue::fromBool(!doc->nodeProps(light)->value(lightSwitch).asBool()));
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		f.settle(100);
		ASSERT_TRUE(fileLight()) << lightName;
		EXPECT_EQ(!realtime, fileLight()->Realtime) << nodePropDesc(lightSwitch).Key;
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		f.settle(100);
		ASSERT_TRUE(fileLight()) << lightName;
		EXPECT_EQ(realtime, fileLight()->Realtime);

		for (int i = 0; i < page->rolloutStack()->count(); ++i)
			page->rolloutStack()->setOpenUnsaved(page->rolloutStack()->rolloutAt(i), true);
		f.settle(200);
		EXPECT_TRUE(window->grabWindow().save(QString("%1/node_page_light.png").arg(reviewNodeDir())));

		// a mesh and a light: the rollout of the lights is about one of the two nodes
		f.controller()->selectNodes({ meshA, light });
		f.settle(200);
		EXPECT_TRUE(page->control(LightGroup) != nullptr);
		EXPECT_TRUE(page->control(LodDistMax) != nullptr);
		EXPECT_EQ(1, page->rowState(LightGroup).Nodes);
		EXPECT_EQ(1, page->rowState(LodDistMax).Nodes);
		EXPECT_EQ("2 kinds", page->kindLabel()->text().toStdString());
		// Reset of a caption takes the row out of the nodes its tooltip counts: the mesh, not the light, which lists it
		// among the properties without effect
		ASSERT_TRUE(doc->nodeProps(meshA)->state(LodDistMax).Stored);
		QString why;
		EXPECT_TRUE(page->resetChanges(LodDistMax, why)) << why.toStdString();
		page->requestReset(LodDistMax);
		EXPECT_FALSE(doc->nodeProps(meshA)->state(LodDistMax).Stored);
		EXPECT_TRUE(doc->nodeProps(light)->state(LodDistMax).Stored) << "the reset took the row out of the light too";
		EXPECT_FALSE(page->resetChanges(LodDistMax, why));
		EXPECT_TRUE(why.contains("Nothing is stored")) << why.toStdString();
		doc->undoStack()->undo();

		// Reset of a row the file keeps in one entry with others, at its default: not offered, and why
		f.controller()->selectNodes(std::vector<quint32>(1, meshA));
		f.settle(200);
		ASSERT_TRUE(doc->setNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, meshA), AccelDynamicPortal, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->resetNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, meshA), AccelDynamicPortal, &error)) << error.toStdString();
		f.settle(100);
		ASSERT_TRUE(doc->nodeProps(meshA)->state(AccelDynamicPortal).Stored);
		EXPECT_EQ(1, page->rowState(AccelDynamicPortal).Stored);
		EXPECT_FALSE(page->resetChanges(AccelDynamicPortal, why));
		EXPECT_TRUE(why.contains("cannot take it out alone")) << why.toStdString();
		const int before = doc->undoStack()->count();
		page->requestReset(AccelDynamicPortal);
		EXPECT_EQ(before, doc->undoStack()->count());
	}
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	EXPECT_FALSE(doc->isDirty());
}

// The LOD list of a tree: its names, a LOD taken out and put back with Add Selected, and the page of the list used
// last (the Scene panel: Node; the Materials panel: Material)
TEST(CUTMtledNodePage, theLodListAndThePageOfTheListUsed)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	CNodePage *page = window->nodePage();
	const quint32 tree = nodeNamed(doc, "FY_S2_palmtree_A");
	const quint32 lod = nodeNamed(doc, "FY_S2_palmtreeA_X");
	ASSERT_NE(0u, tree);
	ASSERT_NE(0u, lod);

	// a click in the Scene panel shows the Node page, the switch of the header and the menu show the other
	EXPECT_EQ(CMainWindow::PageMaterial, window->editPage());
	emit window->scenePanel()->nodesSelected(std::vector<quint32>(1, tree));
	f.settle(200);
	EXPECT_EQ(CMainWindow::PageNode, window->editPage());
	window->editPageAction(CMainWindow::PageMaterial)->trigger();
	EXPECT_EQ(CMainWindow::PageMaterial, window->editPage());
	window->editPageAction(CMainWindow::PageNode)->trigger();
	EXPECT_EQ(CMainWindow::PageNode, window->editPage());
	// their keys, which the tooltips name (no key of the view has them: CUTMtledNavCube checks every key)
	const QKeySequence nodeKey(Qt::CTRL | Qt::SHIFT | Qt::Key_N), materialKey(Qt::CTRL | Qt::SHIFT | Qt::Key_M);
	EXPECT_EQ(nodeKey, window->editPageAction(CMainWindow::PageNode)->shortcut());
	EXPECT_EQ(materialKey, window->editPageAction(CMainWindow::PageMaterial)->shortcut());
	EXPECT_TRUE(window->editPageAction(CMainWindow::PageNode)->toolTip().contains(nodeKey.toString(QKeySequence::NativeText)))
	    << window->editPageAction(CMainWindow::PageNode)->toolTip().toStdString();
	EXPECT_TRUE(window->editPageAction(CMainWindow::PageMaterial)->toolTip().contains(materialKey.toString(QKeySequence::NativeText)))
	    << window->editPageAction(CMainWindow::PageMaterial)->toolTip().toStdString();

	QListWidget *list = page->control(LodNames) ? page->control(LodNames)->findChild<QListWidget *>("lodList") : nullptr;
	QPushButton *add = page->control(LodNames) ? page->control(LodNames)->findChild<QPushButton *>("lodAdd") : nullptr;
	QPushButton *remove = page->control(LodNames) ? page->control(LodNames)->findChild<QPushButton *>("lodRemove") : nullptr;
	ASSERT_TRUE(list && add && remove);
	ASSERT_EQ(1, list->count());
	EXPECT_EQ("FY_S2_palmtreeA_X", list->item(0)->text().toStdString());
	EXPECT_FALSE(add->isEnabled());
	// a name no node has is marked on that name alone
	{
		std::vector<std::string> names = doc->nodeProps(tree)->value(LodNames).asStringList();
		names.push_back("no_such_node");
		ASSERT_TRUE(doc->setNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(names), 0, &error)) << error.toStdString();
		f.settle(100);
		ASSERT_EQ(2, list->count());
		EXPECT_FALSE(list->item(0)->data(Qt::ForegroundRole).isValid()) << "a name without a problem is marked";
		EXPECT_TRUE(list->item(0)->toolTip().isEmpty()) << list->item(0)->toolTip().toStdString();
		EXPECT_TRUE(list->item(1)->data(Qt::ForegroundRole).isValid());
		EXPECT_TRUE(list->item(1)->toolTip().contains("'no_such_node'")) << list->item(1)->toolTip().toStdString();
		// a warning, in the color of one in the tooltip of the row as well
		const QString tip = page->rowState(LodNames).ToolTip;
		EXPECT_TRUE(tip.contains("'no_such_node'")) << tip.toStdString();
		EXPECT_TRUE(tip.contains(NLMTLUI::severityColour(page->palette(), NLMTLUI::TSeverity::Warning).name())) << tip.toStdString();
		EXPECT_FALSE(tip.contains(NLMTLUI::severityColour(page->palette(), NLMTLUI::TSeverity::Error).name())) << tip.toStdString();
		doc->undoStack()->undo();
		f.settle(100);
		ASSERT_EQ(1, list->count());
	}
	list->setCurrentRow(0);
	remove->click();
	EXPECT_TRUE(doc->nodeProps(tree)->value(LodNames).asStringList().empty());
	EXPECT_EQ(0, list->count());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	// the LOD node is a node of its own now, with a shape of its own in the view
	EXPECT_EQ(NLMTLDOC::NoSceneNode, doc->sceneNode(lod)->LodOf);
	EXPECT_FALSE(f.controller()->activeDocument()->scene()->viewNodes(lod, false).isEmpty());

	// the tree first, the LOD mesh after it: Add Selected
	f.controller()->selectNodes({ tree, lod });
	f.settle(200);
	list = page->control(LodNames)->findChild<QListWidget *>("lodList");
	add = page->control(LodNames)->findChild<QPushButton *>("lodAdd");
	ASSERT_TRUE(list && add);
	EXPECT_TRUE(add->isEnabled()) << add->toolTip().toStdString();
	add->click();
	ASSERT_EQ(1u, doc->nodeProps(tree)->value(LodNames).asStringList().size());
	EXPECT_EQ("FY_S2_palmtreeA_X", doc->nodeProps(tree)->value(LodNames).asStringList()[0]);
	EXPECT_TRUE(doc->nodeProps(lod)->value(LodNames).asStringList().empty());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_EQ((NLMTLDOC::TSceneNodeId)tree, doc->sceneNode(lod)->LodOf);

	f.controller()->selectNodes(std::vector<quint32>(1, tree));
	f.settle(200);
	EXPECT_TRUE(window->grabWindow().save(QString("%1/node_page_lod_list.png").arg(reviewNodeDir())));
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	EXPECT_FALSE(doc->isDirty());
}

// The name field of the Node page renames one node of a .max file: Enter takes the name as one undo step that the LOD list
// naming the node follows, the Scene panel marks the node and the view names its shape so; Esc gives the name back; a
// refusal is said in the status bar and the field shows the name the node has; several nodes have no name to type. A rename
// that changes more for the export than the name is asked first, with what it changes, and not made when the answer is no;
// one that changes nothing else is not asked. The name filter of the Scene panel follows a rename
TEST(CUTMtledNodePage, theNameFieldRenamesANode)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	CNodePage *page = window->nodePage();
	const quint32 tree = nodeNamed(doc, "FY_S2_palmtree_A");
	const quint32 lod = nodeNamed(doc, "FY_S2_palmtreeA_X");
	ASSERT_NE(0u, tree);
	ASSERT_NE(0u, lod);
	window->setEditPage(CMainWindow::PageNode);
	QString hint;
	QObject::connect(page, &CNodePage::hint, [&hint](const QString &text) { hint = text; });
	QLineEdit *name = page->nameEdit();
	// the question before a rename that changes more than a name: what it was asked with, and the answer of the test
	struct
	{
		int Count = 0;
		QString From, To;
		QStringList Consequences;
		bool Answer = true;
	} asked;
	page->setRenameQuestion([&asked](const QString &from, const QString &to, const QStringList &consequences) {
		++asked.Count;
		asked.From = from;
		asked.To = to;
		asked.Consequences = consequences;
		return asked.Answer;
	});

	f.controller()->selectNodes(std::vector<quint32>(1, lod));
	f.settle(200);
	EXPECT_EQ("FY_S2_palmtreeA_X", name->text().toStdString());
	EXPECT_FALSE(name->isReadOnly()) << name->toolTip().toStdString();
	EXPECT_TRUE(name->toolTip().contains("press Enter to rename it")) << name->toolTip().toStdString();
	EXPECT_TRUE(name->toolTip().contains("asks first")) << name->toolTip().toStdString();
	// Of the rename of this mesh, a LOD that gives no file, the one thing to say is that another file may show it as an XRef
	// object: the editor says that of every such node and computes it from nothing of this file. The tooltip of the field
	// says it, the check of the rename gives it, and the page does not ask. Typed and Enter: one step, and the LOD list of
	// the tree follows
	EXPECT_TRUE(name->toolTip().contains("as an XRef object")) << name->toolTip().toStdString();
	{
		QString why;
		QStringList consequences;
		ASSERT_TRUE(page->scene()->checkRenameNode(lod, "tree_lod1", why, nullptr, &consequences)) << why.toStdString();
		ASSERT_EQ(1, consequences.size()) << consequences.join("\n").toStdString();
		EXPECT_TRUE(consequences[0].startsWith("Another file can show 'FY_S2_palmtreeA_X' as an XRef object")) << consequences[0].toStdString();
	}
	asked.Answer = false;
	name->setFocus();
	name->selectAll();
	typeText(name, "tree_lod1");
	keyClick(name, Qt::Key_Return);
	EXPECT_EQ(0, asked.Count) << "a rename that changes nothing of this file for the export but the name was asked about";
	EXPECT_EQ(1, doc->undoStack()->count());
	EXPECT_EQ("Rename 'FY_S2_palmtreeA_X' to 'tree_lod1' (and in 1 LOD list)", doc->undoStack()->undoText().toStdString());
	EXPECT_EQ("tree_lod1", doc->sceneNode(lod)->Name.toStdString());
	EXPECT_EQ("tree_lod1", name->text().toStdString());
	EXPECT_EQ(std::vector<std::string>(1, "tree_lod1"), doc->nodeProps(tree)->value(LodNames).asStringList());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	// the Scene panel: the new name, marked until a save
	CSceneTreeModel *model = window->scenePanel()->model();
	EXPECT_EQ("tree_lod1 *", model->data(model->indexOfNode(lod), Qt::DisplayRole).toString().toStdString());
	EXPECT_TRUE(model->data(model->indexOfNode(lod), Qt::ToolTipRole).toString().contains("renamed")) << model->data(model->indexOfNode(lod), Qt::ToolTipRole).toString().toStdString();
	// Esc gives the name back, nothing changes
	name->setFocus();
	name->selectAll();
	typeText(name, "dropped");
	keyClick(name, Qt::Key_Escape);
	EXPECT_EQ("tree_lod1", name->text().toStdString());
	EXPECT_EQ(1, doc->undoStack()->count());
	// a refusal: the status bar says why, the field shows the name the node has
	hint.clear();
	name->setFocus();
	name->selectAll();
	typeText(name, "fy_s2_palmtree_a");
	keyClick(name, Qt::Key_Return);
	EXPECT_TRUE(hint.contains("Another node of the scene is named 'FY_S2_palmtree_A'")) << hint.toStdString();
	EXPECT_TRUE(window->statusBar()->currentMessage().contains("Another node of the scene is named")) << window->statusBar()->currentMessage().toStdString();
	EXPECT_EQ("tree_lod1", name->text().toStdString());
	EXPECT_EQ(1, doc->undoStack()->count());
	EXPECT_EQ(0, asked.Count) << "a name that is refused is not asked about";
	// a name typed for one node is not taken for another one selected meanwhile
	name->setFocus();
	name->selectAll();
	typeText(name, "typed_for_the_lod");
	f.controller()->selectNodes(std::vector<quint32>(1, tree));
	f.settle(100);
	EXPECT_EQ("FY_S2_palmtree_A", name->text().toStdString());
	keyClick(name, Qt::Key_Return);
	EXPECT_EQ(1, doc->undoStack()->count());
	f.controller()->selectNodes(std::vector<quint32>(1, lod));
	f.settle(100);

	// the tree: its LOD list shows the new name, and its shape in the view takes the tree's new name
	f.controller()->selectNodes(std::vector<quint32>(1, tree));
	f.settle(200);
	QListWidget *list = page->control(LodNames) ? page->control(LodNames)->findChild<QListWidget *>("lodList") : nullptr;
	ASSERT_TRUE(list);
	ASSERT_EQ(1, list->count());
	EXPECT_EQ("tree_lod1", list->item(0)->text().toStdString());
	// the rename of the tree changes more for the export of this file than a name, the file of its shape: asked first, with
	// that and, last, that another file may show the tree as an XRef object; not made when the answer is no, and the field
	// shows the name the node has
	EXPECT_FALSE(page->requestRename("palm_tree"));
	EXPECT_EQ(1, asked.Count);
	EXPECT_EQ("FY_S2_palmtree_A", asked.From.toStdString());
	EXPECT_EQ("palm_tree", asked.To.toStdString());
	ASSERT_EQ(2, asked.Consequences.size()) << asked.Consequences.join("\n").toStdString();
	EXPECT_TRUE(asked.Consequences[0].contains("'palm_tree.shape' in place of 'fy_s2_palmtree_a.shape' (its shape)")) << asked.Consequences[0].toStdString();
	EXPECT_TRUE(asked.Consequences[1].startsWith("Another file can show 'FY_S2_palmtree_A' as an XRef object")) << asked.Consequences[1].toStdString();
	EXPECT_EQ(("Rename 'FY_S2_palmtree_A' to 'palm_tree'? The export changes with the name:\n\n- " + asked.Consequences[0] + "\n\n- " + asked.Consequences[1]).toStdString(),
	    CNodePage::renameQuestionText(asked.From, asked.To, asked.Consequences).toStdString());
	EXPECT_EQ(1, doc->undoStack()->count());
	EXPECT_EQ("FY_S2_palmtree_A", doc->sceneNode(tree)->Name.toStdString());
	EXPECT_EQ("FY_S2_palmtree_A", name->text().toStdString());
	// with the answer yes it is made
	asked.Answer = true;
	EXPECT_TRUE(page->requestRename("palm_tree"));
	EXPECT_EQ(2, asked.Count);
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_EQ("palm_tree", name->text().toStdString());
	bool shown = false;
	for (const std::pair<quint32, QString> &node : f.controller()->scene()->shownNodes())
		shown = shown || node.second == "palm_tree";
	EXPECT_TRUE(shown) << "the view does not name the shape of the tree after its new name";
	EXPECT_TRUE(page->exportLabel()->text().startsWith("Export: a shape")) << page->exportLabel()->text().toStdString();

	// a rename that changes nothing of this file for the export but the name, and the references that follow it, is not
	// asked: the pivot of the radial normals of the tree, a helper, which another file may show as an XRef object too
	const quint32 pivot = nodeNamed(doc, "Dummy01");
	ASSERT_NE(0u, pivot);
	f.controller()->selectNodes(std::vector<quint32>(1, pivot));
	f.settle(200);
	EXPECT_TRUE(page->requestRename("pivot01"));
	EXPECT_EQ(2, asked.Count);
	EXPECT_EQ("pivot01", doc->sceneNode(pivot)->Name.toStdString());

	// the name filter of the Scene panel follows a rename: a node renamed out of the filter leaves the rows, and is back with
	// the name it had; the selection of the scene is shown on the rows made again
	CScenePanel *panel = window->scenePanel();
	f.controller()->selectNodes(std::vector<quint32>(1, lod));
	f.settle(200);
	panel->setFilter("tree_lod");
	EXPECT_TRUE(model->indexOfNode(lod).isValid());
	EXPECT_FALSE(model->indexOfNode(pivot).isValid());
	EXPECT_TRUE(page->requestRename("far_palm"));
	EXPECT_FALSE(model->indexOfNode(lod).isValid()) << "a node renamed out of the name filter is still listed";
	doc->undoStack()->undo();
	EXPECT_TRUE(model->indexOfNode(lod).isValid()) << "a node with a name of the name filter again is not listed";
	EXPECT_TRUE(panel->selectedNodes() == std::vector<quint32>(1, lod)) << "the rows made again do not show the selection of the scene";
	panel->setFilter("far_");
	EXPECT_FALSE(model->indexOfNode(lod).isValid());
	doc->undoStack()->redo();
	EXPECT_TRUE(model->indexOfNode(lod).isValid()) << "a node renamed into the name filter is not listed";
	panel->setFilter(QString());

	// several nodes: the field has no name to take
	f.controller()->selectNodes({ tree, lod });
	f.settle(200);
	EXPECT_TRUE(name->isReadOnly());
	EXPECT_TRUE(name->text().startsWith("2 nodes")) << name->text().toStdString();
	EXPECT_TRUE(window->grabWindow().save(QString("%1/node_page_renamed.png").arg(reviewNodeDir())));
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	EXPECT_FALSE(doc->isDirty());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(200);
	EXPECT_EQ("FY_S2_palmtree_A", model->data(model->indexOfNode(tree), Qt::DisplayRole).toString().toStdString());
}

// A node of a model file on the Node page: the rows of its kind as for a node of a .max file, a row the export of a
// model file does not read with its caption marked and the reason in its tooltip, the header saying that there are such
// rows, an edit through the control of a row that the words of the node follow, and a save
TEST(CUTMtledNodePage, aNodeOfAGltfModel)
{
	CEditorFixture f;
	QString error;
	f.Project.writeGltfModel("props/quads.gltf");
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open("props/quads.gltf", error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	CNodePage *page = window->nodePage();
	ASSERT_TRUE(doc->capabilities().CanEditNodeProps);
	const quint32 node = nodeNamed(doc, "Left");
	ASSERT_NE(0u, node);
	f.controller()->selectNodes(std::vector<quint32>(1, node));
	window->setEditPage(CMainWindow::PageNode);
	f.settle(300);
	EXPECT_EQ("Left", page->nameEdit()->text().toStdString());
	// a model binds its nodes by their names: the name is read-only, and says why
	EXPECT_TRUE(page->nameEdit()->isReadOnly());
	EXPECT_TRUE(page->nameEdit()->toolTip().contains("by their names")) << page->nameEdit()->toolTip().toStdString();
	EXPECT_EQ("LOD & MRM|Accelerator|Instance|Lighting|LMC|Vegetable|VertexProgram|Misc|Animation", page->rolloutTitles().join("|").toStdString());
	ASSERT_TRUE(page->control(DontExport) != nullptr);
	ASSERT_TRUE(page->control(LodDistMax) != nullptr);
	EXPECT_TRUE(page->control(LightGroup) == nullptr);

	// the switch the export of a model file reads: no note; a row it does not read: the note, in the tooltip too, and
	// the header counts such rows
	const CNodePage::SRowState flag = page->rowState(DontExport);
	EXPECT_TRUE(flag.Enabled) << flag.Reason.toStdString();
	EXPECT_TRUE(flag.Note.isEmpty()) << flag.Note.toStdString();
	const CNodePage::SRowState distance = page->rowState(LodDistMax);
	EXPECT_TRUE(distance.Enabled) << distance.Reason.toStdString();
	EXPECT_TRUE(distance.Note.contains("reads this property for neither")) << distance.Note.toStdString();
	EXPECT_TRUE(distance.ToolTip.contains("reads this property for neither")) << distance.ToolTip.toStdString();
	EXPECT_TRUE(page->rowState(Collision).Note.contains("writes no collision mesh")) << page->rowState(Collision).Note.toStdString();
	EXPECT_TRUE(page->messageText().contains("the export of this file does not follow a change of them")) << page->messageText().toStdString();
	// nothing was changed yet: good to know, and no mark on the tab of the page
	EXPECT_EQ(ProblemInformation, page->noticeLevel());
	EXPECT_EQ(ProblemInformation, page->noteList()->lineLevel(0)) << page->noteList()->lines().join("; ").toStdString();

	// the click on Don't export: one undo step, the words of the node follow, and the save writes it
	QCheckBox *dontExport = qobject_cast<QCheckBox *>(page->control(DontExport));
	ASSERT_TRUE(dontExport);
	EXPECT_FALSE(dontExport->isChecked());
	const int steps = doc->undoStack()->count();
	dontExport->click();
	EXPECT_EQ(steps + 1, doc->undoStack()->count());
	EXPECT_TRUE(doc->nodeProps(node)->value(DontExport).asBool());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_TRUE(dontExport->isChecked());
	EXPECT_TRUE(page->exportLabel()->text().contains("flagged not to export")) << page->exportLabel()->text().toStdString();
	EXPECT_FALSE(f.controller()->activeDocument()->scene()->nodeDraws(node, ShowExportedOnly));
	EXPECT_EQ(ProblemWarning, page->noticeLevel()) << "the node has an edit";
	// the Scene panel marks the node whose properties have unsaved edits, and no other
	CSceneTreeModel *tree = window->scenePanel()->model();
	const quint32 other = nodeNamed(doc, "Right");
	ASSERT_NE(0u, other);
	EXPECT_EQ("Left *", tree->data(tree->indexOfNode(node), Qt::DisplayRole).toString().toStdString());
	EXPECT_TRUE(tree->data(tree->indexOfNode(node), Qt::ToolTipRole).toString().contains("unsaved edits"));
	EXPECT_EQ("Right", tree->data(tree->indexOfNode(other), Qt::DisplayRole).toString().toStdString());
	EXPECT_TRUE(window->grabWindow().save(QString("%1/node_page_gltf.png").arg(reviewNodeDir())));
	ASSERT_EQ(NLMTLDOC::SaveOk, doc->save(NLMTLDOC::SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_FALSE(doc->isDirty());
	EXPECT_FALSE(doc->nodePropsEdited(node));
	f.settle(100);
	EXPECT_EQ("Left", tree->data(tree->indexOfNode(node), Qt::DisplayRole).toString().toStdString());
	EXPECT_FALSE(tree->data(tree->indexOfNode(node), Qt::ToolTipRole).toString().contains("unsaved edits"));
	EXPECT_EQ(ProblemInformation, page->noticeLevel()) << "the file holds the edit";
	EXPECT_TRUE(page->messageText().contains("the export of this file does not follow a change of them")) << page->messageText().toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_FALSE(dontExport->isChecked());
	EXPECT_TRUE(page->exportLabel()->text().startsWith("Export: a shape")) << page->exportLabel()->text().toStdString();
	EXPECT_TRUE(doc->nodePropsEdited(node));
	EXPECT_EQ("Left *", tree->data(tree->indexOfNode(node), Qt::DisplayRole).toString().toStdString()) << "the file holds the switch: its undo is an unsaved edit";
}

// The three levels of a wind tree value have no caption of their own: the name of the value above them takes the
// levels the nodes store out of the file together, as one undo step
TEST(CUTMtledNodePage, theLevelsOfAWindTreeValueAreResetTogether)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	CNodePage *page = f.window()->nodePage();
	const quint32 node = nodeNamed(doc, "FY_Acc_Table_B_1");
	ASSERT_NE(0u, node);
	f.controller()->selectNodes(std::vector<quint32>(1, node));
	f.window()->setEditPage(CMainWindow::PageNode);
	f.settle(300);
	ASSERT_TRUE(page->control(WindFrequency0) != nullptr);
	ASSERT_TRUE(page->levelsLabel(WindFrequency0) != nullptr);
	EXPECT_TRUE(page->levelsLabel(WindFrequency1) == nullptr) << "one name for the three levels";
	// two of the levels given a value of their own
	const auto other = [doc, node](TNodeProp prop, sint32 step) {
		// (a level is a whole number from 0 to 100)
		const sint32 value = doc->nodeProps(node)->value(prop).asInt() + step;
		return CPropValue::fromInt(value > (sint32)nodePropDesc(prop).Max ? (sint32)nodePropDesc(prop).Min + step : value);
	};
	page->requestValue(WindFrequency0, other(WindFrequency0, 7));
	page->requestValue(WindFrequency2, other(WindFrequency2, 3));
	const NLMTLDOC::CNodePropValues before = *doc->nodeProps(node);
	ASSERT_TRUE(before.state(WindFrequency0).Stored);
	ASSERT_TRUE(before.state(WindFrequency2).Stored);
	const int steps = doc->undoStack()->count();
	EXPECT_TRUE(page->requestLevelsReset(WindFrequency0));
	EXPECT_EQ(steps + 1, doc->undoStack()->count()) << "the three levels are one step";
	for (uint level = 0; level < 3; ++level)
		EXPECT_FALSE(doc->nodeProps(node)->state((TNodeProp)((uint)WindFrequency0 + level)).Stored) << level;
	EXPECT_EQ(0, page->rowState(WindFrequency0).Stored);
	// nothing is stored any more: nothing to do, and no step
	EXPECT_FALSE(page->requestLevelsReset(WindFrequency0));
	EXPECT_EQ(steps + 1, doc->undoStack()->count());
	doc->undoStack()->undo();
	EXPECT_TRUE(*doc->nodeProps(node) == before);
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	EXPECT_FALSE(doc->isDirty());
}

// The note of Export animated materials on the Node page follows the material the node shows: with the switch off on a node whose
// material exports its texture matrix and has keys on its placement (the growth of the aura of the graphics folder), the row says
// that the texture animation does not play on the node, and its caption has the color of a note; an edit of the material that takes
// its texture matrix out takes the note away at once, its undo gives it back, and the switch on again takes it away
TEST(CUTMtledNodePage, theNoteOfExportAnimatedMaterialsFollowsTheMaterial)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "sfx/3dsmax_projects/aura_divinity_growth.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	CMainWindow *window = f.window();
	CNodePage *page = window->nodePage();
	window->setEditPage(CMainWindow::PageNode);
	const quint32 node = nodeNamed(doc, "aura_divinity_growth01");
	ASSERT_NE(0u, node);
	f.controller()->selectNodes(std::vector<quint32>(1, node));
	f.settle(300);
	ASSERT_TRUE(page->control(AnimatedMaterials) != nullptr);
	EXPECT_TRUE(page->rowState(AnimatedMaterials).Consequence.isEmpty()) << page->rowState(AnimatedMaterials).Consequence.toStdString();
	// the material that exports its texture matrix
	NLMTLDOC::TNodeId animated = NLMTLDOC::NoNode;
	std::vector<NLMTLDOC::TNodeId> pending(1, doc->sceneNode(node)->Material);
	while (!pending.empty() && animated == NLMTLDOC::NoNode)
	{
		const NLMTLDOC::CMaterialNode *m = doc->node(pending.back());
		pending.pop_back();
		if (!m)
			continue;
		for (const NLMTLDOC::SSubSlot &sub : m->subSlots())
			pending.push_back(sub.Child);
		if (m->kind() == NLMTLDOC::NodeNel && m->params().bExportTextureMatrix)
			animated = m->id();
	}
	ASSERT_NE(NLMTLDOC::NoNode, animated);

	page->requestValue(AnimatedMaterials, CPropValue::fromBool(false));
	f.settle(100);
	EXPECT_TRUE(page->rowState(AnimatedMaterials).Consequence.contains("does not play on this node until Export animated materials is on"))
	    << page->rowState(AnimatedMaterials).Consequence.toStdString();
	EXPECT_TRUE(page->rowState(AnimatedMaterials).ToolTip.contains(QString("The texture animation of '%1'").arg(doc->node(animated)->name())))
	    << page->rowState(AnimatedMaterials).ToolTip.toStdString();
	// the material no longer exports its texture matrix: no note
	ASSERT_TRUE(doc->setParam(animated, NLMTL::CParamKey(NLMTL::P_bExportTextureMatrix), NLMTL::CParamValue::fromBool(false), 0, &error)) << error.toStdString();
	f.settle(100);
	EXPECT_TRUE(page->rowState(AnimatedMaterials).Consequence.isEmpty()) << page->rowState(AnimatedMaterials).Consequence.toStdString();
	doc->undoStack()->undo();
	f.settle(100);
	EXPECT_FALSE(page->rowState(AnimatedMaterials).Consequence.isEmpty()) << "the undo of the material gives the note back";
	doc->undoStack()->undo();
	f.settle(100);
	EXPECT_TRUE(page->rowState(AnimatedMaterials).Consequence.isEmpty()) << page->rowState(AnimatedMaterials).Consequence.toStdString();
	EXPECT_FALSE(doc->isDirty());
}

// The note of Export animated materials is what the export makes of the value of the row, which the export follows: the row has it as
// a consequence, its caption is underlined and the header of the page says so in a line of its own, and nothing says that the export
// does not follow the row. With the second node of the file selected too, which shows the same material with the switch off: the
// note both have. With the switch of the first on again, which takes its note away: the row says that the note differs and names
// the node that has it, whichever node is selected first
TEST(CUTMtledNodePage, theNoteOfExportAnimatedMaterialsIsAConsequenceAndDiffersBetweenNodes)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "sfx/3dsmax_projects/aura_divinity_growth.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	CMainWindow *window = f.window();
	CNodePage *page = window->nodePage();
	window->setEditPage(CMainWindow::PageNode);
	const quint32 node = nodeNamed(doc, "aura_divinity_growth01");
	const quint32 other = nodeNamed(doc, "aura_divinity_growth02");
	ASSERT_NE(0u, node);
	ASSERT_NE(0u, other);
	ASSERT_TRUE(doc->nodeProps(node)->value(AnimatedMaterials).asBool());
	ASSERT_FALSE(doc->nodeProps(other)->value(AnimatedMaterials).asBool());
	f.controller()->selectNodes(std::vector<quint32>(1, node));
	f.settle(300);
	page->requestValue(AnimatedMaterials, CPropValue::fromBool(false));
	f.settle(100);
	const QString own = page->rowState(AnimatedMaterials).Consequence;
	ASSERT_TRUE(own.contains("does not play on this node until Export animated materials is on")) << own.toStdString();
	EXPECT_TRUE(page->rowState(AnimatedMaterials).Note.isEmpty()) << "the export follows the row: " << page->rowState(AnimatedMaterials).Note.toStdString();
	EXPECT_FALSE(page->messageText().contains("does not follow a change")) << page->messageText().toStdString();
	EXPECT_TRUE(page->messageText().contains("One property shown here has its caption underlined: the export follows a change of it"))
	    << page->messageText().toStdString();
	// (the box of a switch is its caption)
	ASSERT_TRUE(page->control(AnimatedMaterials) != nullptr);
	EXPECT_TRUE(page->control(AnimatedMaterials)->font().underline());

	const auto selectTwo = [&](int order) {
		std::vector<quint32> two;
		two.push_back(order == 0 ? other : node);
		two.push_back(order == 0 ? node : other);
		f.controller()->selectNodes(two);
		f.settle(300);
	};
	// both with the switch off and the same material: the note both have
	ASSERT_EQ(own.toStdString(), doc->nodePropConsequence(other, AnimatedMaterials).toStdString());
	for (int order = 0; order < 2; ++order)
	{
		SCOPED_TRACE(order == 0 ? "the second node first" : "the first node first");
		selectTwo(order);
		EXPECT_EQ(2, page->rowState(AnimatedMaterials).Nodes);
		EXPECT_EQ(own.toStdString(), page->rowState(AnimatedMaterials).Consequence.toStdString());
	}
	// the first on again: the note of the second alone, said as differing, whichever is first
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->nodeProps(node)->value(AnimatedMaterials).asBool());
	ASSERT_TRUE(doc->nodePropConsequence(node, AnimatedMaterials).isEmpty());
	const QString differs("What the export makes of this value has a note on 1 of the 2 selected nodes: 'aura_divinity_growth02'. Select it alone to read it.");
	for (int order = 0; order < 2; ++order)
	{
		SCOPED_TRACE(order == 0 ? "the node with the note first" : "the node without a note first");
		selectTwo(order);
		EXPECT_EQ(differs.toStdString(), page->rowState(AnimatedMaterials).Consequence.toStdString());
		EXPECT_TRUE(page->rowState(AnimatedMaterials).ToolTip.contains("Select it alone to read it")) << page->rowState(AnimatedMaterials).ToolTip.toStdString();
		EXPECT_TRUE(page->messageText().contains("One property shown here has its caption underlined")) << page->messageText().toStdString();
	}
	f.controller()->selectNodes(std::vector<quint32>(1, other));
	f.settle(300);
	EXPECT_EQ(doc->nodePropConsequence(other, AnimatedMaterials).toStdString(), page->rowState(AnimatedMaterials).Consequence.toStdString());
	EXPECT_FALSE(page->rowState(AnimatedMaterials).Consequence.isEmpty());
}

// The rows of the vertex program and of the wind tree say what the export of each kind of file makes of them, as the property
// table says which rows a process reads. In a .max file the shape process reads them: no note, and the wind tree rows are greyed
// by the rule of the dialog until the vertex program is Wind Tree. In a glTF of the .max converter a wind tree value is built into
// the shape from the node, as in the .max file (its note names no shape, only the outputs the file holds as the conversion wrote
// them, as the table says), while the vertex program is in the data of the conversion: its note says that a change of it is
// refused by the export for the shape of the node. In another model the export reads none of them, which their notes say.
// Before, every wind tree row said that the export of the project did not use its value yet
TEST(CUTMtledNodePage, theRowsOfTheWindTreeSayWhatTheExportOfEachKindOfFileMakesOfThem)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString samples = qEnvironmentVariable("NEL_GLTF_SAMPLE_DIR");
	const QString converted = samples + "/stuff/fyros/decors/vegetations/fy_s3_termitiere_d.max";
	if (samples.isEmpty() || !QFileInfo(converted + "/fy_s3_termitiere_d.gltf").exists())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR with the glTF of fy_s3_termitiere_d.max is needed";
	const QString maxFile = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(maxFile, error)) << error.toStdString();
	QDir().mkpath(f.Project.file("converted"));
	ASSERT_TRUE(QFile::copy(converted + "/fy_s3_termitiere_d.gltf", f.Project.file("converted/fy_s3_termitiere_d.gltf")));
	ASSERT_TRUE(QFile::copy(converted + "/fy_s3_termitiere_d.bin", f.Project.file("converted/fy_s3_termitiere_d.bin")));
	f.Project.writeGltfModel("props/quads.gltf");
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	CMainWindow *window = f.window();
	CNodePage *page = window->nodePage();
	const TNodeProp windRows[] = { WindFrequencyScale, WindDistanceScale, WindFrequency0, WindBias2, WindSpecular };
	const QString unused("does not use this value yet");
	const auto showNode = [&](const QString &file, const char *name) -> NLMTLDOC::CDocument * {
		EXPECT_TRUE(f.open(file, error)) << error.toStdString();
		NLMTLDOC::CDocument *doc = f.document();
		const quint32 node = doc ? nodeNamed(doc, name) : 0;
		EXPECT_NE(0u, node) << name;
		f.controller()->selectNodes(std::vector<quint32>(1, node));
		window->setEditPage(CMainWindow::PageNode);
		f.settle(300);
		return doc;
	};

	{
		SCOPED_TRACE("a .max file");
		NLMTLDOC::CDocument *doc = showNode(maxFile, "FY_Acc_Table_B_1");
		ASSERT_TRUE(doc);
		ASSERT_EQ(0, doc->nodeProps(nodeNamed(doc, "FY_Acc_Table_B_1"))->value(VertexProgram).asInt());
		for (TNodeProp prop : windRows)
		{
			const CNodePage::SRowState row = page->rowState(prop);
			EXPECT_FALSE(row.ToolTip.contains(unused)) << nodePropDesc(prop).Key << ": " << row.ToolTip.toStdString();
			EXPECT_TRUE(row.Note.isEmpty()) << nodePropDesc(prop).Key << ": " << row.Note.toStdString();
			EXPECT_FALSE(row.Enabled) << nodePropDesc(prop).Key << ": the rule of the dialog greys it while the vertex program is not Wind Tree";
			EXPECT_EQ("Read when the vertex program is Wind Tree.", row.Reason.toStdString()) << nodePropDesc(prop).Key;
		}
		EXPECT_TRUE(page->rowState(VertexProgram).Note.isEmpty()) << page->rowState(VertexProgram).Note.toStdString();
		page->requestValue(VertexProgram, CPropValue::fromInt(1));
		f.settle(100);
		for (TNodeProp prop : windRows)
		{
			EXPECT_TRUE(page->rowState(prop).Enabled) << nodePropDesc(prop).Key << ": " << page->rowState(prop).Reason.toStdString();
			EXPECT_FALSE(page->rowState(prop).ToolTip.contains(unused)) << nodePropDesc(prop).Key;
		}
		doc->undoStack()->undo();
	}
	{
		SCOPED_TRACE("a glTF of the converter");
		NLMTLDOC::CDocument *doc = showNode("converted/fy_s3_termitiere_d.gltf", "FY_S3_Termitiere_D");
		ASSERT_TRUE(doc);
		for (TNodeProp prop : windRows)
		{
			ASSERT_TRUE(nodePropBuiltFromGltf(prop));
			const CNodePage::SRowState row = page->rowState(prop);
			EXPECT_FALSE(row.ToolTip.contains(unused)) << nodePropDesc(prop).Key << ": " << row.ToolTip.toStdString();
			// (the shape is built from the node; what the file holds as the conversion wrote it, its instance groups, is said)
			EXPECT_FALSE(row.Note.contains("the shape of this node")) << nodePropDesc(prop).Key << ": " << row.Note.toStdString();
			EXPECT_EQ(doc->nodePropNote(nodeNamed(doc, "FY_S3_Termitiere_D"), prop).toStdString(), row.Note.toStdString());
		}
		ASSERT_FALSE(nodePropBuiltFromGltf(VertexProgram));
		const QString program = page->rowState(VertexProgram).Note;
		EXPECT_TRUE(program.contains("the shape of this node")) << program.toStdString();
		EXPECT_TRUE(program.contains("the export reports an error and does not write")) << program.toStdString();
	}
	{
		SCOPED_TRACE("another model");
		ASSERT_TRUE(showNode("props/quads.gltf", "Left"));
		for (TNodeProp prop : { VertexProgram, WindFrequencyScale, WindSpecular })
		{
			const CNodePage::SRowState row = page->rowState(prop);
			EXPECT_FALSE(row.ToolTip.contains(unused)) << nodePropDesc(prop).Key << ": " << row.ToolTip.toStdString();
			EXPECT_TRUE(row.Note.contains("reads this property for neither")) << nodePropDesc(prop).Key << ": " << row.Note.toStdString();
		}
	}
}

// The note of Export animated materials of a level of a multi-LOD shape follows an assignment to the node with the LOD list: the
// growth of the aura with its second node made a LOD of the first, both showing the keyed material, the level selected on the
// Node page; another material assigned to the first node, the scene tells that the notes of the level may have changed
// (nodeNotesChanged names it, as for an edit of the material of the first node), and the level's note says at once that its
// texture animation does not play there; the assignment undone, the note goes
TEST(CUTMtledNodePage, theNoteOfALevelFollowsAnAssignmentToTheNodeWithTheLodList)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "sfx/3dsmax_projects/aura_divinity_growth.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	CMainWindow *window = f.window();
	CNodePage *page = window->nodePage();
	const quint32 first = nodeNamed(doc, "aura_divinity_growth01");
	const quint32 second = nodeNamed(doc, "aura_divinity_growth02");
	ASSERT_NE(0u, first);
	ASSERT_NE(0u, second);
	const NLMTLDOC::TNodeId keyed = doc->sceneNode(second)->Material;
	ASSERT_EQ(keyed, doc->sceneNode(first)->Material);
	NLMTLDOC::TNodeId other = NLMTLDOC::NoNode, third = NLMTLDOC::NoNode;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		if (id == keyed || doc->node(id)->kind() == NLMTLDOC::NodeMultiSub)
			continue;
		if (other == NLMTLDOC::NoNode)
			other = id;
		else if (third == NLMTLDOC::NoNode)
			third = id;
	}
	ASSERT_NE(NLMTLDOC::NoNode, other) << "the file has no second material";
	ASSERT_NE(NLMTLDOC::NoNode, third) << "the file has no third material";
	ASSERT_TRUE(doc->setNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, first), LodNames,
	    CPropValue::fromStringList(std::vector<std::string>(1, "aura_divinity_growth02")), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(doc->sceneNode(second)->Export & NLMTLDOC::ExportLod);
	f.controller()->selectNodes(std::vector<quint32>(1, second));
	window->setEditPage(CMainWindow::PageNode);
	f.settle(300);
	EXPECT_TRUE(page->rowState(AnimatedMaterials).Note.isEmpty()) << page->rowState(AnimatedMaterials).Note.toStdString();
	QList<quint32> told;
	QObject::connect(f.controller()->activeScene(), &IEditorScene::nodeNotesChanged, page, [&told](const QList<quint32> &nodes) { told += nodes; });
	// another material on the node with the list
	ASSERT_TRUE(doc->assignMaterial(std::vector<NLMTLDOC::TSceneNodeId>(1, first), other, -1, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_TRUE(told.contains(first));
	EXPECT_TRUE(told.contains(second)) << "the notes of the level are not told after the assignment to the node with the list";
	ASSERT_FALSE(doc->nodePropNote(second, AnimatedMaterials).isEmpty());
	EXPECT_EQ(doc->nodePropNote(second, AnimatedMaterials).toStdString(), page->rowState(AnimatedMaterials).Note.toStdString())
	    << "the note of the level is not that of its document after the assignment to the node with the list";
	EXPECT_TRUE(page->messageText().contains("the export of this file does not follow a change of it")) << page->messageText().toStdString();
	// a third material on it: neither the one it had nor the one it has now is the level's, which is told all the same
	told.clear();
	ASSERT_TRUE(doc->assignMaterial(std::vector<NLMTLDOC::TSceneNodeId>(1, first), third, -1, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_TRUE(told.contains(second)) << "the notes of the level are not told after an assignment between two materials it does not show";
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	told.clear();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_TRUE(told.contains(second)) << "the notes of the level are not told after the undo of the assignment";
	EXPECT_TRUE(page->rowState(AnimatedMaterials).Note.isEmpty()) << page->rowState(AnimatedMaterials).Note.toStdString();
}

// What the Export line says of a node, however long the names in it are, leaves the panel at the right its width: the line wraps, a
// long name is cut in it, and the whole of it, with the paths, is the tooltip of the line and of the mark beside it
TEST(CUTMtledNodePage, theExportLineDoesNotWidenThePanel)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const char *files[] = { "stuff/fyros/decors/constructions/fy_cn_sheriff.max", "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max" };
	for (const char *file : files)
	{
		SCOPED_TRACE(file);
		CEditorFixture f;
		QString error;
		ASSERT_TRUE(f.start(error, false)) << error.toStdString();
		if (!f.viewReady())
			GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
		ASSERT_TRUE(f.openFile(corpusGraphics() + "/" + file, error)) << error.toStdString();
		CMainWindow *window = f.window();
		NLMTLDOC::CDocument *doc = f.document();
		CNodePage *page = window->nodePage();
		window->setEditPage(CMainWindow::PageNode);
		int width = 0;
		uint particles = 0;
		for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		{
			const NLMTLDOC::SSceneNode *node = doc->sceneNode(id);
			SCOPED_TRACE(node->Name.toStdString());
			f.controller()->selectNodes(std::vector<quint32>(1, (quint32)id));
			QApplication::processEvents();
			const int least = page->minimumSizeHint().width();
			width = width == 0 ? least : width;
			EXPECT_EQ(width, least) << page->exportLabel()->text().toStdString();
			if (node->Kind != NLMTLDOC::SceneNodeParticles)
				continue;
			// a particle system: its file by its name in the line, the path it was given and the file shown behind it
			++particles;
			const QString line = page->exportLabel()->text();
			EXPECT_TRUE(line.startsWith("Export: ")) << line.toStdString();
			EXPECT_FALSE(line.contains('\\') || line.contains('/')) << line.toStdString();
			EXPECT_TRUE(page->exportMark()->isVisible());
			EXPECT_FALSE(page->exportMark()->pixmap(Qt::ReturnByValue).isNull());
			EXPECT_EQ(node->ExportText, page->exportLabel()->toolTip());
			EXPECT_EQ(node->ExportText, page->exportMark()->toolTip());
			// (the file the view shows, from the graphics folder)
			EXPECT_FALSE(node->ExportText.contains(QDir::toNativeSeparators(corpusGraphics()), Qt::CaseInsensitive)) << node->ExportText.toStdString();
		}
		EXPECT_GT(particles, 0u);
	}
}

// The messages of a load name a particle system by its file in the graphics folder, as the messages of the textures do
TEST(CUTMtledNodePage, theMessagesNameAParticleSystemInTheGraphicsFolder)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.openFile(corpusGraphics() + "/stuff/fyros/decors/constructions/fy_cn_sheriff.max", error)) << error.toStdString();
	const QString graphics = QDir::toNativeSeparators(corpusGraphics());
	uint said = 0;
	for (const SLoadMessage &message : f.window()->messagesPanel()->messages())
	{
		if (!message.Text.startsWith("Particle system '"))
			continue;
		++said;
		EXPECT_TRUE(message.Text.startsWith(QString("Particle system '%1").arg(QDir::toNativeSeparators("sfx/")), Qt::CaseInsensitive)) << message.Text.toStdString();
		EXPECT_FALSE(message.Text.contains(graphics, Qt::CaseInsensitive)) << message.Text.toStdString();
	}
	EXPECT_GT(said, 0u) << "no particle system of the file has a message";
}

/* end of file */
