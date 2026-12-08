/**
 * \file ctrl_material.cpp
 * \brief The material methods of the control endpoint: the material tree of a model, the selection,
 * the parameters of a material by the catalogue's names, edits as the Material panel makes them,
 * presets, the shader type, texture slots, names, animation keys and the built material.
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
#include <QFileInfo>
#include <QUndoStack>

#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "doc/document.h"
#include "doc/param_diff.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/material_rollouts.h"
#include "ui/session_controller.h"
#include "viewport/preview_material.h"
#include "widgets/rollout.h"
#include "widgets/rollout_layout.h"
#include "widgets/texture_browser.h"

#include <nel/3d/material.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>

#include <algorithm>

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

namespace {

/// Ticks of the animation tracks per second
const double s_TicksPerSecond = 4800.0;

/// The edit target refused a request: its reason, for as long as the scope lives
class CRefusal
{
public:
	explicit CRefusal(IMaterialEditTarget *target)
	{
		m_Connection = QObject::connect(target, &IMaterialEditTarget::editRefused, [this](const QString &reason) {
			if (m_Reason.isEmpty())
				m_Reason = reason;
		});
	}
	~CRefusal() { QObject::disconnect(m_Connection); }
	const QString &reason() const { return m_Reason; }
	void clear() { m_Reason.clear(); }

private:
	QMetaObject::Connection m_Connection;
	QString m_Reason;
};

const char *paramTypeOf(const NLMTL::CParamInfo &info)
{
	if (info.isDropDown())
		return "dropdown";
	switch (info.Type)
	{
	case NLMTL::ParamBool: return "bool";
	case NLMTL::ParamInt: return "int";
	case NLMTL::ParamFloat: return "float";
	case NLMTL::ParamPercent: return "percent";
	case NLMTL::ParamColor: return "color";
	default: return "texture";
	}
}

const char *texMapKindName(NLMTL::TTexMapKind kind)
{
	switch (kind)
	{
	case NLMTL::TexMapBitmap: return "bitmap";
	case NLMTL::TexMapMultiBitmap: return "multi_bitmap";
	case NLMTL::TexMapCube: return "cube";
	case NLMTL::TexMapUnsupported: return "unsupported";
	default: return "none";
	}
}

const char *const s_CoordNames[NLMTL::NumTexMatCoords] = { "u_offset", "v_offset", "u_tiling", "v_tiling", "w_angle" };

CMaterialRollouts *rollouts(CEditorCtrl &ctrl)
{
	return ctrl.window()->materialPanel()->rollouts();
}

/// A key of the Maps of the page of a Standard material that is edited in place, as that page shows it: its label,
/// the title of the Maps and the id of its control there. The document holds the Diffuse and the Specular map in
/// texture slots 1 and 2, whose controls of the script's rollouts that page does not show.
bool standardMapsKeyJson(CEditorCtrl &ctrl, const IMaterialEditTarget *target, const NLMTL::CParamKey &key, CJsonValue &p)
{
	const std::string label = target->isStandardInPlace() && !key.isTexField() ? NLMTLDOC::standardMapLabel(key) : std::string();
	if (label.empty())
		return false;
	p.set("label", label);
	if (key.isParam())
		p.set("type", NLMTL::paramInfo(key.Param).Type == NLMTL::ParamTexMap ? "texture" : "bool");
	else
		p.set("type", "bool");
	if (NLMTLUI::CRollout *maps = rollouts(ctrl)->standardMapsRollout())
		p.set("rollout", toUtf8(maps->title()));
	const QWidget *control = rollouts(ctrl)->standardMapsControl(key);
	if (NLMTLUI::CRolloutLayout *layout = control ? rollouts(ctrl)->standardMapsLayout() : nullptr)
	{
		for (const QString &id : layout->ids())
		{
			if (layout->widget(id) == control)
			{
				p.set("control", toUtf8(id));
				break;
			}
		}
	}
	return true;
}

/**
 * Whether the control of a key takes edits, as the Material panel decides it: the script's rules for
 * the current values, a texture slot that holds a bitmap for its placement, an animated coordinate
 * left to its keys, and what the document refuses.
 */
bool controlState(const IMaterialEditTarget *target, const NLMTL::CParamKey &key, bool &visible, QString &reason)
{
	const NLMTL::CEnableState state = target->enableState();
	const NLMTL::CMaterialParams &params = target->params();
	bool enabled;
	visible = true;
	if (key.isStandardField())
	{
		// no rule of the script is about it: the document says whether it takes an edit
		enabled = true;
	}
	else if (key.isTexField())
	{
		const int slot = NLMTL::paramInfo(key.Param).Slot;
		const NLMTL::CTextureSlot &texture = params.Slots[slot];
		enabled = state.Enabled[key.Param] && (texture.Kind == NLMTL::TexMapBitmap || texture.Kind == NLMTL::TexMapMultiBitmap);
		if (!enabled)
			reason = QString("texture %1 holds no bitmap, or its slot is disabled for the current values").arg(slot + 1);
		const sint coord = NLMTL::texFieldInfo(key.Field).TrackCoord;
		if (coord >= 0 && !texture.Tracks[coord].Keys.empty())
		{
			enabled = false;
			reason = QString("%1 is animated (%2 keys); its keys are edited (material.set_track)")
			             .arg(fromUtf8(NLMTL::texFieldInfo(key.Field).Label))
			             .arg(texture.Tracks[coord].Keys.size());
		}
	}
	else
	{
		enabled = state.Enabled[key.Param];
		visible = state.Visible[key.Param];
		if (!enabled)
			reason = "the control is disabled for the current values of the material, as the rules of the NeL Material script have it: change what enables it first";
	}
	if (!target->readOnlyReason().isEmpty())
	{
		reason = target->readOnlyReason();
		return false;
	}
	// what the document refuses lasts (a part of the mesh of a model file, the file version): its reason
	// goes before that of the script's rules for the current values
	QString refused;
	if (!target->canEditParam(key, refused))
	{
		enabled = false;
		reason = refused;
	}
	return enabled;
}

CJsonValue resolutionJson(const IMaterialEditTarget *target, CEditorCtrl &ctrl, const std::string &authored)
{
	CJsonValue r = CJsonValue::object();
	// the file as the material stores it, which the panel shows: a text of the window
	r.set("authored", windowJson(ctrl, fromUtf8(authored)));
	if (authored.empty())
		return r;
	const STextureResolution resolution = target->resolveTexture(authored);
	if (resolution.ok())
		r.set("resolved", windowJson(ctrl, relativeToGraphics(ctrl, resolution.Path)));
	if (!resolution.Message.isEmpty())
		r.set("message", windowJson(ctrl, resolution.Message));
	return r;
}

