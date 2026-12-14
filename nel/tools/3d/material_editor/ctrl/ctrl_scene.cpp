/**
 * \file ctrl_scene.cpp
 * \brief The scene methods of the control endpoint: the node tree of a model (scene.nodes), the selection
 * of nodes (scene.select), every material of the file with its uses (material.list), assigning a material
 * to nodes (material.assign), and what the view does with the nodes: their visibility, the flash of a
 * selection of them, the node under a point, the grid.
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
#include <QAction>
#include <QUndoStack>

#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "doc/document.h"
#include "doc/path_text.h"
#include "ui/main_window.h"
#include "ui/scene_panel.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"

#include <algorithm>
#include <set>

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

namespace {

/// The document model of the call's model (its "path", else the shown one); null after failing the call
NLMTLDOC::CDocument *callModel(CEditorCtrl &ctrl, CCtrlCall &call, IEditorDocument *&document)
{
	document = callDocument(ctrl, call);
	if (!document)
		return nullptr;
	NLMTLDOC::CDocument *model = docOf(ctrl, document);
	if (!model)
	{
		call.fail("the model has no document of the editor's session");
		return nullptr;
	}
	if (!model->isLoaded())
	{
		call.fail("the model is not loaded");
		return nullptr;
	}
	return model;
}

/// The nodes of a list argument, each a node of the model; false after failing the call
bool nodeList(CCtrlCall &call, const NLMTLDOC::CDocument &model, const char *name, std::vector<NLMTLDOC::TSceneNodeId> &nodes)
{
	nodes.clear();
	const CJsonValue &list = call.getArgs().get(name);
	for (uint i = 0; i < list.size(); ++i)
	{
		const sint64 id = list.at(i).getInt(-1);
		if (id <= 0 || !model.sceneNode((NLMTLDOC::TSceneNodeId)id))
		{
			call.fail(NLMISC::toString("%s: there is no node %d in the scene (scene.nodes lists them)", name, (sint32)id));
			return false;
		}
		nodes.push_back((NLMTLDOC::TSceneNodeId)id);
	}
	return true;
}

CJsonValue materialRef(const NLMTLDOC::CDocument &model, NLMTLDOC::TNodeId id)
{
	if (id == NLMTLDOC::NoNode || !model.node(id))
		return CJsonValue();
	return CJsonValue::object().set("id", (uint64)id).set("name", toJson(model.node(id)->name()));
}

CJsonValue nodeJson(CEditorCtrl &ctrl, const NLMTLDOC::CDocument &model, const NLMTLDOC::SSceneNode &n, bool children, const IEditorDocument *document)
{
	CJsonValue j = CJsonValue::object();
	j.set("id", (uint32)n.Id);
	j.set("name", toJson(n.Name));
	j.set("kind", NLMTLDOC::sceneNodeKindName(n.Kind));
	j.set("class", toJson(n.ClassName));
	j.set("parent", n.Parent != NLMTLDOC::NoSceneNode ? CJsonValue((uint32)n.Parent) : CJsonValue());
	if (children)
	{
		CJsonValue c = CJsonValue::array();
		for (NLMTLDOC::TSceneNodeId child : n.Children)
			c.push(CJsonValue((uint32)child));
		j.set("children", c);
	}
	else
	{
		j.set("children", (uint32)n.Children.size());
	}
	if (n.Hidden)
		j.set("hidden", true);
	CJsonValue exportFlags = CJsonValue::array();
	for (const char *flag : NLMTLDOC::sceneExportNames(n.Export))
		exportFlags.push(CJsonValue(flag));
	j.set("export", exportFlags);
	j.set("export_text", windowJson(ctrl, n.ExportText));
	// why a node with meshes gives no shape, as the import says it
	if (!n.Problem.isEmpty())
		j.set("problem", windowJson(ctrl, n.Problem));
	// why the view draws nothing for a PACS primitive the export does not write
	if (!n.HelperProblem.isEmpty())
		j.set("not_drawn", windowJson(ctrl, n.HelperProblem));
	if (n.LodOf != NLMTLDOC::NoSceneNode)
		j.set("lod_of", (uint32)n.LodOf).set("lod", (uint32)n.Lod);
	// the levels of the multi-LOD shape a node is part of, as the build made its slots: for the node with the list the nodes of its
	// levels (the node itself the first), for a LOD node its level
	for (int shape : n.Shapes)
	{
		if (shape < 0 || shape >= (int)model.shapes().size())
			continue;
		const std::vector<NLMTLDOC::SDocLodLevel> &levels = model.shapes()[shape].LodLevels;
		if (levels.size() < 2)
			continue;
		if (levels[0].Node == (quint32)n.Id)
		{
			CJsonValue list = CJsonValue::array();
			for (size_t l = 0; l < levels.size(); ++l)
				list.push(CJsonValue::object().set("level", (uint32)l + 1).set("node", (uint32)levels[l].Node).set("dist_max", (double)levels[l].DistMax).set("coarse", levels[l].Coarse));
			j.set("lod_levels", list);
		}
		else
		{
			for (size_t l = 1; l < levels.size(); ++l)
				if (levels[l].Node == (quint32)n.Id)
					j.set("lod_level", (uint32)l + 1).set("lod_coarse", levels[l].Coarse);
		}
	}
	if (!n.InstanceGroup.isEmpty())
		j.set("instance_group", toJson(n.InstanceGroup));
	// a particle system that names a file: the file, the one of the particle folders the view draws, why it draws none, and what
	// the view does not show of it as the game does
	for (const NLMTLDOC::SDocParticleSystem &system : model.particleSystems())
	{
		if (system.SceneNode != (uint32)n.Id)
			continue;
		CJsonValue others = CJsonValue::array();
		for (const QString &other : system.Found.Others)
			others.push(windowJson(ctrl, NLMTLDOC::pathInText(other)));
		CJsonValue notes = CJsonValue::array();
		bool inView = false;
		for (const SPreviewParticleSystem &shown : document ? document->previewParticles() : std::vector<SPreviewParticleSystem>())
		{
			if (shown.Node != (quint32)n.Id)
				continue;
			inView = true;
			for (const QString &note : shown.Notes)
				notes.push(windowJson(ctrl, note));
		}
		CJsonValue particles = CJsonValue::object();
		particles.set("names", toJson(QString::fromUtf8(system.Authored.c_str())));
		particles.set("file", system.Found.File.isEmpty() ? CJsonValue() : windowJson(ctrl, NLMTLDOC::pathInText(system.Found.File)));
		particles.set("other_files", others);
		const NLMTLDOC::SParticleSystemState state = NLMTLDOC::particleSystemState(system);
		particles.set("problem", state.Problem.isEmpty() ? CJsonValue() : windowJson(ctrl, state.Problem));
		particles.set("in_view", inView);
		particles.set("notes", notes);
		j.set("particles", particles);
	}
	if (n.Primitives.empty())
	{
		j.set("material", materialRef(model, n.Material));
	}
	else
	{
		CJsonValue primitives = CJsonValue::array();
		for (size_t k = 0; k < n.Primitives.size(); ++k)
		{
			const NLMTLDOC::SScenePrimitive &p = n.Primitives[k];
			CJsonValue pj = CJsonValue::object();
			pj.set("index", (uint32)k);
			pj.set("material", materialRef(model, p.Material));
			if (p.FileMesh >= 0)
				pj.set("file_mesh", (sint32)p.FileMesh).set("file_primitive", (sint32)p.FilePrimitive);
			primitives.push(pj);
		}
		j.set("primitives", primitives);
	}
	// the view's nodes (view.pick, view.visibility): a shape is shown as node shape + 1
	CJsonValue shapes = CJsonValue::array();
	CJsonValue roles = CJsonValue::array();
	for (int s : n.Shapes)
	{
		shapes.push(CJsonValue((sint32)s));
		roles.push(toJson(QString::fromLatin1(s >= 0 && s < (int)model.shapes().size() ? NLMTLDOC::shapeRoleName(model.shapes()[s].Role) : "")));
	}
	j.set("shapes", shapes);
	j.set("shape_roles", roles);
	j.set("takes_material", n.TakesMaterial);
	if (!n.TakesMaterial)
		j.set("material_unavailable", windowJson(ctrl, n.MaterialUnavailable));
	if (model.isSelected(n.Id))
		j.set("selected", true);
	// its NeL properties (node.get): how many rows it stores, and whether they differ from the file
	if (const NLMTLDOC::CNodePropValues *stored = model.nodeProps(n.Id))
		j.set("stored_properties", (uint32)stored->storedProps().size());
	if (model.nodePropsEdited(n.Id))
		j.set("properties_edited", true);
	// a rename that is not saved: the name the file has
	if (model.sceneNodeNameEdited(n.Id) && model.loadedSceneNode(n.Id))
		j.set("name_edited", true).set("saved_name", toJson(model.loadedSceneNode(n.Id)->Name));
	return j;
}

void methodNodes(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	NLMTLDOC::CDocument *model = callModel(ctrl, call, document);
	if (!model)
		return;
	const QString filter = argText(call, "filter").toLower();
	const QString kind = argText(call, "kind");
	const sint64 parent = argInt(call, "parent", -1);
	const uint offset = (uint)argInt(call, "offset", 0);
	const uint limit = (uint)argInt(call, "limit", 500);
	const bool children = argBool(call, "child_ids", false);
	CJsonValue nodes = CJsonValue::array();
	uint matching = 0;
	for (NLMTLDOC::TSceneNodeId id : model->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode &n = *model->sceneNode(id);
		if (!filter.isEmpty() && !n.Name.toLower().contains(filter))
			continue;
		if (!kind.isEmpty() && kind != NLMTLDOC::sceneNodeKindName(n.Kind))
			continue;
		if (parent >= 0 && n.Parent != (NLMTLDOC::TSceneNodeId)parent)
			continue;
		if (matching++ < offset || nodes.size() >= limit)
			continue;
		nodes.push(nodeJson(ctrl, *model, n, children, document));
	}
	CJsonValue top = CJsonValue::array();
	for (NLMTLDOC::TSceneNodeId id : model->sceneTopLevel())
		top.push(CJsonValue((uint32)id));
	CJsonValue selection = CJsonValue::array();
	for (NLMTLDOC::TSceneNodeId id : model->selectedNodes())
		selection.push(CJsonValue((uint32)id));
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, model->path())));
	r.set("total", (uint32)model->sceneNodeIds().size());
	r.set("matching", matching);
	r.set("offset", offset);
	r.set("nodes", nodes);
	r.set("top_level", top);
	r.set("selection", selection);
	r.set("current_material", materialRef(*model, model->currentMaterial()));
	call.reply(r);
}

/// The view's nodes of nodes of the shown model, as the window has them (IEditorScene::viewNodes: the shapes of a node,
/// with lods also the multi-LOD shape of the node a LOD belongs to, the zone of a patch, the helper the view draws for
/// a light and for a PACS primitive; none for a node the view draws nothing for)
QVector<quint32> viewNodes(const IEditorScene *scene, const std::vector<NLMTLDOC::TSceneNodeId> &nodes, bool lods)
{
	QVector<quint32> result;
	for (NLMTLDOC::TSceneNodeId id : nodes)
	{
		for (quint32 view : scene->viewNodes((quint32)id, lods))
			if (!result.contains(view))
				result.append(view);
	}
	return result;
}

bool shownModel(CEditorCtrl &ctrl, CCtrlCall &call, IEditorDocument *document)
{
	if (!ctrl.controller() || ctrl.controller()->activeDocument() != document)
	{
		call.fail("the model is not the scene shown (it is still loading)");
		return false;
	}
	return true;
}

void methodSelect(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	NLMTLDOC::CDocument *model = callModel(ctrl, call, document);
	if (!model)
		return;
	std::vector<NLMTLDOC::TSceneNodeId> nodes;
	if (!nodeList(call, *model, "nodes", nodes))
		return;
	const sint64 material = argInt(call, "material", 0);
	if (material != 0 && !model->node((NLMTLDOC::TNodeId)material))
	{
		call.fail(NLMISC::toString("there is no material %u in the model", (uint32)material));
		return;
	}
	// the window follows the selection of the document as it follows a click in the Scene panel: the tree
	// selects the rows, the Material panel shows the current material, the view flashes the nodes
	model->selectNodes(nodes, (NLMTLDOC::TNodeId)material);
	CJsonValue r = CJsonValue::object();
	CJsonValue selection = CJsonValue::array();
	for (NLMTLDOC::TSceneNodeId id : model->selectedNodes())
		selection.push(CJsonValue((uint32)id));
	r.set("selection", selection);
	r.set("current_material", materialRef(*model, model->currentMaterial()));
	if (ctrl.controller() && ctrl.controller()->activeDocument() == document)
	{
		r.set("material_panel", ctrl.controller()->editedMaterial() != 0);
		if (!argBool(call, "flash", true))
			ctrl.controller()->scene()->flashNodes(QVector<quint32>());
		r.set("flashed", ctrl.controller()->scene()->isFlashingNodes());
		r.set("tree_selection", (uint32)ctrl.window()->scenePanel()->selectedNodes().size());
	}
	call.reply(r);
}

CJsonValue usesJson(const NLMTLDOC::CDocument &model, NLMTLDOC::TNodeId id)
{
	CJsonValue uses = CJsonValue::array();
	for (const NLMTLDOC::SMaterialUse &u : model.materialUses(id))
	{
		CJsonValue j = CJsonValue::object();
		if (u.Kind == NLMTLDOC::SMaterialUse::UseNode)
		{
			j.set("kind", "node").set("node", (uint32)u.Node).set("name", toJson(model.sceneNode(u.Node)->Name));
			if (u.Primitive >= 0)
				j.set("primitive", (sint32)u.Primitive);
		}
		else if (u.Kind == NLMTLDOC::SMaterialUse::UseSubMaterial)
		{
			j.set("kind", "sub_material").set("multi", (uint64)u.Multi).set("multi_name", toJson(model.node(u.Multi)->name()));
			j.set("position", (sint32)(u.Position + 1)).set("slot", (sint32)(u.Slot + 1));
		}
		else
		{
			j.set("kind", "held").set("holder", toJson(u.Holder));
		}
		uses.push(j);
	}
	return uses;
}

void methodList(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	NLMTLDOC::CDocument *model = callModel(ctrl, call, document);
	if (!model)
		return;
	const std::vector<NLMTLDOC::TNodeId> &top = model->topLevel();
	CJsonValue materials = CJsonValue::array();
	for (NLMTLDOC::TNodeId id : model->materialList())
	{
		const NLMTLDOC::CMaterialNode *n = model->node(id);
		CJsonValue m = CJsonValue::object();
		m.set("id", (uint64)id);
		m.set("name", toJson(n->name()));
		m.set("kind", NLMTLDOC::nodeKindName(n->kind()));
		m.set("top_level", std::find(top.begin(), top.end(), id) != top.end());
		m.set("uses", usesJson(*model, id));
		m.set("use_text", windowJson(ctrl, model->materialUseText(id)));
		QString why;
		m.set("editable", model->canEdit(id, &why));
		if (!why.isEmpty())
			m.set("read_only_reason", windowJson(ctrl, why));
		if (model->currentMaterial() == id)
			m.set("current", true);
		materials.push(m);
	}
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, model->path())));
	r.set("materials", materials);
	call.reply(r);
}

void methodAssign(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	NLMTLDOC::CDocument *model = callModel(ctrl, call, document);
	if (!model)
		return;
	std::vector<NLMTLDOC::TSceneNodeId> nodes;
	if (!nodeList(call, *model, "nodes", nodes))
		return;
	if (nodes.empty())
		nodes = model->selectedNodes();
	if (nodes.empty())
	{
		call.fail("material.assign needs nodes, or a selection of nodes (scene.select)");
		return;
	}
	const CJsonValue &given = call.getArgs().get("material");
	NLMTLDOC::TNodeId material = NLMTLDOC::NoNode;
	if (!given.isNull() && given.getInt(0) != 0)
	{
		material = (NLMTLDOC::TNodeId)given.getInt(0);
	}
	else if (!argText(call, "name").isEmpty())
	{
		for (NLMTLDOC::TNodeId id : model->materialList())
			if (material == NLMTLDOC::NoNode && model->node(id)->name() == argText(call, "name"))
				material = id;
		if (material == NLMTLDOC::NoNode)
		{
			failCall(ctrl, call, QString("there is no material '%1' in the model").arg(argText(call, "name")));
			return;
		}
	}
	else if (!argBool(call, "none", false))
	{
		call.fail("material.assign needs material (an id), name, or none: true to take the material away");
		return;
	}
	const sint primitive = (sint)argInt(call, "primitive", -1);
	if (argBool(call, "check", false))
	{
		CJsonValue checks = CJsonValue::array();
		for (NLMTLDOC::TSceneNodeId id : nodes)
		{
			QString why;
			CJsonValue c = CJsonValue::object().set("node", (uint32)id).set("allowed", model->canAssignMaterial(id, primitive, material, &why));
			if (!why.isEmpty())
				c.set("reason", windowJson(ctrl, why));
			checks.push(c);
		}
		call.reply(CJsonValue::object().set("checks", checks));
		return;
	}
	QString error;
	const int before = model->undoStack()->index();
	if (!model->assignMaterial(nodes, material, primitive, &error))
	{
		failCall(ctrl, call, error);
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("changed", model->undoStack()->index() != before);
	r.set("undo_text", windowJson(ctrl, model->undoStack()->undoText()));
	r.set("dirty", model->isDirty());
	CJsonValue result = CJsonValue::array();
	for (NLMTLDOC::TSceneNodeId id : nodes)
		result.push(nodeJson(ctrl, *model, *model->sceneNode(id), false, document));
	r.set("nodes", result);
	r.set("uses", windowJson(ctrl, material != NLMTLDOC::NoNode ? model->materialUseText(material) : QString()));
	call.reply(r);
}

// ---------------------------------------------------------------------------------------------
// The view

bool viewReady(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CViewportWidget *view = ctrl.window()->viewport();
	if (!view->isReady())
	{
		failCall(ctrl, call, view->problem().isEmpty() ? QString("the 3D view has no driver yet: wait for the state ready (app.info says why not)") : view->problem());
		return false;
	}
	if (!ctrl.controller())
	{
		call.fail("the window has no session yet: wait for the state ready");
		return false;
	}
	return true;
}

void methodVisibility(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	NLMTLDOC::CDocument *model = callModel(ctrl, call, document);
	if (!model || !shownModel(ctrl, call, document))
		return;
	std::vector<NLMTLDOC::TSceneNodeId> nodes;
	if (!nodeList(call, *model, "nodes", nodes))
		return;
	// as the eyes of the Scene panel, which follow: what the window shows for a node is hidden or shown, and a node the
	// view draws nothing for (it has no eye) is never a hidden one
	CSessionController *controller = ctrl.controller();
	if (!call.getArgs().get("visible").isNull())
		controller->setNodesShown(std::vector<quint32>(nodes.begin(), nodes.end()), argBool(call, "visible", true));
	CJsonValue hidden = CJsonValue::array();
	for (NLMTLDOC::TSceneNodeId id : model->sceneNodeIds())
	{
		if (!controller->isNodeShown((quint32)id))
			hidden.push(CJsonValue((uint32)id));
	}
	call.reply(CJsonValue::object().set("hidden", hidden));
}

void methodHighlightNodes(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	NLMTLDOC::CDocument *model = callModel(ctrl, call, document);
	if (!model || !shownModel(ctrl, call, document))
		return;
	std::vector<NLMTLDOC::TSceneNodeId> nodes;
	if (!nodeList(call, *model, "nodes", nodes))
		return;
	if (nodes.empty())
		nodes = model->selectedNodes();
	if (!ctrl.window()->highlightAction()->isChecked())
	{
		call.fail("the highlight is off (View > Highlight Selection): turn it on first (view.highlight)");
		return;
	}
	CSceneBinding *scene = ctrl.controller()->scene();
	scene->flashNodes(viewNodes(ctrl.controller()->activeScene(), nodes, true));
	CJsonValue flashed = CJsonValue::array();
	for (quint32 view : scene->flashedNodes())
		flashed.push(CJsonValue((uint32)view));
	call.reply(CJsonValue::object().set("flashing", scene->isFlashingNodes()).set("view_nodes", flashed));
}

void methodPickNode(CEditorCtrl &ctrl, CCtrlCall &call)
{
	if (!viewReady(ctrl, call))
		return;
	IEditorDocument *document = ctrl.controller()->activeDocument();
	NLMTLDOC::CDocument *model = document ? docOf(ctrl, document) : nullptr;
	CViewportCore &core = ctrl.window()->viewport()->core();
	const int x = (int)argInt(call, "x", 0), y = (int)argInt(call, "y", 0);
	if (x >= (int)core.width() || y >= (int)core.height())
	{
		call.fail(NLMISC::toString("(%d, %d) is outside the view of %ux%u device pixels", x, y, core.width(), core.height()));
		return;
	}
	quint32 view = 0;
	uint index = 0;
	TMaterialId material = 0;
	CJsonValue r = CJsonValue::object();
	if (!ctrl.controller()->scene()->pickPlace(x, y, view, index, material) || !model)
	{
		r.set("node", CJsonValue());
		call.reply(r);
		return;
	}
	// the node of what is drawn there, as a click takes it: the node a shape is built for (a multi-LOD shape: its first
	// LOD), the light or the PACS primitive of a helper, the patch of a zone
	IEditorScene *scene = ctrl.controller()->activeScene();
	const NLMTLDOC::TSceneNodeId node = scene ? (NLMTLDOC::TSceneNodeId)scene->nodeOfViewNode(view) : NLMTLDOC::NoSceneNode;
	const bool helper = CSceneBinding::isHelperNode(view);
	r.set("view_node", (uint32)view);
	r.set("node", node != NLMTLDOC::NoSceneNode ? CJsonValue((uint32)node) : CJsonValue());
	if (node != NLMTLDOC::NoSceneNode)
		r.set("name", toJson(model->sceneNode(node)->Name));
	r.set("helper", helper);
	// (a helper is lines and an icon: it has no face and shows no material)
	if (!helper)
		r.set("material_index", (uint32)index);
	r.set("material", materialRef(*model, (NLMTLDOC::TNodeId)material));
	if (argBool(call, "select", false) && node != NLMTLDOC::NoSceneNode)
	{
		// as a click in the view: the node, and the material of the face (the window follows the document)
		ctrl.controller()->selectNodes(std::vector<quint32>(1, (quint32)node), (TMaterialId)material);
		r.set("current_material", materialRef(*model, model->currentMaterial()));
	}
	call.reply(r);
}

void methodGrid(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CMainWindow *window = ctrl.window();
	if (!call.getArgs().get("enabled").isNull())
	{
		SViewportOptions options = window->viewportOptions();
		options.Grid = argBool(call, "enabled", false);
		window->setViewportOptions(options);
	}
	float step = 0.f, half = 0.f;
	NLMISC::CVector centre;
	uint lines = 0;
	window->viewport()->core().gridLayout(step, centre, half, lines);
	CJsonValue c = CJsonValue::array();
	c.push(CJsonValue((double)centre.x));
	c.push(CJsonValue((double)centre.y));
	call.reply(CJsonValue::object()
	        .set("enabled", window->viewportOptions().Grid)
	        .set("step", (double)step)
	        .set("centre", c)
	        .set("half_extent", (double)half)
	        .set("lines", (uint32)lines));
}

CJsonValue displayJson(CEditorCtrl &ctrl)
{
	CMainWindow *window = ctrl.window();
	const SViewportOptions &options = window->viewportOptions();
	const CViewportCore &core = window->viewport()->core();
	CJsonValue outlined = CJsonValue::array();
	CJsonValue shown, alphaTexels, alphaBudget((uint64)CTextureModes::AlphaBudgetTexels), withoutAlpha, texturesProblem;
	if (CSessionController *controller = ctrl.controller())
	{
		for (quint32 view : controller->scene()->outlinedNodes())
			outlined.push(CJsonValue((uint32)view));
		shown = toJson(QString::fromLatin1(textureModeName(controller->scene()->shownTextures())));
		const CTextureModes &modes = controller->scene()->textureModes();
		alphaTexels = CJsonValue((uint64)modes.alphaTexels());
		alphaBudget = CJsonValue((uint64)modes.alphaBudget());
		withoutAlpha = CJsonValue((uint32)modes.droppedAlpha());
		texturesProblem = windowJson(ctrl, QString::fromUtf8(modes.problem().c_str()));
	}
	// what of the scene the view shows (the view filter), and how many of its nodes it draws now
	CJsonValue drawn, inShow, viewNodes;
	CJsonValue shownCategories = CJsonValue::array(), categories = CJsonValue::array();
	std::vector<uint> categoryNodes(ShowCategoryCount, 0), categoryHidden(ShowCategoryCount, 0), categoryUnresolved(ShowCategoryCount, 0);
	QStringList categoryNotShown;
	bool sceneShown = false;
	if (CSessionController *controller = ctrl.controller())
	{
		if (IEditorScene *scene = controller->activeScene())
		{
			sceneShown = true;
			// (a category the view shows nothing of for this kind of file, with the reason, as its entry of the menu says it)
			for (int i = 0; i < ShowCategoryCount; ++i)
				categoryNotShown << scene->showCategoryNotShown((TShowCategory)i);
			for (quint32 node : scene->nodeIds())
			{
				const uint32 of = scene->nodeShowCategories(node), startHidden = scene->nodeStartsHiddenCategories(node);
				const uint32 wrong = scene->nodeUnresolvedCategories(node);
				for (int i = 0; i < ShowCategoryCount; ++i)
				{
					categoryNodes[i] += (of & showBit((TShowCategory)i)) ? 1 : 0;
					categoryHidden[i] += (startHidden & showBit((TShowCategory)i)) ? 1 : 0;
					categoryUnresolved[i] += (wrong & showBit((TShowCategory)i)) ? 1 : 0;
				}
			}
		}
		if (IEditorDocument *shownDocument = controller->scene()->document())
		{
			uint32 countDrawn = 0, countInShow = 0, count = 0;
			for (const SPreviewNode &node : shownDocument->previewNodes())
			{
				++count;
				countInShow += controller->scene()->isNodeInShow(node.Id) ? 1 : 0;
				countDrawn += controller->scene()->isNodeDrawn(node.Id) ? 1 : 0;
			}
			viewNodes = CJsonValue(count);
			inShow = CJsonValue(countInShow);
			drawn = CJsonValue(countDrawn);
		}
	}
	for (int i = 0; i < ShowCategoryCount; ++i)
	{
		const TShowCategory category = (TShowCategory)i;
		const bool on = (options.Shown & showBit(category)) != 0;
		if (on)
			shownCategories.push(CJsonValue(std::string(showCategoryName(category))));
		CJsonValue entry = CJsonValue::object()
		                       .set("name", std::string(showCategoryName(category)))
		                       .set("text", toJson(QString::fromLatin1(showCategoryText(category)).remove('&')))
		                       .set("shown", on);
		if (sceneShown)
		{
			entry.set("nodes", (uint32)categoryNodes[i]);
			entry.set("hidden_in_file", (uint32)categoryHidden[i]);
			entry.set("unresolved", (uint32)categoryUnresolved[i]);
			if (i < categoryNotShown.size() && !categoryNotShown[i].isEmpty())
				entry.set("not_shown", windowJson(ctrl, categoryNotShown[i]));
		}
		categories.push(entry);
	}
	// the level of detail: the option, the levels of the deepest shape shown, the level a selected LOD node shows, and the levels that
	// are a coarse mesh in a shape shown
	CJsonValue lodOfSelection, coarseLevels = CJsonValue::array();
	uint32 lodLevels = 1;
	if (CSessionController *controller = ctrl.controller())
	{
		lodLevels = controller->scene()->lodLevels();
		if (controller->scene()->lodOfSelection() != 0)
			lodOfSelection = CJsonValue((uint32)controller->scene()->lodOfSelection());
		std::vector<bool> some, all;
		controller->scene()->lodCoarseLevels(some, all);
		for (size_t level = 2; level < some.size(); ++level)
			if (some[level])
				coarseLevels.push(CJsonValue((uint32)level));
	}
	// the helpers the view draws for the lights and the PACS primitives: how many it has, and what the last frame drew
	const CHelperOverlay::SCounts &helpersDrawn = core.helpersDrawn();
	CJsonValue helpers = CJsonValue::object()
	                         .set("count", (uint32)core.helpers().helpers().size())
	                         .set("drawn_in_last_frame", (uint32)helpersDrawn.Helpers)
	                         .set("lines_in_last_frame", (uint32)helpersDrawn.Lines)
	                         .set("icons_in_last_frame", (uint32)helpersDrawn.Icons);
	// the particle systems the view has, and those it draws
	uint32 particleCount = 0, particlesDrawn = 0;
	CJsonValue particleNodes = CJsonValue::array();
	if (CSessionController *controller = ctrl.controller())
	{
		for (quint32 view : controller->scene()->particleNodes())
		{
			++particleCount;
			particlesDrawn += controller->scene()->isParticleSystemDrawn(view) ? 1 : 0;
			particleNodes.push(CJsonValue((uint32)(view - HelperViewNodeBase)));
		}
	}
	CJsonValue particles = CJsonValue::object().set("count", particleCount).set("drawn", particlesDrawn).set("nodes", particleNodes);
	return CJsonValue::object()
	    .set("show", std::string(showPresetName(options.Shown)))
	    .set("lod", toJson(QString::fromStdString(lodText(options.Lod))))
	    .set("lod_levels", lodLevels)
	    .set("lod_of_selection", lodOfSelection)
	    .set("lod_coarse_levels", coarseLevels)
	    .set("shown", shownCategories)
	    .set("show_categories", categories)
	    .set("helpers", helpers)
	    .set("particle_systems", particles)
	    .set("view_nodes", viewNodes)
	    .set("view_nodes_in_show", inShow)
	    .set("view_nodes_drawn", drawn)
	    .set("surface", toJson(QString::fromLatin1(surfaceModeName(options.Surface))))
	    .set("textures", toJson(QString::fromLatin1(textureModeName(options.Textures))))
	    .set("textures_shown", shown)
	    .set("checker_cell_texels", (uint32)CCheckerTexture::CellTexels)
	    .set("alpha_texels_kept", alphaTexels)
	    .set("alpha_texels_budget", alphaBudget)
	    .set("textures_without_alpha", withoutAlpha)
	    .set("textures_problem", texturesProblem)
	    .set("outline", options.Outline)
	    .set("outlined_view_nodes", outlined)
	    .set("outlined_in_last_frame", (uint32)core.outlinedInLastFrame())
	    .set("outline_thickness", (double)core.outlineThickness())
	    .set("outline_problem", windowJson(ctrl, QString::fromUtf8(core.outlineProblem().c_str())));
}

void methodDisplay(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CMainWindow *window = ctrl.window();
	SViewportOptions options = window->viewportOptions();
	// the schema took only the names of the modes
	if (!call.getArgs().get("surface").isNull())
		surfaceModeFromName(toUtf8(argText(call, "surface")), options.Surface);
	if (!call.getArgs().get("textures").isNull())
		textureModeFromName(toUtf8(argText(call, "textures")), options.Textures);
	if (!call.getArgs().get("outline").isNull())
		options.Outline = argBool(call, "outline", options.Outline);
	// the view filter: a preset by its name (show), or the categories themselves (shown)
	const bool preset = !call.getArgs().get("show").isNull(), listed = !call.getArgs().get("shown").isNull();
	if (preset && listed)
	{
		call.fail("show and shown both given: show takes a preset (exported, everything), shown the categories themselves; give one of them");
		return;
	}
	if (preset)
		options.Shown = toUtf8(argText(call, "show")) == "everything" ? ShowEverything : ShowExportedOnly;
	if (listed)
	{
		const CJsonValue &names = call.getArgs().get("shown");
		uint32 mask = 0;
		for (uint i = 0; i < names.size(); ++i)
		{
			TShowCategory category;
			const std::string name = names.at(i).getString(std::string());
			if (!showCategoryFromName(name, category))
			{
				call.fail(NLMISC::toString("shown: '%s' is no category of the view filter (the answer of view.display lists them as show_categories)", name.c_str()));
				return;
			}
			mask |= showBit(category);
		}
		options.Shown = mask;
	}
	// the level of detail: finest, distance, or the number of a level of the deepest shape of the scene shown
	if (!call.getArgs().get("lod").isNull())
	{
		sint32 lod = LodFinest;
		const std::string word = toUtf8(argText(call, "lod"));
		if (!lodFromText(word, lod))
		{
			call.fail(NLMISC::toString("lod: '%s' is not finest, distance or a level number from 2", word.c_str()));
			return;
		}
		if (lod >= 2 && ctrl.controller() && (uint)lod > ctrl.controller()->scene()->lodLevels())
		{
			call.fail(NLMISC::toString("lod: the scene shown has no level %d (its deepest shape has %u levels)", (int)lod, ctrl.controller()->scene()->lodLevels()));
			return;
		}
		options.Lod = lod;
	}
	window->setViewportOptions(options);
	call.reply(displayJson(ctrl));
}

} // namespace

void registerSceneMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	addMethod(ctrl, "scene.nodes",
	    "The node tree of a model (the shown one, or path): each node with its id (stable while the model stays loaded; a load of the same file gives "
	    "the same ids), name, kind (mesh, patch, shape, light, camera, helper, bone, particles, target, xref, nel_object, plain, other), class as the "
	    "file names it, parent, children, whether the file hides it, what the NeL export makes of it (flags and text; problem: why a node with meshes gives no shape; not_drawn: why the view draws nothing for a PACS primitive the export does not write), its material (a .max node) or "
	    "the materials of its primitives (a model read through assimp: each with its index in the node, from 0, and file_mesh and file_primitive, the "
	    "indices of the file itself; the window counts the primitives of a node from 1), the shapes it builds and what each is to the export "
	    "(shape_roles: exported, collision, collision_exterior, portal, cluster, not_exported; view.display's show), whether it takes a material and why "
	    "not, how many NeL properties it stores (stored_properties; node.get gives them) and whether an edit changed them (properties_edited), for a "
	    "particle system that names a .ps file particles (names: the file as the node stores it; file: the file of the particle folders of the "
	    "project the view draws, null when none has the name; other_files: the other files of that name there; problem: why the view draws none, "
	    "or what the file on disk is when the view keeps the system it read last, as the node's problem mark, its Export line and the Messages tab "
	    "say it, null when it draws the file as it is; in_view: whether the view has it; notes: what the view does not show of it as the game does, a sentence each), and "
	    "for a node renamed since the file was loaded or saved name_edited with the name the file has (saved_name; node.rename renames). Paged with "
	    "offset and limit, filtered by a name part, a kind or a parent; the top level, the selection and the current material come with it.",
	    documentArgs(CSchema()
	            .str("filter", "A part of the name (any case).", false, 256)
	            .choice("kind", "mesh|patch|shape|light|camera|helper|bone|particles|target|xref|nel_object|plain|other", "Only nodes of this kind.")
	            .integer("parent", "Only the children of this node (0: the top level).", 0, 4294967295.0)
	            .integer("offset", "Skip this many matching nodes.", 0, 4294967295.0)
	            .integer("limit", "At most this many nodes (default 500).", 1, 5000)
	            .boolean("child_ids", "The ids of the children instead of their count.")),
	    MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodNodes(*c, call); });
	addMethod(ctrl, "scene.select",
	    "Selects nodes of a model (none for an empty list): the selection of the document, which an undo does not touch and a save does not write. "
	    "The current material follows: material when given (as a pick on a face of a Multi/Sub-Object node gives its sub-material), else the "
	    "material of the first selected node that has one. For the shown model the Material panel shows the current material and the view flashes "
	    "the nodes (flash, on by default) when the highlight is on.",
	    documentArgs(CSchema()
	            .numbers("nodes", "The node ids.", 0, 100000, 1, 4294967295.0, true)
	            .integer("material", "The material that becomes current (a sub-material of a picked face).", 1, 4294967295.0)
	            .boolean("flash", "Flash the nodes in the view (default on).")),
	    0, [c](CCtrlCall &call) { methodSelect(*c, call); });
	addMethod(ctrl, "material.list",
	    "Every material of a model, for the Materials panel: the materials of the nodes, each sub-material of a Multi/Sub-Object as an entry of its own "
	    "(the object of the slot), then the materials no node uses; each with its id, name, kind, whether it is top level, its uses (on nodes or "
	    "primitives, sub-material of a Multi/Sub-Object at a position and stored slot, held by the sample slots of the modelling program's material editor, the scene "
	    "material library, another object or the model file), the uses in words, whether it takes edits and why not, and whether it is current.",
	    documentArgs(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodList(*c, call); });
	addMethod(ctrl, "material.assign",
	    "Assigns a material of the model to nodes (nodes, else the selected ones) as one undo step: material (an id) or name, or none: true to take "
	    "the material away; primitive for one primitive of a model read through assimp (a glTF: the nodes that show the same mesh take it too). "
	    "Refused with the reason when the file cannot hold it (check: true answers per node whether it would be allowed and why not). The edit is "
	    "in memory: doc.save (with trusted content) writes it.",
	    documentArgs(CSchema()
	            .numbers("nodes", "The node ids (default: the selection).", 0, 100000, 1, 4294967295.0)
	            .integer("material", "The material id.", 0, 4294967295.0)
	            .str("name", "The material by its name.", false, 1024)
	            .boolean("none", "Take the material away.")
	            .integer("primitive",
	                "One primitive of each node: its index in the node as scene.nodes gives it, from 0 (the window, the undo texts and the "
	                "messages count the primitives from 1).",
	                0, 100000)
	            .boolean("check", "Only tell whether each node would take it.")),
	    0, [c](CCtrlCall &call) { methodAssign(*c, call); });
	addMethod(ctrl, "view.visibility",
	    "Shows or hides nodes of the shown model in the view (visible: true or false; without it, only says which are hidden), as the eyes of "
	    "the Scene panel do, which follow: their shapes, the zone of a patch and the helper the view draws for a light or a PACS primitive are "
	    "not drawn and not picked, nothing is built again; a LOD of another node goes with that node, whose multi-LOD shape it is part of. A "
	    "node the view draws nothing for has no eye and is never among the hidden ones (a PACS primitive the export does not write: not_drawn of "
	    "scene.nodes says why). Answers the hidden nodes.",
	    documentArgs(CSchema().numbers("nodes", "The node ids.", 0, 100000, 1, 4294967295.0, true).boolean("visible", "Shown or hidden.")), 0,
	    [c](CCtrlCall &call) { methodVisibility(*c, call); });
	addMethod(ctrl, "view.highlight_nodes",
	    "Flashes nodes of the shown model in the view (nodes, else the selected ones), every material of their shapes, as a selection of nodes "
	    "does. Answers whether a flash runs and the view's nodes that flash (view_nodes: the shapes the view draws for the nodes; the helper of "
	    "a light or of a PACS primitive does not flash).",
	    documentArgs(CSchema().numbers("nodes", "The node ids (default: the selection).", 0, 100000, 1, 4294967295.0)), 0,
	    [c](CCtrlCall &call) { methodHighlightNodes(*c, call); });
	addMethod(ctrl, "view.pick_node",
	    "The node drawn at a point of the view (device pixels of view.screenshot), as a click takes it: its id and name, the view's node, the "
	    "material index and the document's material there. The helper of a light or of a PACS primitive (the view filter) answers its node with "
	    "helper: true, without a material index and with no material. select: true selects the node with the material of the face, as a click "
	    "will.",
	    CSchema()
	        .integer("x", "The column, from the left.", 0, 65535, true)
	        .integer("y", "The row, from the top.", 0, 65535, true)
	        .boolean("select", "Select the node and the material of the face."),
	    0, [c](CCtrlCall &call) { methodPickNode(*c, call); });
	addMethod(ctrl, "view.grid",
	    "The grid in the plane z = 0 (enabled: on or off; the setting keeps it): answers whether it is on, its step (a power of ten, 10 to 100 cells "
	    "across the scene), its centre, half extent and lines each way.",
	    CSchema().boolean("enabled", "The grid on or off."), 0, [c](CCtrlCall &call) { methodGrid(*c, call); });
	addMethod(ctrl, "view.display",
	    "The display switches of the view, as View > Show (the view filter, also the Show button of the toolbar), View > Surfaces, View > Textures and "
	    "View > Selection Outline set them (the settings keep them; nothing of the model changes). The view filter is a set of categories "
	    "(show_categories lists them: name, text, shown, nodes, how many nodes of the scene shown are of it, and hidden_in_file, how many of "
	    "those the file hides, which start hidden in the view until view.visibility shows them; unresolved, how many of them hold a name that "
	    "names no node or several, or are a particle system the view draws none of: it names no .ps file, its file is in none of the particle folders or does not load (a red question mark in the view); not_shown, for a category the view shows nothing "
	    "of for the kind of file of the scene, why: in a glTF converted from a .max file the node of a light does not carry the light, nor the node of a PACS primitive its shape): "
	    "exported (what the game draws: "
	    "the shapes the export writes), other (geometry the export writes no shape of: nodes flagged not to export), lights (an icon and the "
	    "handles of its kind on every light node), collision_exterior and collision_interior (the collision meshes, in a flat color), pacs (the "
	    "PACS primitives as the game collides with them), portals and clusters (each its own category: before, portals was both, and a caller that "
	    "gives portals alone now gets the portals alone), cameras (an icon on every camera, dummy and target of a .max file), bones (the skeleton "
	    "the skeleton export writes, from the one node named Bip01 of a .max file, at any depth: a mark at each joint, a line to each child, the root ringed), "
	    "bone_scale (a line from a bone that takes its scale from another node to that node), pivots (an icon at the pivot of the radial "
	    "normals of meshes, a line to each mesh that names it), instances (an icon and the three axes of the node on every node an instance "
	    "group places as an instance of a shape that is not its own: a Dummy, a particle system, a node with an Instance shape), particles (every "
	    "particle system running where the instance group export places it, read from the .ps file of the particle folders, and an icon at it, "
	    "which picks it), zones (the landscape: the zones the zone export writes of the patches of a .max file), ligo (the cells of the ligo grid of the bricks of the ligo export of a .max file: the cells of the mask of a brick, the nine cells of the transition scheme with the number of each brick, a cell no brick stands on in red). "
	    "shown sets the "
	    "categories themselves; show sets a "
	    "preset, exported (what the game draws: the exported shapes, the particle systems and the landscape zones) or everything (every category), and answers the preset in force or custom. The lights "
	    "and the PACS primitives are helpers the view draws over the scene (helpers: how many the view has, and how many of them, with how many "
	    "lines and icons, the last frame drew); they are no part of the exported scene. particle_systems: how many particle systems the view has "
	    "(count), how many it draws (drawn: the category shown and the eyes of their nodes open), and their nodes (nodes). scene.nodes gives the role of each shape as "
	    "shape_roles; a LOD is shown by the multi-LOD shape of its node, and the parts of a skeleton are not drawn. (everything_unavailable, "
	    "the reason of the disabled switch this filter replaced, is gone: no entry of the filter is ever disabled, and nodes says what a "
	    "category has to show.) Answered with the count of the view's nodes that are shapes, of those the filter shows "
	    "and of those drawn (not hidden either); surface shaded, shaded_wire (the edges of the triangles over the surfaces) or wire (the edges alone); "
	    "textures textured, checker (a checker at the size of each texture, cells of checker_cell_texels texels) or off; outline on or off; lod finest (the first level of every multi-LOD shape), distance (the level the game chooses by the distance of the camera) or a level number from 2, a level the scene shown must have. Answered with lod, lod_levels (the most levels a multi-LOD shape of the scene shown has, 1 when none), lod_of_selection (the level a selected LOD node shows, null when none) and lod_coarse_levels (the levels that are a coarse mesh in a shape shown). "
	    "Answers them with the nodes the outline goes around, how many instances the last frame outlined (a pick, as a press in the view "
	    "makes, draws a frame of its own without the outline: 0 until the view draws again), the outline's thickness and problem, and what "
	    "the stand-ins of Checker and Textures Off keep of the textures' alpha: alpha_texels_kept against alpha_texels_budget, "
	    "textures_without_alpha (beyond the budget) and textures_problem (what the status bar said of them).",
	    CSchema()
	        .choice("show", "exported|everything", "A preset of the view filter: the exported shapes alone, or every category.")
	        .strings("shown", "The categories the view shows, by their names (show_categories of the answer lists them); an empty list shows nothing.", 32)
	        .choice("surface", "shaded|shaded_wire|wire", "How the surfaces are drawn.")
	        .choice("textures", "textured|checker|off", "What the textures show.")
	        .boolean("outline", "The selection outline on or off.")
	        .str("lod", "The level of detail of the shapes that have several: finest (the first level of every shape, the default), distance (the level and the detail the game chooses by the distance of the camera) or the number of a level from 2 (that level of every shape that has it, the last of one that has fewer; the scene shown must have it).", false, 16),
	    0, [c](CCtrlCall &call) { methodDisplay(*c, call); });
}

} // namespace NLMTLCTRL

/* end of file */
