/**
 * \file node_props.cpp
 * \brief The NeL properties of a node of a .max scene.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#include <nel/misc/types_nl.h>
#include "node_props.h"

#include <algorithm>

#include <nel/misc/common.h>
#include <nel/misc/debug.h>

#include "../pipeline_max/builtin/animatable.h"
#include "../pipeline_max/builtin/storage/app_data.h"
#include "../pipeline_max/stored_text.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace NLSCENEPROPS;

namespace NODEPROPS {

namespace {

STORAGE::CAppData *existingAppData(CSceneClass *node)
{
	CAnimatable *anim = dynamic_cast<CAnimatable *>(node);
	// existingAppData, not appData: a read makes no empty container
	return anim ? anim->existingAppData() : NULL;
}

// The number an entry of several properties is read as when the node has none: its parts at their defaults.
sint32 defaultOfEntry(uint32 subId)
{
	std::vector<TNodeProp> props;
	nodePropsOfMaxEntry(subId, props);
	sint32 value = 0;
	for (size_t i = 0; i < props.size(); ++i)
	{
		const SNodePropDesc &d = nodePropDesc(props[i]);
		const CPropValue def = nodePropDefault(props[i]);
		if (d.Type == PropBool)
		{
			if ((d.MaxRule == MaxInvertedBit) != def.asBool()) value |= (sint32)d.MaxMask;
		}
		else
			value |= def.asInt() & (sint32)d.MaxMask;
	}
	return value;
}

} /* anonymous namespace */

CMaxNodeProps::CMaxNodeProps(CSceneClass *node)
    : m_Node(node)
{
}

bool CMaxNodeProps::entryText(uint32 subId, std::string &text) const
{
	STORAGE::CAppData *ad = existingAppData(m_Node);
	return ad && ad->getScriptText(subId, text);
}

bool CMaxNodeProps::entryInt(uint32 subId, sint32 &value) const
{
	std::string text;
	return entryText(subId, text) && STORAGE::CAppData::scriptTextToInt(text, value);
}

std::string CMaxNodeProps::whereInScene() const
{
	BUILTIN::CNodeImpl *node = dynamic_cast<BUILTIN::CNodeImpl *>(m_Node);
	BUILTIN::CNodeImpl *parent = node ? dynamic_cast<BUILTIN::CNodeImpl *>(node->parent()) : NULL;
	// (the root of the scene is a node of another class)
	if (!parent)
		return "at the top of the scene";
	return "under '" + ucstring(parent->userName()).toUtf8() + "'";
}

void CMaxNodeProps::unreadEntries(std::vector<SUnreadEntry> &entries) const
{
	entries.clear();
	STORAGE::CAppData *ad = existingAppData(m_Node);
	if (!ad)
		return;
	const STORAGE::CAppData::TMap &all = ad->entries();
	for (STORAGE::CAppData::TMap::const_iterator it = all.begin(); it != all.end(); ++it)
	{
		if (!(it->first.ClassId == STORAGE::CAppData::ScriptClassId) || it->first.SuperClassId != STORAGE::CAppData::ScriptSuperClassId)
			continue;
		const uint32 subId = it->first.SubId;
		// the rows the entry is of: read when one of them gives a value
		std::vector<TNodeProp> rows;
		nodePropsOfMaxEntry(subId, rows);
		const TNodeProp list = nodePropOfMaxEntry(subId);
		if (list != NodePropCount && std::find(rows.begin(), rows.end(), list) == rows.end())
			rows.push_back(list);
		bool read = false;
		for (size_t r = 0; r < rows.size() && !read; ++r)
		{
			CPropValue value;
			read = stored(rows[r], value);
		}
		if (read)
			continue;
		SUnreadEntry e;
		e.SubId = subId;
		e.Row = rows.empty() ? NodePropCount : rows[0];
		ad->getScriptBytes(subId, e.Bytes);
		entries.push_back(e);
	}
}

