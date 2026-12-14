/**
 * \file ctrl_node.cpp
 * \brief Control endpoint: the NeL properties of the nodes of the scene.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 * \author Claude Opus 5.5
 *
 * node.catalogue, node.get, node.set, node.reset: the rows of the property table (NLSCENEPROPS) on the
 * nodes of a model, as the Node page of the window shows and edits them; node.rename: the name of a node
 * with the references by name that follow it. The edits are those of the document
 * (CDocument::setNodeProps, resetNodeProps, renameSceneNode): in memory, one undo step each, refused with
 * the reason where the page refuses.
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

#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include <QUndoStack>

#include "doc/commands.h"
#include "doc/document.h"
#include "doc/node_props.h"
#include "ui/main_window.h"

#include <cmath>
#include <limits>

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;
using namespace NLSCENEPROPS;

namespace NLMTLCTRL {

namespace {

/// The document model of the call's model (its "path", else the shown one); null after failing the call
NLMTLDOC::CDocument *nodeModel(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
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

/// The nodes of the call's "nodes", else the selected ones; false after failing the call
bool callNodes(CCtrlCall &call, const NLMTLDOC::CDocument &model, const char *method, std::vector<NLMTLDOC::TSceneNodeId> &nodes)
{
	nodes.clear();
	const CJsonValue &list = call.getArgs().get("nodes");
	for (uint i = 0; i < list.size(); ++i)
	{
		const sint64 id = list.at(i).getInt(-1);
		if (id <= 0 || !model.sceneNode((NLMTLDOC::TSceneNodeId)id))
		{
			call.fail(NLMISC::toString("nodes: there is no node %d in the scene (scene.nodes lists them)", (sint32)id));
			return false;
		}
		nodes.push_back((NLMTLDOC::TSceneNodeId)id);
	}
	if (nodes.empty())
		nodes = model.selectedNodes();
	if (nodes.empty())
	{
		call.fail(NLMISC::toString("%s needs nodes, or a selection of nodes (scene.select)", method));
		return false;
	}
	return true;
}

const char *typeName(TPropType type)
{
	switch (type)
	{
	case PropBool: return "bool";
	case PropInt: return "int";
	case PropFloat: return "float";
	case PropString: return "string";
	case PropColor: return "color";
	case PropEnum: return "enum";
	case PropStringList: return "list";
	}
	return "";
}

CJsonValue kindsJson(uint32 kinds)
{
	static const struct
	{
		uint32 Kind;
		const char *Name;
	} s_Kinds[] = { { KindGeometry, "geometry" }, { KindLight, "light" }, { KindHelper, "helper" }, { KindBone, "bone" }, { KindNelObject, "nel_object" },
		{ KindPatch, "patch" }, { KindCamera, "camera" } };
	CJsonValue names = CJsonValue::array();
	for (size_t i = 0; i < sizeof(s_Kinds) / sizeof(s_Kinds[0]); ++i)
		if (kinds & s_Kinds[i].Kind)
			names.push(CJsonValue(s_Kinds[i].Name));
	return names;
}

/// A value of a row as JSON: true or false, a number (the number of an enumeration), a text, a color as
/// [r, g, b] in 0 to 255, a list of names
CJsonValue propJson(const CPropValue &value)
{
	switch (value.type())
	{
	case CPropValue::TypeBool: return CJsonValue(value.asBool());
	case CPropValue::TypeInt: return CJsonValue((sint32)value.asInt());
	case CPropValue::TypeFloat: return CJsonValue((double)value.asFloat());
	case CPropValue::TypeString: return CJsonValue(value.asString());
	case CPropValue::TypeColor: {
		CJsonValue c = CJsonValue::array();
		c.push(CJsonValue((uint32)value.asColor().R));
		c.push(CJsonValue((uint32)value.asColor().G));
		c.push(CJsonValue((uint32)value.asColor().B));
		return c;
	}
	case CPropValue::TypeStringList: {
		CJsonValue list = CJsonValue::array();
		for (const std::string &name : value.asStringList())
			list.push(CJsonValue(name));
		return list;
	}
	default: return CJsonValue();
	}
}

/// A JSON value of the type of a row; an enumeration also takes the caption of an item. False with what the row
/// takes.
bool propFromJson(TNodeProp prop, const CJsonValue &json, CPropValue &value, std::string &error)
{
	const SNodePropDesc &desc = nodePropDesc(prop);
	switch (desc.Type)
	{
	case PropBool:
		if (!json.isBool())
			break;
		value = CPropValue::fromBool(json.getBool());
		return true;
	case PropEnum:
		if (json.isString())
		{
			std::vector<std::string> items;
			nodePropItems(prop, items);
			for (size_t i = 0; i < items.size(); ++i)
			{
				if (NLMISC::toLowerAscii(items[i]) == NLMISC::toLowerAscii(json.getString()))
				{
					value = CPropValue::fromInt((sint32)i);
					return true;
				}
			}
			error = NLMISC::toString("%s has no item '%s' (node.catalogue lists its items)", desc.Key, json.getString().c_str());
			return false;
		}
		// fall through: the number of the item
	case PropInt:
		if (!json.isNumber() || json.getNumber() != std::floor(json.getNumber()) || std::fabs(json.getNumber()) > 2147483647.0)
			break;
		value = CPropValue::fromInt((sint32)json.getInt());
		return true;
	case PropFloat:
		if (!json.isNumber())
			break;
		// a number a float holds: anything larger, or none, would be stored as no number of the file
		if (!std::isfinite(json.getNumber()) || std::fabs(json.getNumber()) > (double)std::numeric_limits<float>::max())
		{
			error = NLMISC::toString("%s takes a finite number of at most %g, not %g", desc.Key, (double)std::numeric_limits<float>::max(), json.getNumber());
			return false;
		}
		value = CPropValue::fromFloat((float)json.getNumber());
		return true;
	case PropString:
		if (!json.isString())
			break;
		value = CPropValue::fromString(json.getString());
		return true;
	case PropColor: {
		if (!json.isArray() || json.size() != 3)
			break;
		uint8 c[3];
		bool ok = true;
		for (uint i = 0; i < 3; ++i)
		{
			const double v = json.at(i).getNumber(-1.0);
			ok = ok && json.at(i).isNumber() && v >= 0.0 && v <= 255.0 && v == std::floor(v);
			c[i] = (uint8)(ok ? v : 0.0);
		}
		if (!ok)
			break;
		value = CPropValue::fromColor(NLMISC::CRGBA(c[0], c[1], c[2], 255));
		return true;
	}
	case PropStringList: {
		if (!json.isArray())
			break;
		std::vector<std::string> names;
		bool ok = true;
		for (uint i = 0; i < json.size(); ++i)
		{
			ok = ok && json.at(i).isString();
			names.push_back(json.at(i).getString(std::string()));
		}
		if (!ok)
			break;
		value = CPropValue::fromStringList(names);
		return true;
	}
	}
	static const char *const s_Takes[] = { "true or false", "a whole number", "a number", "a text", "a color as [r, g, b], each a whole number from 0 to 255",
		"the number of an item, or its caption", "a list of names" };
	error = NLMISC::toString("%s takes %s", desc.Key, s_Takes[desc.Type]);
	return false;
}

void methodCatalogue(CEditorCtrl &ctrl, CCtrlCall &call)
{
	(void)ctrl;
	CJsonValue rows = CJsonValue::array();
	for (uint p = 0; p < (uint)NodePropCount; ++p)
	{
		const TNodeProp prop = (TNodeProp)p;
		const SNodePropDesc &desc = nodePropDesc(prop);
		CJsonValue row = CJsonValue::object();
		row.set("key", desc.Key);
		row.set("type", typeName(desc.Type));
		row.set("default", propJson(nodePropDefault(prop)));
		if (desc.Min != 0 || desc.Max != 0)
			row.set("minimum", desc.Min).set("maximum", desc.Max);
		std::vector<std::string> items;
		nodePropItems(prop, items);
		if (!items.empty())
		{
			CJsonValue list = CJsonValue::array();
			for (const std::string &item : items)
				list.push(CJsonValue(item));
			row.set("items", list);
		}
		row.set("rollout", rolloutName(desc.Rollout));
		row.set("group", desc.Group);
		row.set("caption", desc.Caption);
		row.set("label", toJson(NLMTLDOC::nodePropLabel(prop)));
		row.set("kinds", kindsJson(desc.Kinds));
		// where each kind of file stores it
		row.set("max_file", desc.MaxSubId != 0);
		// what the build of the shapes reads, and what a glTF saved from a .max file builds from the node
		row.set("shape_input", nodePropReadByShapeProcess(prop));
		row.set("built_from_gltf", nodePropBuiltFromGltf(prop));
		rows.push(row);
	}
	call.reply(CJsonValue::object().set("properties", rows).set("lod_names_max", (uint32)LodNamesMax));
}

CJsonValue nodeRefJson(const NLMTLDOC::CDocument &model, NLMTLDOC::TSceneNodeId id)
{
	const NLMTLDOC::SSceneNode *n = model.sceneNode(id);
	return CJsonValue::object()
	    .set("id", (uint32)id)
	    .set("name", toJson(n->Name))
	    .set("kind", NLMTLDOC::sceneNodeKindName(n->Kind))
	    .set("kinds", kindsJson(n->PropKinds))
	    .set("edited", model.nodePropsEdited(id))
	    .set("name_edited", model.sceneNodeNameEdited(id));
}

/// One row over nodes: the value or the values, how many nodes store it, whether it takes edits
CJsonValue rowJson(CEditorCtrl &ctrl, const NLMTLDOC::CDocument &model, const std::vector<NLMTLDOC::TSceneNodeId> &nodes, TNodeProp prop)
{
	CJsonValue row = CJsonValue::object();
	row.set("key", nodePropDesc(prop).Key);
	std::vector<std::pair<CPropValue, uint32>> values;
	uint32 reads = 0, stored = 0;
	NLMTLDOC::TSceneNodeId first = NLMTLDOC::NoSceneNode;
	std::vector<NLMTLDOC::TSceneNodeId> readOn;
	CJsonValue unread = CJsonValue::array();
	CJsonValue problems = CJsonValue::array();
	for (NLMTLDOC::TSceneNodeId id : nodes)
	{
		const NLMTLDOC::CNodePropValues *of = model.nodeProps(id);
		if (!NLMTLDOC::nodePropApplies(*model.sceneNode(id), prop))
		{
			// stored on a node the export does not read it on
			if (of->state(prop).Stored)
				unread.push(CJsonValue((uint32)id));
			continue;
		}
		if (first == NLMTLDOC::NoSceneNode)
			first = id;
		readOn.push_back(id);
		++reads;
		stored += of->state(prop).Stored ? 1 : 0;
		const CPropValue value = of->value(prop);
		bool known = false;
		for (std::pair<CPropValue, uint32> &v : values)
		{
			if (v.first == value)
			{
				++v.second;
				known = true;
			}
		}
		if (!known)
			values.push_back(std::make_pair(value, 1u));
		for (const NLMTLDOC::SNodePropProblem &problem : model.nodePropProblems(id))
			if (problem.Prop == prop)
				problems.push(CJsonValue::object()
				        .set("node", (uint32)id)
				        .set("severity", problem.Severity == NLMTLDOC::SeverityError ? "error" : "warning")
				        .set("text", windowJson(ctrl, problem.Text)));
	}
	row.set("nodes", reads);
	row.set("stored", stored);
	if (values.size() == 1)
	{
		row.set("value", propJson(values[0].first));
	}
	else if (values.size() > 1)
	{
		row.set("mixed", true);
		CJsonValue list = CJsonValue::array();
		for (const std::pair<CPropValue, uint32> &v : values)
			list.push(CJsonValue::object().set("value", propJson(v.first)).set("nodes", v.second));
		row.set("values", list);
	}
	if (first != NLMTLDOC::NoSceneNode)
	{
		QString why;
		row.set("editable", model.canEditNodeProp(first, prop, &why));
		if (!why.isEmpty())
			row.set("reason", windowJson(ctrl, why));
	}
	// what the export does not follow of a change of the row (note) and what it makes of its value (consequence) on the nodes it
	// reads the row on: the text every one of them has, else the text of each node that has one (notes, consequences)
	const auto texts = [&](const char *one, const char *each, const std::function<QString(NLMTLDOC::TSceneNodeId)> &textOf) {
		QString common;
		bool same = true;
		CJsonValue list = CJsonValue::array();
		for (size_t i = 0; i < readOn.size(); ++i)
		{
			const QString text = textOf(readOn[i]);
			if (i == 0)
				common = text;
			same = same && text == common;
			if (!text.isEmpty())
				list.push(CJsonValue::object().set("node", (uint32)readOn[i]).set("text", windowJson(ctrl, text)));
		}
		if (same && !common.isEmpty())
			row.set(one, windowJson(ctrl, common));
		else if (!same)
			row.set(each, list);
	};
	texts("note", "notes", [&](NLMTLDOC::TSceneNodeId id) { return model.nodePropNote(id, prop); });
	texts("consequence", "consequences", [&](NLMTLDOC::TSceneNodeId id) { return model.nodePropConsequence(id, prop); });
	if (unread.size())
		row.set("unread_on", unread);
	if (problems.size())
		row.set("problems", problems);
	return row;
}

/// The rows of the call's "keys"; false after failing the call
bool callKeys(CCtrlCall &call, std::vector<TNodeProp> &props)
{
	props.clear();
	const CJsonValue &keys = call.getArgs().get("keys");
	for (uint i = 0; i < keys.size(); ++i)
	{
		const TNodeProp prop = findNodeProp(keys.at(i).getString(std::string()));
		if (prop == NodePropCount)
		{
			call.fail(NLMISC::toString("keys: '%s' is no property (node.catalogue lists them)", keys.at(i).getString(std::string()).c_str()));
			return false;
		}
		props.push_back(prop);
	}
	return true;
}

CJsonValue stateJson(CEditorCtrl &ctrl, const NLMTLDOC::CDocument &model, const std::vector<NLMTLDOC::TSceneNodeId> &nodes, const std::vector<TNodeProp> &props)
{
	CJsonValue r = CJsonValue::object();
	CJsonValue refs = CJsonValue::array();
	for (NLMTLDOC::TSceneNodeId id : nodes)
		refs.push(nodeRefJson(model, id));
	r.set("nodes", refs);
	CJsonValue rows = CJsonValue::array();
	for (TNodeProp prop : props)
		rows.push(rowJson(ctrl, model, nodes, prop));
	r.set("properties", rows);
	return r;
}

void methodGet(CEditorCtrl &ctrl, CCtrlCall &call)
{
	NLMTLDOC::CDocument *model = nodeModel(ctrl, call);
	std::vector<NLMTLDOC::TSceneNodeId> nodes;
	std::vector<TNodeProp> props;
	if (!model || !callNodes(call, *model, "node.get", nodes) || !callKeys(call, props))
		return;
	if (props.empty())
	{
		// every row the export reads on one of the nodes, and every row one of them stores
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			bool use = false;
			for (NLMTLDOC::TSceneNodeId id : nodes)
				use = use || NLMTLDOC::nodePropApplies(*model->sceneNode(id), (TNodeProp)p) || model->nodeProps(id)->state((TNodeProp)p).Stored;
			if (use)
				props.push_back((TNodeProp)p);
		}
	}
	CJsonValue r = stateJson(ctrl, *model, nodes, props);
	// (a kind of file that stores none, and a file whose properties the editor edits none of: its reason comes first)
	QString unstored;
	const bool stores = model->storesNodeProps(&unstored);
	r.set("stores_properties", stores);
	if (!stores && !unstored.isEmpty())
		r.set("reason", windowJson(ctrl, unstored));
	call.reply(r);
}

void methodSet(CEditorCtrl &ctrl, CCtrlCall &call)
{
	NLMTLDOC::CDocument *model = nodeModel(ctrl, call);
	std::vector<NLMTLDOC::TSceneNodeId> nodes;
	if (!model || !callNodes(call, *model, "node.set", nodes))
		return;
	const CJsonValue &given = call.getArgs().get("values");
	std::vector<std::pair<TNodeProp, CPropValue>> values;
	std::vector<TNodeProp> props;
	for (const CJsonValue::TMember &member : given.members())
	{
		const TNodeProp prop = findNodeProp(member.first);
		if (prop == NodePropCount)
		{
			call.fail(NLMISC::toString("values: '%s' is no property (node.catalogue lists them)", member.first.c_str()));
			return;
		}
		CPropValue value;
		std::string error;
		if (!propFromJson(prop, member.second, value, error))
		{
			call.fail(error);
			return;
		}
		values.push_back(std::make_pair(prop, value));
		props.push_back(prop);
	}
	if (values.empty())
	{
		call.fail("node.set needs values: the properties to set, by their keys");
		return;
	}
	if (argBool(call, "check", false))
	{
		// per row, the checks of the edit itself (the document's), with its reason: the answer is the call's
		CJsonValue checks = CJsonValue::array();
		for (const std::pair<TNodeProp, CPropValue> &v : values)
		{
			QString why;
			int changes = 0;
			const bool allowed = model->checkNodePropEdit(nodes, v.first, &v.second, &why, &changes);
			CJsonValue c = CJsonValue::object().set("key", nodePropDesc(v.first).Key).set("allowed", allowed);
			if (allowed)
				c.set("changes", (sint32)changes);
			else
				c.set("reason", windowJson(ctrl, why));
			checks.push(c);
		}
		call.reply(CJsonValue::object().set("checks", checks));
		return;
	}
	QString error;
	const int before = model->undoStack()->index();
	if (!model->setNodeProps(nodes, values, &error))
	{
		failCall(ctrl, call, error);
		return;
	}
	CJsonValue r = stateJson(ctrl, *model, nodes, props);
	r.set("changed", model->undoStack()->index() != before);
	r.set("undo_text", windowJson(ctrl, model->undoStack()->undoText()));
	r.set("dirty", model->isDirty());
	call.reply(r);
}

void methodReset(CEditorCtrl &ctrl, CCtrlCall &call)
{
	NLMTLDOC::CDocument *model = nodeModel(ctrl, call);
	std::vector<NLMTLDOC::TSceneNodeId> nodes;
	std::vector<TNodeProp> props;
	if (!model || !callNodes(call, *model, "node.reset", nodes) || !callKeys(call, props))
		return;
	if (props.empty())
	{
		call.fail("node.reset needs keys: the properties to take out of the nodes");
		return;
	}
	QString error;
	const int before = model->undoStack()->index();
	if (!model->resetNodeProps(nodes, props, &error))
	{
		failCall(ctrl, call, error);
		return;
	}
	CJsonValue r = stateJson(ctrl, *model, nodes, props);
	r.set("changed", model->undoStack()->index() != before);
	if (model->undoStack()->index() == before)
	{
		// why nothing changed, per property: nothing stored, or a property the file keeps in one entry with others at its default
		QStringList why;
		for (TNodeProp prop : props)
		{
			QString unchanged;
			model->checkNodePropEdit(nodes, prop, nullptr, nullptr, nullptr, &unchanged);
			why << (unchanged.isEmpty() ? QString("%1: nothing is stored, the export uses the default already").arg(NLMTLDOC::nodePropLabel(prop)) : unchanged);
		}
		r.set("unchanged", windowJson(ctrl, why));
	}
	r.set("undo_text", windowJson(ctrl, model->undoStack()->undoText()));
	r.set("dirty", model->isDirty());
	call.reply(r);
}

void methodRename(CEditorCtrl &ctrl, CCtrlCall &call)
{
	NLMTLDOC::CDocument *model = nodeModel(ctrl, call);
	if (!model)
		return;
	const sint64 id = call.getArgs().get("node").getInt(-1);
	if (id <= 0 || !model->sceneNode((NLMTLDOC::TSceneNodeId)id))
	{
		call.fail(NLMISC::toString("node: there is no node %d in the scene (scene.nodes lists them)", (sint32)id));
		return;
	}
	const NLMTLDOC::TSceneNodeId node = (NLMTLDOC::TSceneNodeId)id;
	const QString name = argText(call, "name");
	if (argBool(call, "check", false))
	{
		// the checks of the rename itself: the answer is the call's
		QString why;
		int references = 0;
		QStringList consequences;
		const bool allowed = model->checkSceneNodeRename(node, name, &why, &references, &consequences);
		CJsonValue r = CJsonValue::object().set("allowed", allowed);
		if (allowed)
			r.set("references", (sint32)references).set("consequences", windowJson(ctrl, consequences));
		else
			r.set("reason", windowJson(ctrl, why));
		call.reply(r);
		return;
	}
	const QString before = model->sceneNode(node)->Name;
	const int index = model->undoStack()->index();
	// (the endpoint does not ask: it renames, and says what the rename changed for the export besides)
	QString error;
	QStringList consequences;
	if (!model->renameSceneNode(node, name, &error, &consequences))
	{
		failCall(ctrl, call, error);
		return;
	}
	// the node as it is now, and the nodes whose references by name followed it with their properties
	CJsonValue r = CJsonValue::object();
	r.set("node", nodeRefJson(*model, node));
	r.set("old_name", toJson(before));
	r.set("changed", model->undoStack()->index() != index);
	CJsonValue followed = CJsonValue::array();
	uint32 references = 0;
	if (const NLMTLDOC::CRenameSceneNodeCommand *step = model->undoStack()->index() != index
	        ? dynamic_cast<const NLMTLDOC::CRenameSceneNodeCommand *>(model->undoStack()->command(model->undoStack()->index() - 1))
	        : nullptr)
	{
		for (const NLMTLDOC::SNodePropChange &c : step->changes())
		{
			followed.push(CJsonValue::object()
			        .set("node", nodeRefJson(*model, c.Node))
			        .set("key", nodePropDesc(c.Prop).Key)
			        .set("value", propJson(model->nodeProps(c.Node)->value(c.Prop))));
			++references;
		}
	}
	r.set("references", references);
	r.set("followed", followed);
	r.set("consequences", windowJson(ctrl, consequences));
	r.set("undo_text", windowJson(ctrl, model->undoStack()->undoText()));
	r.set("dirty", model->isDirty());
	call.reply(r);
}

} // namespace

void registerNodeMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	addMethod(ctrl, "node.catalogue",
	    "The NeL properties a node of a scene can carry, as the Node page of the window lists them: per property its key, type (bool, int, float, "
	    "string, color, enum, list), the default the export uses for a node that stores nothing, the range of a number, the items of an enumeration "
	    "(a value is the number of an item, from 0), the rollout, group and caption it is shown under, the kinds of node the export reads it on "
	    "(geometry, light, helper, bone, nel_object, patch, camera), whether a .max file stores it (max_file), whether the build of the shapes reads "
	    "it (shape_input), and whether a glTF saved from a .max file builds its shapes from the node's value (built_from_gltf).",
	    CSchema(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodCatalogue(*c, call); });
	addMethod(ctrl, "node.get",
	    "The NeL properties of nodes of a model (nodes, else the selected ones): per property (keys, else every property the export reads on one of "
	    "the nodes or one of them stores) the value the export reads, or mixed with each value and the number of nodes that hold it; how many of the "
	    "nodes the export reads it on (nodes) and how many of those store it (stored: the others export with the default); whether it takes edits "
	    "and why not; what an export of this file does not make of a change of it (note), and what the export makes of its value where it follows "
	    "a change of it (consequence: a texture animation that does not play while Export animated materials is off), each the text every one of "
	    "the nodes has, else per node as notes and consequences ([{node, text}], the nodes that have one); the nodes that store it although the export does not "
	    "read it on them (unread_on); and what is wrong with it (problems: a name several nodes have, or none, a LOD list that names its own node "
	    "or closes a ring of LOD lists, the LOD list of a node that is a LOD of another, which no build reads). stores_properties says whether the editor edits the NeL properties of the nodes of this kind of model, "
	    "with the reason when not. A value is true or false, a number (the number of an item for an enumeration), a text, a color as [r, g, b] "
	    "from 0 to 255, or a list of names. The texts are content of the file. stores_properties is false, with the reason, also for a model of "
	    "which no node takes edits for a reason of the whole file (a glTF saved from a .max file by an earlier version of the tools, a sidecar "
	    "whose node part cannot be used); node.set gives that reason first.",
	    documentArgs(CSchema()
	            .numbers("nodes", "The node ids (default: the selection).", 0, 100000, 1, 4294967295.0)
	            .strings("keys", "Only these properties, by their keys (node.catalogue).", 256)),
	    MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodGet(*c, call); });
	addMethod(ctrl, "node.set",
	    "Stores NeL properties on nodes of a model (nodes, else the selected ones) as one undo step: {\"values\": {\"instance.group\": \"street\", "
	    "\"collision.mesh\": true, \"lod.dist_max\": 150}}. A value goes to every node of the list the export reads the property on; the others are "
	    "not touched, and a node that exports with the value already stores nothing new. Refused with the reason, and nothing of the call is kept, "
	    "when a key is no property, a value is none of its type or outside its range (a number a float does not hold among them), the export reads "
	    "a property on none of the nodes, a name cannot name the file the export writes under it, a LOD list would name its own node or close a "
	    "ring of LOD lists, or the file cannot hold the value (check: true answers per property, by the same checks, whether it would be allowed "
	    "and why not, and how many properties of nodes it would change). The values in the answer are those the file will hold: a text a .max "
	    "file cannot store as given comes back as stored. The edit is in memory: doc.save (with trusted content) writes it.",
	    documentArgs(CSchema()
	            .numbers("nodes", "The node ids (default: the selection).", 0, 100000, 1, 4294967295.0)
	            .object("values", "The properties to store and their values, by their keys (node.catalogue).", true)
	            .boolean("check", "Only tell whether each property would be taken.")),
	    0, [c](CCtrlCall &call) { methodSet(*c, call); });
	addMethod(ctrl, "node.reset",
	    "Takes NeL properties out of nodes of a model (nodes, else the selected ones) as one undo step, whatever the kind of the nodes: the export "
	    "uses the default of each again. A property a .max file keeps in one entry with others (the accelerator's) is set to its default instead. "
	    "Answers with the properties as they are after it; a call that changes nothing (changed: false) says why per property (unchanged). The "
	    "edit is in memory: doc.save (with trusted content) writes it.",
	    documentArgs(CSchema()
	            .numbers("nodes", "The node ids (default: the selection).", 0, 100000, 1, 4294967295.0)
	            .strings("keys", "The properties, by their keys (node.catalogue).", 256, true)),
	    0, [c](CCtrlCall &call) { methodReset(*c, call); });
	addMethod(ctrl, "node.rename",
	    "Gives a node of the scene another name as one undo step, as the name field of the Node page does: the references by name that named the node "
	    "and no other one (the names of LOD lists, the pivots of radial normal groups, the bone scale references) take the new name in the same step, "
	    "and the bone scale reference of the node itself goes on naming the node it named. Refused with the reason, and nothing changes: an empty "
	    "name, a name another node of the scene has (the case of the letters aside), a name that cannot name a file for a node the export names files "
	    "after (its shape, vegetable, character LOD, default animation), a reference that cannot follow, a LOD list that would name its own node or "
	    "close a ring of LOD lists, a name that would make the node a second root of the skeleton (Bip01 at any depth of the scene, in any case of the "
	    "letters), and a node of a model file (a model binds its nodes by their names). The call does not ask: it renames, and says in consequences "
	    "what the rename changed for the export beyond the name of the node, a sentence each: a reference by name that named no node or several and "
	    "names other nodes now (a mesh that a LOD list names loses its own shape), a list of the file that cannot hold a character of the name, an "
	    "Instance shape that names the shape of the old name, the root or a part of a skeleton, a mesh the node is a morph target of, the entries of a "
	    "skeleton weight template and the start of the names of its animation tracks, the shape an instance group places for it, the files the "
	    "export writes under the new name, the name of its instance, cluster or dynamic portal in an instance group, the zone the zone export writes of a patch, and that other files may show "
	    "the node as an XRef object, which the editor does not see. check: true answers, by the checks of the rename itself, whether it would be "
	    "taken (allowed) and why not (reason), how many references would follow (references) and the same consequences, without renaming. Answers "
	    "with the node and its name, the name it had (old_name), whether a step was made (changed: false for the name the node has), the properties "
	    "of the nodes that followed (followed: the node, the key and the value; references: their number), consequences, the undo text and whether "
	    "the model has unsaved edits (dirty). A name is content of the file. The edit is in memory: doc.save (with trusted content) writes it.",
	    documentArgs(CSchema()
	            .number("node", "The node id (scene.nodes).", 1, 4294967295.0, true)
	            .str("name", "The new name.", true)
	            .boolean("check", "Only tell whether the rename would be taken.")),
	    0, [c](CCtrlCall &call) { methodRename(*c, call); });
	addMethod(ctrl, "ui.page",
	    "The page of the panel at the right of the window: node (the NeL properties of the nodes selected in the scene) or material (the current "
	    "material). With page it shows that page, as the switch in the header of the panel does (a click in the Scene panel shows the Node page, "
	    "one in the Materials panel the Material page); it answers the page shown. app.state has it as page.",
	    CSchema().choice("page", "node|material", "The page to show."), 0, [c](CCtrlCall &call) {
		    CMainWindow *window = c->window();
		    if (!window)
		    {
			    call.fail("the window is not there");
			    return;
		    }
		    const QString page = argText(call, "page");
		    if (!page.isEmpty())
			    window->setEditPage(page == "node" ? CMainWindow::PageNode : CMainWindow::PageMaterial);
		    call.reply(CJsonValue::object().set("page", window->editPage() == CMainWindow::PageNode ? "node" : "material"));
	    });
}

} // namespace NLMTLCTRL

/* end of file */