CJsonValue keyJson(CEditorCtrl &ctrl, const IMaterialEditTarget *target, const NLMTL::CParamKey &key, bool details)
{
	CJsonValue p = CJsonValue::object();
	p.set("name", keyName(key));
	const NLMTL::CParamValue value = NLMTL::getValue(target->params(), key);
	// a text value (a file the material stores) as the panel shows it
	p.set("value", value.type() == NLMTL::CParamValue::TypeString ? windowJson(ctrl, fromUtf8(value.asString())) : valueToJson(value));
	bool visible = true;
	QString reason;
	const bool hasControl = rollouts(ctrl)->control(key) != nullptr;
	const bool enabled = controlState(target, key, visible, reason);
	p.set("enabled", hasControl && enabled);
	if (!hasControl)
		p.set("reason", "it has no control of its own in the Material panel");
	else if (!enabled)
		p.set("reason", windowJson(ctrl, reason));
	if (!visible)
		p.set("visible", false);
	if (details && standardMapsKeyJson(ctrl, target, key, p))
		return p;
	if (key.isStandardField())
	{
		if (details)
			p.set("label", NLMTL::standardFieldInfo(key.Standard).Label);
		return p;
	}
	if (key.isTexField())
	{
		const NLMTL::CTexFieldInfo &info = NLMTL::texFieldInfo(key.Field);
		// what the export makes of the placement beside its values, as the tooltip of its rows says it
		if (NLMTLDOC::isPlacementRow(key.Field))
		{
			const std::string placement = NLMTLDOC::placementNote(target->params(), (uint)NLMTL::paramInfo(key.Param).Slot);
			if (!placement.empty())
				p.set("placement_note", windowJson(ctrl, fromUtf8(placement)));
		}
		if (details)
		{
			p.set("label", info.Label);
			if (info.HasRange)
				p.set("range", CJsonValue::object().set("min", (double)info.RangeMin).set("max", (double)info.RangeMax).set("step", (double)info.Step));
			if (!info.Keywords.empty())
			{
				CJsonValue items = CJsonValue::array();
				for (const std::string &keyword : info.Keywords)
					items.push(CJsonValue(keyword));
				p.set("items", items);
			}
			if (key.Field == NLMTL::TexFieldUAngle || key.Field == NLMTL::TexFieldVAngle || key.Field == NLMTL::TexFieldWAngle)
				p.set("unit", "radians (the panel shows degrees)");
		}
		return p;
	}
	const NLMTL::CParamInfo &info = NLMTL::paramInfo(key.Param);
	if (info.isDropDown() && value.asInt() >= 1 && (size_t)value.asInt() <= info.Items.size())
		p.set("item", info.Items[value.asInt() - 1]);
	for (const NLMTL::CParamNote &note : target->params().Notes)
	{
		if (note.Param == key.Param)
			p.set("note", note.Text);
	}
	if (!details)
		return p;
	p.set("type", paramTypeOf(info));
	p.set("label", info.Label);
	if (!info.RowLabel.empty())
		p.set("row_label", info.RowLabel);
	if (!info.Group.empty())
		p.set("group", info.Group);
	p.set("rollout", NLMTL::rolloutTitle(info.Rollout));
	if (!info.Control.empty())
		p.set("control", info.Control);
	if (info.HasRange)
	{
		// (a Standard material has the ranges of the modelling program for some of its values)
		float lowest = info.RangeMin, highest = info.RangeMax;
		target->paramRange(key, lowest, highest);
		p.set("range", CJsonValue::object().set("min", (double)lowest).set("max", (double)highest).set("step", (double)info.Step));
	}
	if (info.Type == NLMTL::ParamPercent)
		p.set("unit", "fraction 0 to 1 (the panel shows percent)");
	else if (info.Type == NLMTL::ParamColor)
		p.set("unit", "[red, green, blue], 0 to 1 each");
	if (info.isDropDown())
	{
		CJsonValue items = CJsonValue::array();
		for (const std::string &item : info.Items)
			items.push(CJsonValue(item));
		p.set("items", items);
	}
	if (!info.Tooltip.empty())
		p.set("tooltip", info.Tooltip);
	if (info.Since > NLMTL::ScriptVersion14)
		p.set("since_script_version", info.Since);
	return p;
}

CJsonValue changeJson(CEditorCtrl &ctrl, const IMaterialEditTarget *target, uint slot, STextureChange::TKind kind)
{
	QString reason;
	const bool can = target->canChangeTexture(slot, kind, reason);
	CJsonValue c = CJsonValue::object().set("available", can);
	if (!can)
		c.set("reason", windowJson(ctrl, reason));
	return c;
}

CJsonValue slotJson(CEditorCtrl &ctrl, const IMaterialEditTarget *target, uint slot, bool details)
{
	const NLMTL::CMaterialParams &params = target->params();
	const NLMTL::CTextureSlot &texture = params.Slots[slot];
	const NLMTL::CEnableState state = target->enableState();
	CJsonValue s = CJsonValue::object();
	s.set("slot", slot + 1);
	s.set("param", NLMTL::paramInfo(NLMTL::textureParam(slot)).Name);
	// (a Standard material that is edited in place holds its Diffuse and Specular maps in slots 1 and 2)
	const std::string map = target->isStandardInPlace() ? NLMTLDOC::standardMapLabel(NLMTL::CParamKey(NLMTL::textureParam(slot))) : std::string();
	s.set("caption", map.empty() ? state.SlotCaption[slot] : map);
	s.set("enabled", texture.Enabled);
	s.set("texgen", texture.TexGen);
	s.set("kind", texMapKindName(texture.Kind));
	if (!texture.Name.empty())
		s.set("texmap_name", texture.Name);
	if (!texture.ClassName.empty())
		s.set("class", texture.ClassName);
	s.set("file", resolutionJson(target, ctrl, texture.File));
	if (texture.Kind == NLMTL::TexMapMultiBitmap)
	{
		CJsonValue files = CJsonValue::array();
		for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
			files.push(resolutionJson(target, ctrl, texture.MultiFiles[k]).set("index", k + 1));
		s.set("multi_files", files);
	}
	if (texture.Kind == NLMTL::TexMapCube)
	{
		CJsonValue files = CJsonValue::array();
		for (uint k = 0; k < NLMTL::NumCubeFaces; ++k)
			files.push(resolutionJson(target, ctrl, texture.CubeFiles[k]).set("face", k));
		s.set("cube_files", files);
	}
	CJsonValue fields = CJsonValue::array();
	static const NLMTL::TTexField s_Placement[] = { NLMTL::TexFieldUOffset, NLMTL::TexFieldVOffset, NLMTL::TexFieldUTiling, NLMTL::TexFieldVTiling,
		NLMTL::TexFieldUAngle, NLMTL::TexFieldVAngle, NLMTL::TexFieldWAngle, NLMTL::TexFieldWrapU, NLMTL::TexFieldWrapV, NLMTL::TexFieldMapChannel,
		NLMTL::TexFieldCropApply, NLMTL::TexFieldCropU, NLMTL::TexFieldCropV, NLMTL::TexFieldCropW, NLMTL::TexFieldCropH };
	for (NLMTL::TTexField field : s_Placement)
		fields.push(keyJson(ctrl, target, NLMTL::CParamKey(NLMTL::textureParam(slot), field), details));
	s.set("placement", fields);
	CJsonValue animated = CJsonValue::array();
	for (uint c = 0; c < NLMTL::NumTexMatCoords; ++c)
	{
		if (!texture.Tracks[c].Keys.empty())
			animated.push(CJsonValue(s_CoordNames[c]));
	}
	if (animated.size() > 0)
		s.set("animated", animated);
	CJsonValue changes = CJsonValue::object();
	changes.set("set_file", changeJson(ctrl, target, slot, STextureChange::SetFile));
	changes.set("clear", changeJson(ctrl, target, slot, STextureChange::Clear));
	changes.set("set_kind", changeJson(ctrl, target, slot, STextureChange::SetKind));
	changes.set("set_multi_file", changeJson(ctrl, target, slot, STextureChange::SetMultiFile));
	changes.set("clear_multi_file", changeJson(ctrl, target, slot, STextureChange::ClearMultiFile));
	s.set("changes", changes);
	return s;
}