uint CMaxNodeProps::undefinedTextBytes(TNodeProp prop) const
{
	const SNodePropDesc &d = nodePropDesc(prop);
	if (d.Type != PropString && d.Type != PropStringList)
		return 0;
	std::vector<SStoredEntry> entries;
	storedEntries(prop, entries);
	uint undefined = 0;
	for (size_t i = 0; i < entries.size(); ++i)
	{
		if (!entries[i].Stored)
			continue;
		// (the text of an entry ends at its first NUL)
		std::string bytes;
		for (size_t b = 0; b < entries[i].Bytes.size() && entries[i].Bytes[b]; ++b)
			bytes += (char)entries[i].Bytes[b];
		uint replaced = 0;
		PIPELINE::MAX::storedTextToUtf8(bytes, &replaced);
		undefined += replaced;
	}
	return undefined;
}

bool CMaxNodeProps::hasEntry(TNodeProp prop) const
{
	const SNodePropDesc &d = nodePropDesc(prop);
	STORAGE::CAppData *ad = existingAppData(m_Node);
	return d.MaxSubId && ad && ad->hasScriptEntry(d.MaxSubId);
}

bool CMaxNodeProps::stored(TNodeProp prop, CPropValue &value) const
{
	const SNodePropDesc &d = nodePropDesc(prop);
	if (!d.MaxSubId) return false;
	switch (d.Type)
	{
	case PropBool: {
		sint32 v = 0;
		if (!entryInt(d.MaxSubId, v)) return false;
		if (d.MaxMask) v &= (sint32)d.MaxMask;
		switch (d.MaxRule)
		{
		case MaxEqualsOne: value = CPropValue::fromBool(v == 1); break;
		case MaxInvertedBit: value = CPropValue::fromBool(v == 0); break;
		default: value = CPropValue::fromBool(v != 0); break;
		}
		return true;
	}
	case PropInt:
	case PropEnum: {
		sint32 v = 0;
		if (!entryInt(d.MaxSubId, v)) return false;
		if (d.MaxMask) v &= (sint32)d.MaxMask;
		value = CPropValue::fromInt(v);
		return true;
	}
	case PropFloat: {
		std::string text;
		float v = 0.f;
		if (!entryText(d.MaxSubId, text) || !STORAGE::CAppData::scriptTextToFloat(text, v)) return false;
		value = CPropValue::fromFloat(v);
		return true;
	}
	case PropString: {
		std::string text;
		if (!entryText(d.MaxSubId, text)) return false;
		value = CPropValue::fromString(text);
		return true;
	}
	case PropColor: {
		std::string text;
		if (!entryText(d.MaxSubId, text)) return false;
		uint8 rgba[4];
		STORAGE::CAppData::scriptTextToColor(text, rgba);
		value = CPropValue::fromColor(NLMISC::CRGBA(rgba[0], rgba[1], rgba[2], rgba[3]));
		return true;
	}
	case PropStringList: {
		// the count, then one entry per name; the entries after the last name the list can hold are other properties
		sint32 count = 0;
		if (!entryInt(d.MaxSubId, count)) return false;
		std::vector<std::string> names;
		for (sint32 i = 0; i < count && i < (sint32)LodNamesMax; ++i)
		{
			std::string name;
			entryText(d.MaxSubId + 1 + (uint32)i, name);
			names.push_back(name);
		}
		value = CPropValue::fromStringList(names);
		return true;
	}
	}
	return false;
}

bool CMaxNodeProps::canSet(TNodeProp prop, const CPropValue &value, std::string &why) const
{
	const SNodePropDesc &d = nodePropDesc(prop);
	if (!nodePropAccepts(prop, value, why)) return false;
	if (!d.MaxSubId)
	{
		why = NLMISC::toString("%s is not a property of a .max file.", d.Key);
		return false;
	}
	CAnimatable *anim = dynamic_cast<CAnimatable *>(m_Node);
	if (!anim)
	{
		why = "The object cannot carry NeL properties.";
		return false;
	}
	STORAGE::CAppData *ad = anim->existingAppData();
	if (!ad) return m_Node->layoutVersionKnown(why);
	if (!ad->scriptStringWritable(d.MaxSubId, why)) return false;
	if (d.Type == PropStringList)
		for (size_t i = 0; i < value.asStringList().size(); ++i)
			if (!ad->scriptStringWritable(d.MaxSubId + 1 + (uint32)i, why)) return false;
	if (d.MaxMask && ad->hasScriptEntry(d.MaxSubId))
	{
		// the other bits are kept: they must be a number
		sint32 v = 0;
		if (!entryInt(d.MaxSubId, v))
		{
			why = NLMISC::toString("The entry %u of the node is no number; %s is a part of it.", d.MaxSubId, d.Key);
			return false;
		}
	}
	return true;
}

