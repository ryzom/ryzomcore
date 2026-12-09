/**
 * \file gltf_node_props.cpp
 * \brief The NeL properties of a scene node in the NeL data of a glTF node.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "gltf_node_props.h"

#include <nel/misc/common.h>

#include "hex_blob.h"

#include <algorithm>
#include <limits>
#include <vector>

using namespace NLSCENEPROPS;

namespace NLGLTF {

const char *const NodePropsMember = "nel_props";
const char *const NodePropsConvertedMember = "nel_props_converted";
const char *const NodePropsRawMember = "nel_props_raw";

std::string unplacedTexCoordsNote(int layout)
{
	if (layout >= 4)
		return std::string();
	return NLMISC::toString("has the layout %d of the NeL data, from before the placement of a map (its offset, tiling and angles) went into the texture "
	                        "coordinates of a mesh (the layout 4): a placed map of a material that does not export its texture matrix is unplaced in "
	                        "what is built from this file, and the file does not say whether it has such a map. Convert the .max file to glTF again",
	    layout);
}

void ambiguousNodeReferences(const CJsonValue &nodes, std::vector<std::string> &messages, std::vector<NLSCENEPROPS::SNodeNameReference> *refs)
{
	messages.clear();
	if (refs)
		refs->clear();
	std::vector<std::string> names, where;
	std::vector<CGltfNodeProps> sources;
	sources.reserve(nodes.size());
	std::vector<sint> parentOf(nodes.size(), -1);
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		const CJsonValue *node = nodes.at(i);
		const CJsonValue *extras = node ? node->get("extras") : NULL;
		const std::string own = node ? node->getString("name", "") : std::string();
		sources.push_back(CGltfNodeProps(extras));
		names.push_back(extras ? extras->getString("nel_name", own) : own);
		const CJsonValue *children = node ? node->get("children") : NULL;
		for (size_t c = 0; children && children->isArray() && c < children->size(); ++c)
		{
			const sint64 child = children->at(c)->isNumber() ? children->at(c)->asInt() : -1;
			if (child >= 0 && (size_t)child < parentOf.size())
				parentOf[(size_t)child] = (sint)i;
		}
	}
	// (the words of the .max reader, so that a file and its glTF say the same)
	for (size_t i = 0; i < nodes.size(); ++i)
		where.push_back(parentOf[i] < 0 ? std::string("at the top of the scene") : "under '" + names[(size_t)parentOf[i]] + "'");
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

void writeRawNodeEntry(CJsonValue &nodeData, uint32 subId, const std::vector<uint8> &bytes)
{
	nodeData.ensureObject(NodePropsRawMember)->setString(NLMISC::toString(subId).c_str(), bytesToHex(bytes));
}

void propValueToJson(const CPropValue &value, CJsonValue &json)
{
	switch (value.type())
	{
	case CPropValue::TypeBool:
		json.setBool(value.asBool());
		break;
	case CPropValue::TypeInt:
		json.setInt(value.asInt());
		break;
	case CPropValue::TypeFloat: {
		// (a float as a double is exact, and reads back as the same float). JSON has no number for an infinity
		// or a NaN, which a node can store (a text as "1e39" reads as an infinite float): carried by name, so that
		// the value in effect stays the one of the .max file
		const float f = value.asFloat();
		if (f != f)
			json.setString("nan");
		else if (f - f != 0.f)
			json.setString(f > 0.f ? "inf" : "-inf");
		else
			json.setDouble((double)f);
		break;
	}
	case CPropValue::TypeString:
		json.setString(value.asString());
		break;
	case CPropValue::TypeColor: {
		const NLMISC::CRGBA c = value.asColor();
		json.setNull();
		json.pushInt(c.R);
		json.pushInt(c.G);
		json.pushInt(c.B);
		if (c.A != 255)
			json.pushInt(c.A);
		break;
	}
	case CPropValue::TypeStringList: {
		// (an array also when the list is empty)
		json.parse("[]");
		const std::vector<std::string> &names = value.asStringList();
		for (size_t i = 0; i < names.size(); ++i)
			json.pushString(names[i]);
		break;
	}
	default:
		json.setNull();
		break;
	}
}

namespace {

/// A JSON number that is a whole number inside the range of a byte.
bool colorPart(const CJsonValue *json, uint8 &out)
{
	if (!json || !json->isNumber())
		return false;
	const double d = json->asDouble();
	if (d < 0.0 || d > 255.0 || d != (double)(sint64)d)
		return false;
	out = (uint8)(sint64)d;
	return true;
}

} /* anonymous namespace */