CJsonValue problemsJson(CEditorCtrl &ctrl, const IMaterialEditTarget *target)
{
	const QStringList problems = target->problems();
	const QVector<int> levels = target->problemLevels();
	CJsonValue list = CJsonValue::array();
	for (int i = 0; i < problems.size(); ++i)
	{
		const int level = i < levels.size() ? levels[i] : ProblemError;
		CJsonValue p = CJsonValue::object();
		p.set("level", level == ProblemInformation ? "info" : (level == ProblemWarning ? "warning" : "error"));
		p.set("text", windowJson(ctrl, problems[i]));
		list.push(p);
	}
	return list;
}

CJsonValue entryJson(CEditorCtrl &ctrl, IEditorDocument *document, const SMaterialEntry &entry)
{
	IMaterialList *list = document->materials();
	CJsonValue m = CJsonValue::object();
	m.set("id", (uint64)entry.Id);
	m.set("name", toJson(entry.Name));
	m.set("kind", toJson(SMaterialEntry::kindName(entry.Kind)));
	if (entry.ReadOnly)
		m.set("read_only", true);
	if (!entry.Problem.isEmpty())
		m.set("problem", windowJson(ctrl, entry.Problem));
	m.set("revision", (uint64)entry.Revision);
	if (entry.Parent != 0)
	{
		m.set("parent", (uint64)entry.Parent);
		m.set("parent_slot", (sint32)(entry.ParentSlot + 1));
	}
	CSessionController *controller = ctrl.controller();
	if (controller && controller->activeDocument() == document && controller->editedMaterial() == entry.Id)
		m.set("selected", true);
	if (entry.Kind == SMaterialEntry::KindMultiSub)
	{
		CJsonValue slotList = CJsonValue::array();
		for (const SSubMaterialSlot &slot : list->subMaterials(entry.Id))
		{
			CJsonValue s = CJsonValue::object();
			s.set("slot", (sint32)(slot.Slot + 1));
			s.set("stored_id", (sint32)slot.StoredId);
			s.set("material", (uint64)slot.Material);
			if (!slot.SlotName.isEmpty())
				s.set("slot_name", toJson(slot.SlotName));
			if (slot.HasEnable)
				s.set("enabled", slot.Enabled);
			slotList.push(s);
		}
		m.set("slots", slotList);
		QString reason;
		const bool editable = list->canEditStructure(entry.Id, reason);
		m.set("structure_editable", editable);
		if (!editable)
			m.set("structure_reason", windowJson(ctrl, reason));
	}
	else if (IMaterialEditTarget *target = list->editTarget(entry.Id))
	{
		if (!target->readOnlyReason().isEmpty())
			m.set("read_only_reason", windowJson(ctrl, target->readOnlyReason()));
		const CJsonValue problems = problemsJson(ctrl, target);
		if (problems.size() > 0)
			m.set("problems", problems);
	}
	return m;
}

void methodTree(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	IMaterialList *list = document->materials();
	// the top level in the grid's order, then the sub-materials of each Multi/Sub-Object
	QVector<TMaterialId> ids = list->topLevel();
	const int topCount = ids.size();
	for (int i = 0; i < ids.size(); ++i)
	{
		for (const SSubMaterialSlot &slot : list->subMaterials(ids[i]))
		{
			if (slot.Material != 0 && !ids.contains(slot.Material))
				ids.append(slot.Material);
		}
	}
	CJsonValue materials = CJsonValue::array();
	for (int i = 0; i < ids.size(); ++i)
	{
		SMaterialEntry entry;
		if (!list->entry(ids[i], entry))
			continue;
		CJsonValue m = entryJson(ctrl, document, entry);
		m.set("top_level", i < topCount);
		materials.push(m);
	}
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
	r.set("materials", materials);
	call.reply(r);
}

void methodSelect(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	if (!ctrl.controller() || ctrl.controller()->activeDocument() != document)
	{
		call.fail("the model is not the scene: doc.open opens it in place of the scene, then a material of it can be selected");
		return;
	}
	if (call.getArgs().get("material").isNull() && argText(call, "name").isEmpty())
	{
		call.fail("material.select needs material (an id) or name");
		return;
	}
	const TMaterialId id = callMaterial(ctrl, call, document);
	if (id == 0)
		return;
	// as a click on the slot in Materials, and on the slot of a Multi/Sub-Object
	if (!ctrl.controller()->selectMaterial(id))
	{
		call.fail("the material could not be selected in the Materials panel");
		return;
	}
	SMaterialEntry entry;
	document->materials()->entry(ctrl.controller()->editedMaterial(), entry);
	CJsonValue r = CJsonValue::object();
	r.set("selected", (uint64)ctrl.controller()->editedMaterial());
	r.set("name", toJson(entry.Name));
	r.set("title", windowJson(ctrl, ctrl.window()->materialPanel()->title()));
	call.reply(r);
}

void methodGet(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	TMaterialId id = 0;
	IMaterialEditTarget *target = callTarget(ctrl, call, document, id);
	if (!target)
		return;
	const bool details = argBool(call, "details", true);
	const NLMTL::CMaterialParams &params = target->params();
	CJsonValue r = CJsonValue::object();
	r.set("material", (uint64)id);
	r.set("name", params.Name);
	r.set("title", windowJson(ctrl, target->title()));
	r.set("kind", params.Kind == NLMTL::MaterialNel ? "nel" : "other");
	// (the version of the NeL Material script: a material of another class has none)
	if (params.Kind == NLMTL::MaterialNel)
		r.set("script_version", params.Version);
	r.set("standard_in_place", target->isStandardInPlace());
	if (!target->readOnlyReason().isEmpty())
		r.set("read_only_reason", windowJson(ctrl, target->readOnlyReason()));
	r.set("problems", problemsJson(ctrl, target));
	const NLMTL::CEnableState state = target->enableState();
	r.set("alpha_presets", state.AlphaPresets);
	r.set("stage_presets", state.StagePresets);

	const CJsonValue &keys = call.getArgs().get("keys");
	CJsonValue list = CJsonValue::array();
	if (keys.isArray())
	{
		for (uint i = 0; i < keys.size(); ++i)
		{
			NLMTL::CParamKey key;
			if (!parseKey(keys.at(i).getString(), key))
			{
				call.fail("there is no parameter '" + keys.at(i).getString() + "' in the catalogue (a script parameter, or <texture parameter>.<field>)");
				return;
			}
			list.push(keyJson(ctrl, target, key, details));
		}
		r.set("params", list);
		call.reply(r);
		return;
	}
	const QString rolloutFilter = argText(call, "rollout");
	for (const NLMTL::CParamInfo &info : NLMTL::paramCatalogue())
	{
		if (info.Type == NLMTL::ParamTexMap)
			continue;
		if (!rolloutFilter.isEmpty() && rolloutFilter != fromUtf8(NLMTL::rolloutTitle(info.Rollout)))
			continue;
		list.push(keyJson(ctrl, target, NLMTL::CParamKey(info.Id), details));
	}
	// the values of a Standard material that no parameter of the script holds, and what its Opacity map slot holds
	if (target->isStandardInPlace())
	{
		if (rolloutFilter.isEmpty())
			for (uint f = 0; f < (uint)NLMTL::NumStandardFields; ++f)
				list.push(keyJson(ctrl, target, NLMTL::CParamKey((NLMTL::TStandardField)f), details));
		CJsonValue opacity = CJsonValue::object();
		opacity.set("present", params.OpacityMap.Present);
		opacity.set("enabled", params.OpacityMap.Enabled);
		if (params.OpacityMap.Present)
		{
			opacity.set("class", windowJson(ctrl, fromUtf8(params.OpacityMap.ClassName)));
			opacity.set("name", windowJson(ctrl, fromUtf8(params.OpacityMap.Name)));
		}
		r.set("opacity_map", opacity);
	}
	r.set("params", list);
	if (rolloutFilter.isEmpty() || rolloutFilter == fromUtf8(NLMTL::rolloutTitle(NLMTL::RolloutTextures)))
	{
		CJsonValue slotList = CJsonValue::array();
		for (uint slot = 0; slot < NLMTL::NumTextureSlots; ++slot)
			slotList.push(slotJson(ctrl, target, slot, details));
		r.set("slots", slotList);
	}
	call.reply(r);
}