bool CMaxNodeProps::set(TNodeProp prop, const CPropValue &value, std::string &why, uint *replaced)
{
	if (replaced) *replaced = 0;
	if (!canSet(prop, value, why)) return false;
	const SNodePropDesc &d = nodePropDesc(prop);
	CAnimatable *anim = dynamic_cast<CAnimatable *>(m_Node);
	STORAGE::CAppData *ad = anim->appData();
	bool ok = false;
	if (d.MaxMask)
	{
		sint32 v = 0;
		if (!entryInt(d.MaxSubId, v)) v = defaultOfEntry(d.MaxSubId);
		v &= ~(sint32)d.MaxMask;
		if (d.Type == PropBool)
		{
			if ((d.MaxRule == MaxInvertedBit) != value.asBool()) v |= (sint32)d.MaxMask;
		}
		else
			v |= value.asInt() & (sint32)d.MaxMask;
		ok = ad->setScriptString(d.MaxSubId, STORAGE::CAppData::scriptTextOfInt(v));
	}
	else
	{
		switch (d.Type)
		{
		case PropBool:
			ok = ad->setScriptString(d.MaxSubId, value.asBool() ? "1" : "0");
			break;
		case PropInt:
		case PropEnum:
			ok = ad->setScriptString(d.MaxSubId, STORAGE::CAppData::scriptTextOfInt(value.asInt()));
			break;
		case PropFloat:
			ok = ad->setScriptString(d.MaxSubId, STORAGE::CAppData::scriptTextOfFloat(value.asFloat()));
			break;
		case PropString:
			ok = ad->setScriptText(d.MaxSubId, value.asString(), replaced);
			break;
		case PropColor:
			ok = ad->setScriptString(d.MaxSubId, STORAGE::CAppData::scriptTextOfColor(value.asColor().R, value.asColor().G, value.asColor().B, 255));
			break;
		case PropStringList: {
			// the names first, then the count that makes them the list
			const std::vector<std::string> &names = value.asStringList();
			ok = true;
			for (size_t i = 0; ok && i < names.size(); ++i)
			{
				uint n = 0;
				ok = ad->setScriptText(d.MaxSubId + 1 + (uint32)i, names[i], &n);
				if (replaced) *replaced += n;
			}
			ok = ok && ad->setScriptString(d.MaxSubId, STORAGE::CAppData::scriptTextOfInt((sint32)names.size()));
			break;
		}
		}
	}
	if (!ok) why = NLMISC::toString("The entry %u of the node was not written.", d.MaxSubId);
	return ok;
}

bool CMaxNodeProps::erase(TNodeProp prop, std::string &why)
{
	const SNodePropDesc &d = nodePropDesc(prop);
	if (!d.MaxSubId) return true;
	if (d.MaxMask)
	{
		// no entry of its own
		if (!hasEntry(prop)) return true;
		return set(prop, nodePropDefault(prop), why);
	}
	STORAGE::CAppData *ad = existingAppData(m_Node);
	if (!ad) return true;
	if (d.Type == PropStringList)
		for (uint32 i = 0; i < LodNamesMax; ++i)
			if (!ad->eraseScriptString(d.MaxSubId + 1 + i, why)) return false;
	return ad->eraseScriptString(d.MaxSubId, why);
}

void CMaxNodeProps::storedEntries(TNodeProp prop, std::vector<SStoredEntry> &entries) const
{
	entries.clear();
	const SNodePropDesc &d = nodePropDesc(prop);
	if (!d.MaxSubId) return;
	STORAGE::CAppData *ad = existingAppData(m_Node);
	const uint32 count = d.Type == PropStringList ? 1 + LodNamesMax : 1;
	for (uint32 i = 0; i < count; ++i)
	{
		SStoredEntry e;
		e.SubId = d.MaxSubId + i;
		e.Stored = ad && ad->getScriptBytes(e.SubId, e.Bytes, &e.Position);
		entries.push_back(e);
	}
}