bool propValueFromJson(TNodeProp prop, const CJsonValue &json, CPropValue &value)
{
	if (prop >= NodePropCount)
		return false;
	switch (nodePropDesc(prop).Type)
	{
	case PropBool:
		if (!json.isBool())
			return false;
		value = CPropValue::fromBool(json.asBool());
		return true;
	case PropInt:
	case PropEnum: {
		if (!json.isNumber())
			return false;
		const double d = json.asDouble();
		// (the range first: the conversion of a number outside it is undefined)
		if (!(d >= -2147483648.0 && d <= 2147483647.0) || d != (double)(sint32)d)
			return false;
		value = CPropValue::fromInt((sint32)d);
		return true;
	}
	case PropFloat:
		if (json.isString())
		{
			// the floats JSON has no number for (propValueToJson)
			if (json.asString() == "inf")
				value = CPropValue::fromFloat(std::numeric_limits<float>::infinity());
			else if (json.asString() == "-inf")
				value = CPropValue::fromFloat(-std::numeric_limits<float>::infinity());
			else if (json.asString() == "nan")
				value = CPropValue::fromFloat(std::numeric_limits<float>::quiet_NaN());
			else
				return false;
			return true;
		}
		if (!json.isNumber())
			return false;
		value = CPropValue::fromFloat(json.asFloat());
		return true;
	case PropString:
		if (!json.isString())
			return false;
		value = CPropValue::fromString(json.asString());
		return true;
	case PropColor: {
		if (!json.isArray() || (json.size() != 3 && json.size() != 4))
			return false;
		NLMISC::CRGBA c(0, 0, 0, 255);
		if (!colorPart(json.at(0), c.R) || !colorPart(json.at(1), c.G) || !colorPart(json.at(2), c.B))
			return false;
		if (json.size() == 4 && !colorPart(json.at(3), c.A))
			return false;
		value = CPropValue::fromColor(c);
		return true;
	}
	case PropStringList: {
		if (!json.isArray())
			return false;
		std::vector<std::string> names;
		for (size_t i = 0; i < json.size(); ++i)
		{
			if (!json.at(i)->isString())
				return false;
			names.push_back(json.at(i)->asString());
		}
		value = CPropValue::fromStringList(names);
		return true;
	}
	}
	return false;
}

CGltfNodeProps::CGltfNodeProps(const CJsonValue *nodeData)
    : m_Props(NULL)
{
	const CJsonValue *props = nodeData && nodeData->isObject() ? nodeData->get(NodePropsMember) : NULL;
	if (props && props->isObject())
		m_Props = props;
}

CGltfNodeProps::CGltfNodeProps(const CJsonValue *nodeData, const char *member)
    : m_Props(NULL)
{
	const CJsonValue *props = nodeData && nodeData->isObject() ? nodeData->get(member) : NULL;
	if (props && props->isObject())
		m_Props = props;
}

bool CGltfNodeProps::hasEntry(TNodeProp prop) const
{
	return m_Props && prop < NodePropCount && m_Props->get(nodePropDesc(prop).Key) != NULL;
}

bool CGltfNodeProps::stored(TNodeProp prop, CPropValue &value) const
{
	if (!m_Props || prop >= NodePropCount)
		return false;
	const CJsonValue *json = m_Props->get(nodePropDesc(prop).Key);
	return json && propValueFromJson(prop, *json, value);
}

uint writeNodeProps(const INodePropSource &source, CJsonValue &nodeData)
{
	return writeNodeProps(source, nodeData, NodePropsMember);
}

uint writeNodeProps(const INodePropSource &source, CJsonValue &nodeData, const char *member)
{
	uint written = 0;
	CJsonValue *props = NULL;
	for (uint p = 0; p < (uint)NodePropCount; ++p)
	{
		CPropValue value;
		if (!source.stored((TNodeProp)p, value))
			continue;
		if (!props)
			props = nodeData.setObject(member);
		propValueToJson(value, *props->set(nodePropDesc((TNodeProp)p).Key));
		++written;
	}
	return written;
}

void keptNodePropsMembers(const INodePropSource &source, const CJsonValue *before, std::vector<std::string> &keys)
{
	keys.clear();
	const CJsonValue *had = before && before->isObject() ? before->get(NodePropsMember) : NULL;
	for (size_t i = 0; had && had->isObject() && i < had->members().size(); ++i)
	{
		const std::string &key = had->members()[i].first;
		const TNodeProp prop = findNodeProp(key);
		CPropValue value;
		// (a value of a row: the source says whether the node stores the row; a text that is no value of its row gives
		// way to the value the source stores of the row)
		if (prop != NodePropCount && (propValueFromJson(prop, *had->members()[i].second, value) || source.stored(prop, value)))
			continue;
		keys.push_back(key);
	}
}

uint writeEditedNodeProps(const INodePropSource &source, const CJsonValue *before, CJsonValue &nodeData)
{
	uint written = writeNodeProps(source, nodeData, NodePropsMember);
	std::vector<std::string> kept;
	keptNodePropsMembers(source, before, kept);
	const CJsonValue *had = kept.empty() ? NULL : before->get(NodePropsMember);
	for (size_t i = 0; i < kept.size(); ++i)
	{
		std::string text;
		had->get(kept[i].c_str())->write(text);
		nodeData.ensureObject(NodePropsMember)->set(kept[i].c_str())->parse(text);
		++written;
	}
	return written;
}

} /* namespace NLGLTF */

/* end of file */