/// After an edit: the values of the keys and the step it made
CJsonValue editResult(CEditorCtrl &ctrl, IEditorDocument *document, IMaterialEditTarget *target, TMaterialId id, const std::vector<NLMTL::CParamKey> &keys)
{
	CJsonValue r = CJsonValue::object();
	r.set("material", (uint64)id);
	CJsonValue values = CJsonValue::object();
	for (const NLMTL::CParamKey &key : keys)
		values.set(keyName(key), valueToJson(NLMTL::getValue(target->params(), key)));
	r.set("values", values);
	if (QUndoStack *stack = document->undoStack())
	{
		r.set("undo_text", windowJson(ctrl, stack->undoText()));
		r.set("undo_index", (sint32)stack->index());
	}
	r.set("dirty", document->isDirty());
	Q_UNUSED(ctrl);
	return r;
}

void methodSet(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	TMaterialId id = 0;
	IMaterialEditTarget *target = callTarget(ctrl, call, document, id);
	if (!target)
		return;
	if (!target->readOnlyReason().isEmpty())
	{
		failCall(ctrl, call, "the material cannot be edited: " + target->readOnlyReason());
		return;
	}
	// every change is checked before the first one is made, as the panel offers only what it takes
	const CJsonValue &values = call.getArgs().get("values");
	if (values.size() == 0)
	{
		call.fail("values is empty: give {\"<parameter>\": <value>, ...}");
		return;
	}
	struct SChange
	{
		NLMTL::CParamKey Key;
		NLMTL::CParamValue Value;
		NLMTL::CParamValue Before;
	};
	std::vector<SChange> changes;
	std::vector<NLMTL::CParamKey> keys;
	for (const CJsonValue::TMember &member : values.members())
	{
		SChange change;
		if (!parseKey(member.first, change.Key))
		{
			call.fail("there is no parameter '" + member.first + "' in the catalogue (a script parameter, or <texture parameter>.<field>; material.get lists them)");
			return;
		}
		if (change.Key.isParam() && NLMTL::paramInfo(change.Key.Param).Type == NLMTL::ParamTexMap)
		{
			call.fail(member.first + " is a texture slot: its file and kind change with material.texture, its placement with " + member.first + ".<field>");
			return;
		}
		if (change.Key.isTexField() && (change.Key.Field == NLMTL::TexFieldKind || change.Key.Field == NLMTL::TexFieldFile || (change.Key.Field >= NLMTL::TexFieldMultiFile1 && change.Key.Field < NLMTL::TexFieldUOffset)))
		{
			call.fail(member.first + " changes with material.texture, as the map button and the Select Texture dialog change it");
			return;
		}
		if (change.Key.Param == NLMTL::P_iShaderType && values.size() > 1)
		{
			call.fail("iShaderType sets the flags derived from it too: change it alone (material.shader), then the rest");
			return;
		}
		std::string error;
		if (!valueFromJson(change.Key, member.second, change.Value, error))
		{
			call.fail(error);
			return;
		}
		if (!rollouts(ctrl)->control(change.Key))
		{
			call.fail(member.first + " has no control in the Material panel, so no user sets it: it follows from other parameters");
			return;
		}
		bool visible = true;
		QString reason;
		if (!controlState(target, change.Key, visible, reason))
		{
			call.fail(member.first + " cannot be edited now: " + toUtf8(reason), CJsonValue::object().set("key", member.first));
			return;
		}
		change.Before = NLMTL::getValue(target->params(), change.Key);
		changes.push_back(change);
		keys.push_back(change.Key);
	}

	CRefusal refusal(target);
	if (changes.size() == 1)
	{
		if (changes[0].Key.Param == NLMTL::P_iShaderType)
			target->requestPreset(PresetShaderType, changes[0].Value.asInt());
		else
			target->requestEdit(changes[0].Key, changes[0].Value, SInteraction::single());
		if (!refusal.reason().isEmpty())
		{
			call.fail(keyName(changes[0].Key) + " was refused: " + toUtf8(refusal.reason()), CJsonValue::object().set("key", keyName(changes[0].Key)));
			return;
		}
		call.reply(editResult(ctrl, document, target, id, keys));
		return;
	}
	// one gesture, so one undo step; a refusal takes back what came before it
	const quint64 gesture = SInteraction::newId();
	target->requestEdit(changes[0].Key, changes[0].Before, SInteraction::make(SInteraction::Begin, gesture));
	size_t applied = 0;
	for (; applied < changes.size(); ++applied)
	{
		target->requestEdit(changes[applied].Key, changes[applied].Value, SInteraction::make(SInteraction::Update, gesture));
		if (!refusal.reason().isEmpty())
			break;
	}
	if (applied < changes.size())
	{
		const QString reason = refusal.reason();
		for (size_t i = applied; i > 0; --i)
			target->requestEdit(changes[i - 1].Key, changes[i - 1].Before, SInteraction::make(SInteraction::Update, gesture));
		target->requestEdit(changes[0].Key, changes[0].Before, SInteraction::make(SInteraction::Cancel, gesture));
		call.fail(keyName(changes[applied].Key) + " was refused, and nothing of the call was kept: " + toUtf8(reason),
		    CJsonValue::object().set("key", keyName(changes[applied].Key)));
		return;
	}
	target->requestEdit(changes.back().Key, changes.back().Value, SInteraction::make(SInteraction::End, gesture));
	call.reply(editResult(ctrl, document, target, id, keys));
}