bool CMaxNodeProps::restoreEntries(const std::vector<SStoredEntry> &entries, std::string &why)
{
	CAnimatable *anim = dynamic_cast<CAnimatable *>(m_Node);
	if (!anim)
	{
		why = "The object cannot carry NeL properties.";
		return false;
	}
	// what was not stored goes first, then the stored ones from the first place on, so that each lands on its own
	for (size_t i = 0; i < entries.size(); ++i)
	{
		STORAGE::CAppData *ad = anim->existingAppData();
		if (!entries[i].Stored && ad && !ad->eraseScriptString(entries[i].SubId, why)) return false;
	}
	std::vector<size_t> order;
	for (size_t i = 0; i < entries.size(); ++i)
	{
		if (!entries[i].Stored) continue;
		size_t at = 0;
		while (at < order.size() && entries[order[at]].Position <= entries[i].Position) ++at;
		order.insert(order.begin() + at, i);
	}
	for (size_t i = 0; i < order.size(); ++i)
	{
		const SStoredEntry &e = entries[order[i]];
		if (!anim->appData()->setScriptBytes(e.SubId, e.Bytes, e.Position, why)) return false;
	}
	return true;
}

void ambiguousNodeReferences(const std::vector<PIPELINE::MAX::BUILTIN::CNodeImpl *> &nodes, std::vector<std::string> &messages,
    std::vector<NLSCENEPROPS::SNodeNameReference> *refs)
{
	messages.clear();
	if (refs)
		refs->clear();
	std::vector<std::string> names, where;
	std::vector<CMaxNodeProps> sources;
	sources.reserve(nodes.size());
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		sources.push_back(CMaxNodeProps(nodes[i]));
		names.push_back(nodes[i] ? ucstring(nodes[i]->userName()).toUtf8() : std::string());
		where.push_back(sources.back().whereInScene());
	}
	std::vector<const NLSCENEPROPS::INodePropSource *> props;
	for (size_t i = 0; i < sources.size(); ++i)
		props.push_back(&sources[i]);
	std::vector<NLSCENEPROPS::SNodeNameReference> all;
	NLSCENEPROPS::nodeNameReferences(names, props, all);
	for (size_t r = 0; r < all.size(); ++r)
	{
		if (all[r].Named.size() < 2 || NLSCENEPROPS::nodePropIsRadialPivot(all[r].Prop))
			continue;
		// (a node that shares its own name with another says the same of the same name: once)
		const std::string text = NLSCENEPROPS::ambiguousNodeReferenceText(names, where, all[r]);
		if (std::find(messages.begin(), messages.end(), text) == messages.end())
			messages.push_back(text);
		if (refs)
			refs->push_back(all[r]);
	}
}

bool nodePropBool(CSceneClass *node, TNodeProp prop)
{
	return NLSCENEPROPS::nodePropBool(CMaxNodeProps(node), prop);
}

sint32 nodePropInt(CSceneClass *node, TNodeProp prop)
{
	return NLSCENEPROPS::nodePropInt(CMaxNodeProps(node), prop);
}

float nodePropFloat(CSceneClass *node, TNodeProp prop)
{
	return NLSCENEPROPS::nodePropFloat(CMaxNodeProps(node), prop);
}

std::string nodePropString(CSceneClass *node, TNodeProp prop)
{
	return NLSCENEPROPS::nodePropString(CMaxNodeProps(node), prop);
}

NLMISC::CRGBA nodePropColor(CSceneClass *node, TNodeProp prop)
{
	return NLSCENEPROPS::nodePropColor(CMaxNodeProps(node), prop);
}

void nodePropStringList(CSceneClass *node, TNodeProp prop, std::vector<std::string> &list)
{
	NLSCENEPROPS::nodePropStringList(CMaxNodeProps(node), prop, list);
}

} /* namespace NODEPROPS */

/* end of file */