void methodPreset(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	TMaterialId id = 0;
	IMaterialEditTarget *target = callTarget(ctrl, call, document, id);
	if (!target)
		return;
	const QString kind = argText(call, "kind");
	const NLMTL::CEnableState state = target->enableState();
	CRefusal refusal(target);
	std::vector<NLMTL::CParamKey> keys;
	if (kind == "alpha")
	{
		const QString preset = argText(call, "preset");
		NLMTL::TAlphaPreset value = NLMTL::AlphaPresetBlend;
		if (preset == "additive")
			value = NLMTL::AlphaPresetAdditive;
		else if (preset == "alpha_additive")
			value = NLMTL::AlphaPresetAlphaAdditive;
		else if (preset != "blend")
		{
			call.fail("an alpha preset is blend, additive or alpha_additive (Setup Blend, Setup Additive, Setup Alpha Additive)");
			return;
		}
		if (!state.AlphaPresets)
		{
			call.fail("the buttons of the Alpha group are disabled for the current values of the material (turn bAlphaBlend on first)");
			return;
		}
		target->requestPreset(PresetAlpha, (sint32)value);
		keys.push_back(NLMTL::CParamKey(NLMTL::P_iBlendSrcFunc));
		keys.push_back(NLMTL::CParamKey(NLMTL::P_iBlendDestFunc));
	}
	else
	{
		// the Setup Stage drop-down's item, then Setup Texture Slots
		const NLMTL::CParamInfo &info = NLMTL::paramInfo(NLMTL::P_iShader);
		const QString preset = argText(call, "preset");
		static const char *const s_Names[] = { "single_texture", "add_two_textures", "mul_two_textures", "blend_two_textures", "blend_mask", "mix_two_textures" };
		sint32 value = 0;
		for (int i = 0; i < 6; ++i)
		{
			if (preset == s_Names[i])
				value = i + 1;
		}
		for (size_t i = 0; i < info.Items.size() && value == 0; ++i)
		{
			if (preset == fromUtf8(info.Items[i]))
				value = (sint32)i + 1;
		}
		if (value == 0)
		{
			call.fail("a stage preset is single_texture, add_two_textures, mul_two_textures, blend_two_textures, blend_mask or mix_two_textures, or the text of an item of the "
			          "Setup Stage drop-down");
			return;
		}
		if (!state.StagePresets)
		{
			call.fail("Setup Texture Slots is disabled for the current values of the material");
			return;
		}
		target->requestPreset(PresetStage, value);
		keys.push_back(NLMTL::CParamKey(NLMTL::P_iShader));
	}
	if (!refusal.reason().isEmpty())
	{
		failCall(ctrl, call, "the preset was refused: " + refusal.reason());
		return;
	}
	call.reply(editResult(ctrl, document, target, id, keys));
}

void methodShader(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	TMaterialId id = 0;
	IMaterialEditTarget *target = callTarget(ctrl, call, document, id);
	if (!target)
		return;
	const NLMTL::CParamKey key(NLMTL::P_iShaderType);
	NLMTL::CParamValue value;
	std::string error;
	if (!valueFromJson(key, call.getArgs().get("shader"), value, error))
	{
		call.fail(error);
		return;
	}
	const NLMTL::CParamInfo &info = NLMTL::paramInfo(NLMTL::P_iShaderType);
	if (value.asInt() < 1 || (size_t)value.asInt() > info.Items.size())
	{
		call.fail(NLMISC::toString("the shader type is 1 to %u, or the text of its item", (uint)info.Items.size()));
		return;
	}
	bool visible = true;
	QString reason;
	if (!controlState(target, key, visible, reason))
	{
		failCall(ctrl, call, "the shader type cannot be changed now: " + reason);
		return;
	}
	CRefusal refusal(target);
	target->requestPreset(PresetShaderType, value.asInt());
	if (!refusal.reason().isEmpty())
	{
		failCall(ctrl, call, "the shader type was refused: " + refusal.reason());
		return;
	}
	std::vector<NLMTL::CParamKey> keys;
	keys.push_back(key);
	CJsonValue r = editResult(ctrl, document, target, id, keys);
	r.set("shader", info.Items[target->params().iShaderType - 1]);
	call.reply(r);
}

void methodTexture(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	TMaterialId id = 0;
	IMaterialEditTarget *target = callTarget(ctrl, call, document, id);
	if (!target)
		return;
	STextureChange change;
	change.Slot = (uint)argInt(call, "slot", 1) - 1;
	const QString action = argText(call, "action");
	if (action == "set_file" || action == "set_multi_file")
	{
		const QString given = argText(call, "file");
		if (given.isEmpty())
		{
			failCall(ctrl, call, action + " needs file, relative to the graphics folder (project.texture_folders lists the folders the dialog offers)");
			return;
		}
		QString error;
		if (!graphicsPath(ctrl, given, change.AbsolutePath, error))
		{
			failCall(ctrl, call, error);
			return;
		}
		const QFileInfo info(change.AbsolutePath);
		if (!info.isFile())
		{
			failCall(ctrl, call, QString("'%1' is not a file").arg(given));
			return;
		}
		if (!NLMTLUI::CTextureListModel::isSupportedFile(info.fileName()))
		{
			failCall(ctrl, call, QString("'%1' is not a texture file the Select Texture dialog lists (%2)").arg(given, NLMTLUI::CTextureListModel::supportedExtensions().join(", ")));
			return;
		}
		change.Kind = action == "set_file" ? STextureChange::SetFile : STextureChange::SetMultiFile;
	}
	else if (action == "clear")
	{
		change.Kind = STextureChange::Clear;
	}
	else if (action == "clear_multi_file")
	{
		change.Kind = STextureChange::ClearMultiFile;
	}
	else
	{
		change.Kind = STextureChange::SetKind;
		const QString kind = argText(call, "kind");
		if (kind != "bitmap" && kind != "multi_bitmap")
		{
			call.fail("set_kind needs kind: bitmap or multi_bitmap (the Bitmap and Multi Bitmap entries of the map button's menu)");
			return;
		}
		change.NewKind = kind == "bitmap" ? NLMTL::TexMapBitmap : NLMTL::TexMapMultiBitmap;
	}
	if (change.Kind == STextureChange::SetMultiFile || change.Kind == STextureChange::ClearMultiFile)
	{
		if (call.getArgs().get("index").isNull())
		{
			failCall(ctrl, call, action + " needs index, the ID of the file in the multi bitmap (1 to 8)");
			return;
		}
		change.MultiIndex = (int)argInt(call, "index", 1) - 1;
		if (target->params().Slots[change.Slot].Kind != NLMTL::TexMapMultiBitmap)
		{
			call.fail(NLMISC::toString("texture %u is not a Multi Bitmap: set_kind makes it one", change.Slot + 1));
			return;
		}
	}
	QString reason;
	if (!target->canChangeTexture(change.Slot, change.Kind, reason))
	{
		failCall(ctrl, call, QString("texture %1 cannot change so: %2").arg(change.Slot + 1).arg(reason));
		return;
	}
	CRefusal refusal(target);
	target->requestTextureChange(change);
	if (!refusal.reason().isEmpty())
	{
		failCall(ctrl, call, QString("the change of texture %1 was refused: %2").arg(change.Slot + 1).arg(refusal.reason()));
		return;
	}
	CJsonValue r = slotJson(ctrl, target, change.Slot, false);
	if (QUndoStack *stack = document->undoStack())
		r.set("undo_text", windowJson(ctrl, stack->undoText()));
	r.set("dirty", document->isDirty());
	call.reply(r);
}

void methodRename(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	const TMaterialId id = callMaterial(ctrl, call, document);
	if (id == 0)
		return;
	NLMTLDOC::CDocument *doc = docOf(ctrl, document);
	if (!doc)
	{
		call.fail("this model has no document of its own to rename a material in");
		return;
	}
	QString error;
	if (!doc->rename((NLMTLDOC::TNodeId)id, argText(call, "new_name"), &error))
	{
		failCall(ctrl, call, "the material was not renamed: " + error);
		return;
	}
	SMaterialEntry entry;
	document->materials()->entry(id, entry);
	CJsonValue r = CJsonValue::object().set("material", (uint64)id).set("name", toJson(entry.Name));
	r.set("undo_text", windowJson(ctrl, document->undoStack()->undoText()));
	r.set("dirty", document->isDirty());
	call.reply(r);
}

CJsonValue trackJson(CEditorCtrl &ctrl, uint slot, uint coord, const NLMTL::CParamTrack &track, const NLMTLDOC::CDocument *doc, TMaterialId id)
{
	CJsonValue t = CJsonValue::object();
	t.set("slot", slot + 1);
	t.set("coord", s_CoordNames[coord]);
	t.set("field", NLMTL::texFieldInfo(NLMTL::texMatCoordField((NLMTL::TTexMatCoord)coord)).Name);
	t.set("interpolation", track.Interpolation == NLMTL::CParamTrack::Linear ? "linear" : (track.Interpolation == NLMTL::CParamTrack::Bezier ? "bezier" : "other"));
	// what the document says of its keys (a linear track, a file that can take the edit), with the reason
	QString reason;
	const bool editable = doc ? doc->canEditTrack((NLMTLDOC::TNodeId)id, slot, (NLMTL::TTexMatCoord)coord, &reason) : track.Interpolation == NLMTL::CParamTrack::Linear;
	t.set("editable", editable);
	if (!editable && !reason.isEmpty())
		t.set("reason", windowJson(ctrl, reason));
	if (!track.ControllerClass.empty())
		t.set("controller", track.ControllerClass);
	if (track.HasRange)
	{
		CJsonValue range = CJsonValue::array();
		range.push(CJsonValue((sint32)track.RangeBegin));
		range.push(CJsonValue((sint32)track.RangeEnd));
		t.set("range", range);
	}
	CJsonValue keys = CJsonValue::array();
	for (const NLMTL::CTrackKey &key : track.Keys)
	{
		CJsonValue k = CJsonValue::object();
		k.set("ticks", (sint32)key.Time);
		k.set("seconds", key.Time / s_TicksPerSecond);
		k.set("value", QString::number(key.Value, 'g', 7).toDouble());
		keys.push(k);
	}
	t.set("keys", keys);
	return t;
}

void methodTracks(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	TMaterialId id = 0;
	IMaterialEditTarget *target = callTarget(ctrl, call, document, id);
	if (!target)
		return;
	const NLMTLDOC::CDocument *doc = docOf(ctrl, document);
	CJsonValue tracks = CJsonValue::array();
	for (uint slot = 0; slot < NLMTL::NumTextureSlots; ++slot)
	{
		for (uint coord = 0; coord < NLMTL::NumTexMatCoords; ++coord)
		{
			const NLMTL::CParamTrack &track = target->params().Slots[slot].Tracks[coord];
			if (!track.empty())
				tracks.push(trackJson(ctrl, slot, coord, track, doc, id));
		}
	}
	CJsonValue r = CJsonValue::object().set("material", (uint64)id).set("tracks", tracks).set("ticks_per_second", s_TicksPerSecond);
	call.reply(r);
}

void methodSetTrack(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	TMaterialId id = 0;
	IMaterialEditTarget *target = callTarget(ctrl, call, document, id);
	if (!target)
		return;
	NLMTLDOC::CDocument *doc = docOf(ctrl, document);
	if (!doc)
	{
		call.fail("this model has no document of its own to edit animation keys in");
		return;
	}
	const uint slot = (uint)argInt(call, "slot", 1) - 1;
	uint coord = 0;
	while (coord < NLMTL::NumTexMatCoords && argText(call, "coord") != QLatin1String(s_CoordNames[coord]))
		++coord;
	const NLMTL::CParamTrack &current = target->params().Slots[slot].Tracks[coord];
	if (current.Interpolation != NLMTL::CParamTrack::Linear)
	{
		call.fail("the track is not linear: its keys are kept as information and not edited");
		return;
	}
	QString why;
	if (!doc->canEditTrack((NLMTLDOC::TNodeId)id, slot, (NLMTL::TTexMatCoord)coord, &why))
	{
		failCall(ctrl, call, "the keys of the track cannot be edited: " + why);
		return;
	}
	NLMTL::CParamTrack track = current;
	track.Keys.clear();
	const CJsonValue &keys = call.getArgs().get("keys");
	for (uint i = 0; i < keys.size(); ++i)
	{
		const CJsonValue &k = keys.at(i);
		if (!k.isArray() || k.size() != 2 || !k.at(0).isNumber() || !k.at(1).isNumber() || k.at(0).getNumber() != std::floor(k.at(0).getNumber())
		    || std::fabs(k.at(0).getNumber()) > 2147483647.0 || std::fabs(k.at(1).getNumber()) > 3.0e38)
		{
			call.fail(NLMISC::toString("keys[%u] is not [ticks, value]: a whole number of ticks (4800 a second) and a number", i));
			return;
		}
		track.Keys.push_back(NLMTL::CTrackKey((sint32)k.at(0).getNumber(), (float)k.at(1).getNumber()));
	}
	std::sort(track.Keys.begin(), track.Keys.end(), [](const NLMTL::CTrackKey &a, const NLMTL::CTrackKey &b) { return a.Time < b.Time; });
	for (size_t i = 1; i < track.Keys.size(); ++i)
	{
		if (track.Keys[i].Time == track.Keys[i - 1].Time)
		{
			call.fail(NLMISC::toString("two keys at %d ticks: a track has one key a time", track.Keys[i].Time));
			return;
		}
	}
	QString error;
	if (!doc->setTrack((NLMTLDOC::TNodeId)id, slot, (NLMTL::TTexMatCoord)coord, track, 0, &error))
	{
		failCall(ctrl, call, "the keys were refused: " + error);
		return;
	}
	CJsonValue r = trackJson(ctrl, slot, coord, target->params().Slots[slot].Tracks[coord], doc, id);
	r.set("undo_text", windowJson(ctrl, document->undoStack()->undoText()));
	r.set("dirty", document->isDirty());
	call.reply(r);
}

void methodConvert(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = nullptr;
	TMaterialId id = 0;
	IMaterialEditTarget *target = callTarget(ctrl, call, document, id);
	if (!target)
		return;
	QString reason;
	const bool allowed = target->canConvertToNel(reason);
	// what the conversion changes, as the check of the document says it before the conversion is made
	const QStringList consequences = allowed ? target->convertConsequences() : QStringList();
	if (argBool(call, "check", false))
	{
		// the check of the conversion itself: the answer is the call's
		CJsonValue r = CJsonValue::object().set("allowed", allowed);
		if (allowed)
			r.set("consequences", windowJson(ctrl, consequences));
		else
			r.set("reason", windowJson(ctrl, reason));
		call.reply(r);
		return;
	}
	if (!allowed)
	{
		failCall(ctrl, call, "the material cannot be converted: " + reason);
		return;
	}
	CRefusal refusal(target);
	target->requestConvertToNel();
	if (!refusal.reason().isEmpty())
	{
		failCall(ctrl, call, "the conversion was refused: " + refusal.reason());
		return;
	}
	SMaterialEntry entry;
	document->materials()->entry(id, entry);
	call.reply(CJsonValue::object()
	        .set("material", (uint64)id)
	        .set("kind", toJson(SMaterialEntry::kindName(entry.Kind)))
	        .set("consequences", windowJson(ctrl, consequences))
	        .set("dirty", document->isDirty()));
}

void methodSubEnabled(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	const TMaterialId multi = callMaterial(ctrl, call, document);
	if (multi == 0)
		return;
	IMaterialList *list = document->materials();
	const QVector<SSubMaterialSlot> slotList = list->subMaterials(multi);
	const int slot = (int)argInt(call, "slot", 1) - 1;
	if (slotList.isEmpty())
	{
		call.fail("the material is not a Multi/Sub-Object");
		return;
	}
	if (slot >= (int)slotList.size())
	{
		call.fail(NLMISC::toString("the Multi/Sub-Object has %d slots", (int)slotList.size()));
		return;
	}
	if (!slotList[slot].HasEnable)
	{
		call.fail(NLMISC::toString("slot %d has no on/off switch", slot + 1));
		return;
	}
	QString reason;
	if (!list->canEditStructure(multi, reason))
	{
		failCall(ctrl, call, "the slots of this Multi/Sub-Object cannot be switched: " + reason);
		return;
	}
	const bool enabled = argBool(call, "enabled", true);
	list->requestSubMaterialEnabled(multi, slot, enabled);
	const QVector<SSubMaterialSlot> after = list->subMaterials(multi);
	if (slot >= (int)after.size() || after[slot].Enabled != enabled)
	{
		call.fail("the switch of the slot was refused by the document");
		return;
	}
	call.reply(CJsonValue::object().set("slot", slot + 1).set("enabled", enabled).set("dirty", document->isDirty()));
}

CJsonValue rgbaJson(const NLMISC::CRGBA &c)
{
	CJsonValue a = CJsonValue::array();
	a.push(CJsonValue((uint32)c.R));
	a.push(CJsonValue((uint32)c.G));
	a.push(CJsonValue((uint32)c.B));
	a.push(CJsonValue((uint32)c.A));
	return a;
}

const char *shaderName(NL3D::CMaterial::TShader shader)
{
	static const char *const s_Names[] = { "normal", "bump", "user_color", "light_map", "specular", "caustics", "per_pixel_lighting", "per_pixel_lighting_no_spec",
		"cloud", "water" };
	return (uint)shader < sizeof(s_Names) / sizeof(s_Names[0]) ? s_Names[shader] : "program";
}

const char *blendName(NL3D::CMaterial::TBlend blend)
{
	static const char *const s_Names[] = { "one", "zero", "src_alpha", "inv_src_alpha", "src_color", "inv_src_color", "constant_color", "constant_inv_color",
		"constant_alpha", "constant_inv_alpha" };
	return (uint)blend < sizeof(s_Names) / sizeof(s_Names[0]) ? s_Names[blend] : "unknown";
}

CJsonValue textureJson(CEditorCtrl &ctrl, NL3D::ITexture *texture)
{
	if (!texture)
		return CJsonValue();
	CJsonValue t = CJsonValue::object();
	if (CPreviewTextureFile *file = dynamic_cast<CPreviewTextureFile *>(texture))
	{
		t.set("kind", "file");
		t.set("file", file->path().empty() ? CJsonValue("(placeholder: the texture does not resolve)") : windowJson(ctrl, relativeToGraphics(ctrl, fromUtf8(file->path()))));
	}
	else if (CPreviewMultiTexture *multi = dynamic_cast<CPreviewMultiTexture *>(texture))
	{
		t.set("kind", "multi_file");
		CJsonValue files = CJsonValue::array();
		for (uint i = 0; i < multi->entryCount(); ++i)
			files.push(windowJson(ctrl, relativeToGraphics(ctrl, fromUtf8(multi->entryPath(i)))));
		t.set("files", files);
	}
	else if (NL3D::CTextureFile *file = dynamic_cast<NL3D::CTextureFile *>(texture))
	{
		t.set("kind", "file");
		t.set("file", file->getFileName());
	}
	else if (NL3D::CTextureMultiFile *multiFile = dynamic_cast<NL3D::CTextureMultiFile *>(texture))
	{
		t.set("kind", "multi_file");
		CJsonValue files = CJsonValue::array();
		for (uint i = 0; i < multiFile->getNumFileName(); ++i)
			files.push(CJsonValue(multiFile->getFileName(i)));
		t.set("files", files);
	}
	else if (dynamic_cast<NL3D::CTextureCube *>(texture))
	{
		t.set("kind", "cube");
	}
	else
	{
		t.set("kind", "other");
	}
	return t;
}

void methodBuilt(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	const TMaterialId id = callMaterial(ctrl, call, document);
	if (id == 0)
		return;
	NL3D::CMaterial material;
	QString error;
	if (!document->materials()->previewMaterial(id, material, error))
	{
		failCall(ctrl, call, "the material is not built: " + error);
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("material", (uint64)id);
	r.set("shader", shaderName(material.getShader()));
	r.set("lighted", material.isLighted());
	r.set("double_sided", material.getDoubleSided());
	r.set("blend", material.getBlend());
	if (material.getBlend())
	{
		r.set("src_blend", blendName(material.getSrcBlend()));
		r.set("dst_blend", blendName(material.getDstBlend()));
	}
	r.set("alpha_test", material.getAlphaTest());
	if (material.getAlphaTest())
		r.set("alpha_test_threshold", (double)material.getAlphaTestThreshold());
	r.set("z_write", material.getZWrite());
	r.set("z_bias", (double)material.getZBias());
	r.set("color", rgbaJson(material.getColor()));
	r.set("diffuse", rgbaJson(material.getDiffuse()));
	r.set("ambient", rgbaJson(material.getAmbient()));
	r.set("specular", rgbaJson(material.getSpecular()));
	r.set("emissive", rgbaJson(material.getEmissive()));
	r.set("opacity", (uint32)material.getOpacity());
	r.set("shininess", (double)material.getShininess());
	r.set("flags", NLMISC::toString("0x%08x", material.getFlags()));
	CJsonValue stages = CJsonValue::array();
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
	{
		NL3D::ITexture *texture = material.getTexture((uint8)stage);
		if (!texture)
			continue;
		CJsonValue s = CJsonValue::object();
		s.set("stage", stage);
		s.set("texture", textureJson(ctrl, texture));
		s.set("texgen", material.getTexCoordGen(stage));
		s.set("user_texture_matrix", material.isUserTexMatEnabled(stage));
		stages.push(s);
	}
	r.set("stages", stages);
	call.reply(r);
}

} // namespace

void registerMaterialMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	addMethod(ctrl, "material.tree",
	    "The materials of a model as the Materials grid and the Multi/Sub-Object panel show them: each with its id (stable until a revert), name, kind (NeL Material, "
	    "Standard, Multi/Sub-Object), the selected one, what is wrong with it (problems, read-only reason); a Multi/Sub-Object with its slots (stored id, material, "
	    "on/off) and whether its structure can be edited. Sub-materials follow the top level ones, with their parent and slot.",
	    documentArgs(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodTree(*c, call); });
	addMethod(ctrl, "material.select",
	    "Selects a material of the scene, as a click on its slot in Materials (a sub-material: its own slot in the group of its Multi/Sub-Object): the Material panel shows "
	    "it and the view flashes it when the highlight is on.",
	    materialArgs(), 0, [c](CCtrlCall &call) { methodSelect(*c, call); });
	addMethod(ctrl, "material.get",
	    "The parameters of a material by the catalogue's names: each with its value (stored units: percent as a fraction, colors [r, g, b] 0 to 1, drop-downs their "
	    "item from 1 with its text), whether its control takes edits now and the reason when not (the script's rules for the current values, the document, the file "
	    "version, a part of the mesh of a model file: the map channel, the crop, the placement without an exported texture matrix, the vertex color and alpha, the "
	    "lightmap channel, with what to do instead), its label, rollout, range, items and tooltip; the eight texture slots with their texmap, files and how they "
	    "resolve, placement, animated coordinates, and which texture changes are possible; the problems of the material, the information that the view shows a "
	    "LightMap material without its lightmaps among them. A parameter of the placement of a texture (offset, tiling, angle, map channel) has placement_note "
	    "where the export does not give the texture the placement shown, with the reason as the tooltip of its row says it. keys narrows it to some names, "
	    "rollout to one rollout; details false leaves out labels and ranges. "
	    "standard_in_place says that it is a Standard material of a .max file, edited as it is: it has no script_version, only the values the export reads of "
	    "it take edits, and their ranges are those 3ds Max has for a Standard material.",
	    materialArgs()
	        .strings("keys", "Only these parameters: names of the catalogue, or <texture parameter>.<field> (tTexture_1.uOffset).", 400)
	        .str("rollout", "Only the parameters of this rollout, by its title (NeL Basic Parameters...).", false, 128)
	        .boolean("details", "With labels, ranges, items and tooltips (true, the default)."),
	    MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodGet(*c, call); });
	addMethod(ctrl, "material.set",
	    "Sets parameters of a material as its controls in the Material panel do, as one undo step: {\"values\": {\"cDiffuse\": [1, 0, 0], \"pOpacity\": 0.5, "
	    "\"tTexture_1.uOffset\": 0.25}}. Each value is checked first: a name with no control, a control that is disabled now (with the reason), a value of another "
	    "type or one the document refuses fails the call and nothing of it is kept. iShaderType goes alone (it sets its derived flags). Answers with the values after "
	    "and the text of Edit > Undo.",
	    materialArgs().object("values", "The parameters to set and their values, by the catalogue's names.", true), 0, [c](CCtrlCall &call) { methodSet(*c, call); });
	addMethod(ctrl, "material.preset",
	    "A preset button of the material, one undo step: kind alpha (Setup Blend, Setup Additive, Setup Alpha Additive: preset blend, additive, alpha_additive) or "
	    "stage (Setup Texture Slots with the Setup Stage item: single_texture, add_two_textures, mul_two_textures, blend_two_textures, blend_mask, mix_two_textures). "
	    "Refused when the button is disabled.",
	    materialArgs().choice("kind", "alpha|stage", "Which buttons.", true).str("preset", "The preset.", true, 64), 0, [c](CCtrlCall &call) { methodPreset(*c, call); });
	addMethod(ctrl, "material.shader",
	    "Sets the shader type as its drop-down does, with every flag the script derives from it, one undo step: the item from 1 or its text (Normal, Bump, User Color, "
	    "LightMap, Specular, Water...).",
	    materialArgs().value("shader", "The shader type: the item from 1, or its text.", true), 0, [c](CCtrlCall &call) { methodShader(*c, call); });
	addMethod(ctrl, "material.texture",
	    "Changes the texmap of a texture slot as the map button and the Select Texture dialog do, one undo step: set_file (a texture file under the graphics folder; "
	    "the file stores it by the project's rules), clear, set_kind (bitmap or multi_bitmap), set_multi_file and clear_multi_file (an ID 1 to 8 of a multi bitmap). "
	    "Refused with the reason when the slot cannot change so (a file version whose texture paths cannot be written...). The placement is set with material.set "
	    "(tTexture_<slot>.uOffset...).",
	    materialArgs()
	        .integer("slot", "The texture slot, 1 to 8.", 1, 8, true)
	        .choice("action", "set_file|clear|set_kind|set_multi_file|clear_multi_file", "What to do.", true)
	        .str("file", "The texture file: relative to the graphics folder, or absolute inside it.", false, 1024)
	        .choice("kind", "bitmap|multi_bitmap", "The kind of texmap, for set_kind.")
	        .integer("index", "The ID of the file of a multi bitmap, 1 to 8, as the Multi Bitmap rollout counts them (the engine's set index is one less).", 1, 8),
	    0, [c](CCtrlCall &call) { methodTexture(*c, call); });
	addMethod(ctrl, "material.rename", "Renames a material, one undo step; refused with the reason where the backend cannot (a generic model binds materials by name).",
	    materialArgs().str("new_name", "The new name.", true, 256), 0, [c](CCtrlCall &call) { methodRename(*c, call); });
	addMethod(ctrl, "material.tracks",
	    "The animation keys of the texture matrix coordinates of a material (u_offset, v_offset, u_tiling, v_tiling, w_angle per texture slot): interpolation, "
	    "whether they can be edited and the reason when not (a track that is not linear, a .max file that cannot write it, a glTF of the .max converter, whose "
	    "animation is a built blob an edit does not build again), the controller of the others, the range, and each key in ticks (4800 a second), seconds and value.",
	    materialArgs(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodTracks(*c, call); });
	addMethod(ctrl, "material.set_track",
	    "Replaces the keys of a linear animation track of a texture slot coordinate, one undo step: keys as [[ticks, value], ...], ticks 4800 a second; an empty list "
	    "leaves the coordinate without keys.",
	    materialArgs()
	        .integer("slot", "The texture slot, 1 to 8.", 1, 8, true)
	        .choice("coord", "u_offset|v_offset|u_tiling|v_tiling|w_angle", "The coordinate.", true)
	        .list("keys", "The keys, [[ticks, value], ...].", 10000, true),
	    0, [c](CCtrlCall &call) { methodSetTrack(*c, call); });
	addMethod(ctrl, "material.convert",
	    "Turns a Standard material into a NeL Material, as Convert to NeL Material, one undo step. In a .max file the material gets the parameters the NeL "
	    "Material script gives a material it brings up from a Standard material, and the file gets the NeL Material with the Standard material under it at "
	    "the next save; the answer lists what the conversion changes besides (consequences: what takes the new material, a sample slot that goes on showing "
	    "the Standard material, the alpha, the Specular map, the first texture stage). Refused with the reason where the file does not take it (a material "
	    "nothing of the scene holds, one another kind of object uses, a file that takes no edits; a model file, whose materials are NeL Materials already). "
	    "With check the call changes nothing and answers allowed with the consequences, or with the reason.",
	    materialArgs().boolean("check", "Only tell whether the conversion would be taken, and what it would change."), 0,
	    [c](CCtrlCall &call) { methodConvert(*c, call); });
	addMethod(ctrl, "material.sub_material_enabled",
	    "Switches a slot of a Multi/Sub-Object on or off, as its check box in the Multi/Sub-Object panel; refused with the reason where the structure cannot be edited.",
	    materialArgs().integer("slot", "The slot, from 1.", 1, 1000, true).boolean("enabled", "On or off.", true), 0,
	    [c](CCtrlCall &call) { methodSubEnabled(*c, call); });
	addMethod(ctrl, "material.built",
	    "The NeL material the view shows for a material, built from its current parameters: shader, lighting, sides, blend and its factors, alpha test, z write and "
	    "bias, the colors ([r, g, b, a] 0 to 255), opacity, shininess and the texture of each stage (the file loaded, or the placeholder of a texture that does not "
	    "resolve), so a caller can check what an edit did.",
	    materialArgs(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodBuilt(*c, call); });
}

} // namespace NLMTLCTRL
