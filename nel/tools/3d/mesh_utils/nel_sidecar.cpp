/**
 * \file nel_sidecar.cpp
 * \brief See nel_sidecar.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <nel/misc/types_nl.h>
#include "nel_sidecar.h"

#include <set>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/pipeline/tool_logger.h>

#include "../nel_gltf/json_value.h"
#include "../nel_gltf/gltf_node_props.h"

using namespace NLMISC;
using NLGLTF::CJsonValue;

void tellSidecarProblem(NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath, bool error, const std::string &text,
    std::vector<std::string> *messages)
{
	if (error)
		tlerror(logger, sourceFilePath.c_str(), "%s", text.c_str());
	else
		tlwarning(logger, sourceFilePath.c_str(), "%s", text.c_str());
	if (messages)
		messages->push_back(text);
}

const CNodeProperties *findNodeProperties(const TNodePropertiesMap &nodes, const std::string &name)
{
	TNodePropertiesMap::const_iterator it = nodes.find(name);
	return it == nodes.end() ? NULL : &it->second;
}

/// The JSON a value of a row is (NLGLTF::propValueFromJson), in words: what a member of another type is not
static const char *rowJsonWords(NLSCENEPROPS::TNodeProp prop)
{
	switch (NLSCENEPROPS::nodePropDesc(prop).Type)
	{
	case NLSCENEPROPS::PropBool:
		return "true or false";
	case NLSCENEPROPS::PropInt:
		return "a whole number";
	case NLSCENEPROPS::PropEnum:
		return "the number of an item";
	case NLSCENEPROPS::PropFloat:
		return "a number";
	case NLSCENEPROPS::PropString:
		return "a string";
	case NLSCENEPROPS::PropColor:
		return "an array of three or four numbers from 0 to 255";
	case NLSCENEPROPS::PropStringList:
		return "an array of strings";
	}
	return "a value of its row";
}

/// What the rows of the property table give the properties of a node, from a source of the rows. \a place: the
/// place the source is (a key the place has no entry of stays as it is, so that another place can give it); NULL
/// for a source that holds every row of the node.
static void rowsToProperties(const NLSCENEPROPS::INodePropSource &source, const CPlaceNodeProps *place, int converterLayout, CNodeProperties &properties)
{
	if (converterLayout >= 0 && converterLayout < 3)
	{
		// a file of a converter of before the third layout: by nel_shape alone, its properties are not read
		properties.NotExported = properties.HasShape && !properties.Shape ? CNodeProperties::FlaggedOff : CNodeProperties::ExportedNode;
		return;
	}
	// The switches that keep a node with meshes from giving a shape (the values of the two enumerations are the
	// same, in the same order). In a converter's file they decide alone; elsewhere a place says whether the node
	// gives a shape when a switch keeps it out or it has an entry of Don't export.
	const uint8 why = (uint8)NLSCENEPROPS::nodeShapeSwitch(source);
	if (!place || converterLayout >= 3 || why != CNodeProperties::ExportedNode || place->hasEntry(NLSCENEPROPS::DontExport))
		properties.HasShape = true;
	if (properties.HasShape)
		properties.Shape = why == CNodeProperties::ExportedNode;
	properties.NotExported = why;
	if (converterLayout >= 0)
		return;
	// The rows the import of a model that is no converter's file reads besides (importReadsNodeProp)
	NLSCENEPROPS::CPropValue value;
	if (!place || place->hasEntry(NLSCENEPROPS::InstanceName))
	{
		properties.HasInstanceName = source.stored(NLSCENEPROPS::InstanceName, value);
		properties.InstanceName = properties.HasInstanceName ? value.asString() : std::string();
	}
	if (!place || place->hasEntry(NLSCENEPROPS::SkeletonRoot))
	{
		properties.HasSkeletonRoot = source.stored(NLSCENEPROPS::SkeletonRoot, value);
		properties.SkeletonRoot = properties.HasSkeletonRoot && value.asBool();
	}
	if (!place || place->hasEntry(NLSCENEPROPS::BoneUnheritScale))
	{
		properties.HasUnheritScale = source.stored(NLSCENEPROPS::BoneUnheritScale, value);
		properties.UnheritScale = properties.HasUnheritScale && value.asBool();
	}
	if (!place || place->hasEntry(NLSCENEPROPS::BoneLodDistance))
	{
		properties.HasLodDisableDistance = source.stored(NLSCENEPROPS::BoneLodDistance, value);
		properties.LodDisableDistance = properties.HasLodDisableDistance ? value.asFloat() : 0.f;
	}
}

bool readNodeKeys(const CJsonValue &extras, CNodeProperties &properties, std::set<std::string> &notRead, std::string &key, std::string &expected,
    int converterLayout)
{
	for (uint m = 0; m < (uint)extras.members().size(); ++m)
	{
		key = extras.members()[m].first;
		const CJsonValue &value = *extras.members()[m].second;
		expected.clear();
		if (key == "nel_shape")
		{
			if (value.isBool())
			{
				properties.HasShape = true;
				properties.Shape = value.asBool();
			}
			else
			{
				expected = "true or false";
			}
		}
		else if (key == "nel_instance_name")
		{
			if (value.isString())
			{
				properties.HasInstanceName = true;
				properties.InstanceName = value.asString();
			}
			else
			{
				expected = "a string";
			}
		}
		else if (key == "nel_skeleton_root")
		{
			if (value.isBool())
			{
				properties.HasSkeletonRoot = true;
				properties.SkeletonRoot = value.asBool();
			}
			else
			{
				expected = "true or false";
			}
		}
		else if (key == "nel_unheritScale")
		{
			if (value.isBool())
			{
				properties.HasUnheritScale = true;
				properties.UnheritScale = value.asBool();
			}
			else
			{
				expected = "true or false";
			}
		}
		else if (key == "nel_lodDisableDistance")
		{
			if (value.isNumber())
			{
				properties.HasLodDisableDistance = true;
				properties.LodDisableDistance = value.asFloat();
			}
			else
			{
				expected = "a number";
			}
		}
		else if (key == NLGLTF::NodePropsMember || key == NLGLTF::NodePropsConvertedMember)
		{
			// read below, through the property table
			if (!value.isObject())
				expected = "an object";
		}
		else if (key == NLGLTF::NodePropsRawMember)
		{
			// kept as it is: nothing reads it
			if (!value.isObject())
				expected = "an object";
		}
		else if (key == "nel_class" || key == "nel_class_name")
		{
			if (value.isString())
				(key == "nel_class" ? properties.ObjectKind : properties.ObjectClassName) = value.asString();
			else
				expected = "a string";
		}
		else if (key == "nel_name")
		{
			if (value.isString())
				properties.SceneName = value.asString();
			else
				expected = "a string";
		}
		else if (key == "nel_xref")
		{
			if (value.isBool())
				properties.XRef = value.asBool();
			else
				expected = "true or false";
		}
		else if (key == "nel_hidden")
		{
			if (value.isBool())
				properties.Hidden = value.asBool();
			else
				expected = "true or false";
		}
		else if (key == "nel_ps_file")
		{
			if (value.isString())
				properties.ParticleFile = value.asString();
			else
				expected = "a string";
		}
		else if (key.compare(0, 4, "nel_") == 0)
		{
			notRead.insert(key);
		}
		if (!expected.empty())
			return false;
	}
	key.clear();
	// The members of nel_props in a place that is no converter's file: a row the import reads whose value is of
	// another type is refused, as its older key is; a row it does not read and a key no row has are told with the
	// nel_* keys it does not read
	const CJsonValue *props = converterLayout < 0 ? extras.get(NLGLTF::NodePropsMember) : NULL;
	for (size_t m = 0; props && props->isObject() && m < props->members().size(); ++m)
	{
		const std::string &member = props->members()[m].first;
		const NLSCENEPROPS::TNodeProp prop = NLSCENEPROPS::findNodeProp(member);
		NLSCENEPROPS::CPropValue value;
		if (prop == NLSCENEPROPS::NodePropCount || !importReadsNodeProp(prop))
		{
			notRead.insert(std::string(NLGLTF::NodePropsMember) + "." + member);
		}
		else if (!NLGLTF::propValueFromJson(prop, *props->members()[m].second, value))
		{
			key = std::string(NLGLTF::NodePropsMember) + "." + member;
			expected = rowJsonWords(prop);
			return false;
		}
	}
	// What the rows of the property table say, from the properties the place stores: in a place that is no
	// converter's file the older keys are the rows of their meaning, where nel_props has no entry of the row
	const CPlaceNodeProps place(&extras, converterLayout < 0);
	rowsToProperties(place, &place, converterLayout, properties);
	return true;
}

void applyNodeProps(const NLSCENEPROPS::INodePropSource &source, int converterLayout, CNodeProperties &properties)
{
	rowsToProperties(source, NULL, converterLayout, properties);
}

CPlaceNodeProps::CPlaceNodeProps(const CJsonValue *extras, bool olderKeys)
    : m_Extras(extras)
    , m_Props(extras)
    , m_OlderKeys(olderKeys)
{
}

bool CPlaceNodeProps::underOlderKey(NLSCENEPROPS::TNodeProp prop) const
{
	const NLSCENEPROPS::SNodePropDesc &d = NLSCENEPROPS::nodePropDesc(prop);
	if (!m_OlderKeys || !m_Extras || !d.SidecarKey || m_Props.hasEntry(prop))
		return false;
	const CJsonValue *value = m_Extras->get(d.SidecarKey);
	if (!value)
		return false;
	// (a key of another type is refused where the place is read: readNodeKeys)
	switch (d.Type)
	{
	case NLSCENEPROPS::PropBool:
		return value->isBool();
	case NLSCENEPROPS::PropString:
		return value->isString();
	case NLSCENEPROPS::PropFloat:
		return value->isNumber();
	default:
		return false;
	}
}

bool CPlaceNodeProps::hasEntry(NLSCENEPROPS::TNodeProp prop) const
{
	return m_Props.hasEntry(prop) || underOlderKey(prop);
}

bool CPlaceNodeProps::stored(NLSCENEPROPS::TNodeProp prop, NLSCENEPROPS::CPropValue &value) const
{
	if (m_Props.hasEntry(prop))
		return m_Props.stored(prop, value);
	if (!underOlderKey(prop))
		return false;
	const NLSCENEPROPS::SNodePropDesc &d = NLSCENEPROPS::nodePropDesc(prop);
	const CJsonValue *older = m_Extras->get(d.SidecarKey);
	switch (d.Type)
	{
	case NLSCENEPROPS::PropBool:
		// ("nel_shape": false is the switch that keeps the node out, on)
		value = NLSCENEPROPS::CPropValue::fromBool(older->asBool() != d.SidecarInverted);
		return true;
	case NLSCENEPROPS::PropString:
		value = NLSCENEPROPS::CPropValue::fromString(older->asString());
		return true;
	case NLSCENEPROPS::PropFloat:
		value = NLSCENEPROPS::CPropValue::fromFloat(older->asFloat());
		return true;
	default:
		return false;
	}
}

bool importReadsNodeProp(NLSCENEPROPS::TNodeProp prop)
{
	return NLSCENEPROPS::nodePropSelectsShape(prop) || prop == NLSCENEPROPS::InstanceName || prop == NLSCENEPROPS::SkeletonRoot
	    || prop == NLSCENEPROPS::BoneUnheritScale || prop == NLSCENEPROPS::BoneLodDistance;
}

void mergeNodeProperties(const CNodeProperties &over, CNodeProperties &into)
{
	if (over.HasShape)
	{
		into.HasShape = true;
		into.Shape = over.Shape;
		into.NotExported = over.NotExported;
	}
	if (over.HasInstanceName)
	{
		into.HasInstanceName = true;
		into.InstanceName = over.InstanceName;
	}
	if (over.HasSkeletonRoot)
	{
		into.HasSkeletonRoot = true;
		into.SkeletonRoot = over.SkeletonRoot;
	}
	if (over.HasUnheritScale)
	{
		into.HasUnheritScale = true;
		into.UnheritScale = over.UnheritScale;
	}
	if (over.HasLodDisableDistance)
	{
		into.HasLodDisableDistance = true;
		into.LodDisableDistance = over.LodDisableDistance;
	}
	if (!over.ObjectKind.empty())
	{
		into.ObjectKind = over.ObjectKind;
		into.ObjectClassName = over.ObjectClassName;
		into.XRef = over.XRef;
		into.Hidden = over.Hidden;
		into.ParticleFile = over.ParticleFile;
	}
	if (!over.SceneName.empty())
		into.SceneName = over.SceneName;
}

bool readSidecarJson(const std::string &path, CJsonValue &json, NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath,
    std::vector<std::string> *messages)
{
	std::string content;
	{
		CIFile f;
		if (!f.open(path))
		{
			tellSidecarProblem(logger, sourceFilePath, true, toString("Cannot open the sidecar '%s': check that it can be read", path.c_str()), messages);
			return false;
		}
		content.resize(f.getFileSize());
		if (!content.empty())
			f.serialBuffer((uint8 *)&content[0], (uint)content.size());
	}
	std::string err;
	if (!json.parse(content, &err) || !json.isObject())
	{
		tellSidecarProblem(logger, sourceFilePath, true, toString("The sidecar '%s' is not a glTF JSON object (%s): repair it", path.c_str(), err.empty() ? "not an object" : err.c_str()), messages);
		return false;
	}
	return true;
}

bool readNodeSidecar(const CJsonValue &json, const std::string &path, TNodePropertiesMap &nodes,
    NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath, std::vector<std::string> *messages)
{
	const CJsonValue *list = json.get("nodes");
	if (list && !list->isArray())
	{
		tellSidecarProblem(logger, sourceFilePath, true, toString("The sidecar '%s' has a \"nodes\" member that is not an array: repair it", path.c_str()), messages);
		return false;
	}
	std::set<std::string> notRead;
	std::string rootName;
	// the names of the entries by their letters in lowercase: two that differ only by letter case are ambiguous
	std::map<std::string, std::string> byLowerCase;
	for (TNodePropertiesMap::const_iterator it = nodes.begin(); it != nodes.end(); ++it)
		byLowerCase[toLowerAscii(it->first)] = it->first;
	for (uint i = 0; list && i < (uint)list->size(); ++i)
	{
		const CJsonValue *node = list->at(i);
		if (!node->isObject())
		{
			tellSidecarProblem(logger, sourceFilePath, true, toString("The sidecar '%s', node %u, is not an object: repair it", path.c_str(), i), messages);
			return false;
		}
		const std::string name = node->getString("name", "");
		if (name.empty())
		{
			tellSidecarProblem(logger, sourceFilePath, false, toString("The sidecar '%s', node %u, has no name: it is ignored (nodes are bound by name)", path.c_str(), i), messages);
			continue;
		}
		if (nodes.find(name) != nodes.end())
		{
			tellSidecarProblem(logger, sourceFilePath, true, toString("The sidecar '%s' has two nodes named '%s': remove one of them", path.c_str(), name.c_str()), messages);
			return false;
		}
		std::map<std::string, std::string>::const_iterator other = byLowerCase.find(toLowerAscii(name));
		if (other != byLowerCase.end())
		{
			tellSidecarProblem(logger, sourceFilePath, true,
			    toString("The sidecar '%s' has the nodes '%s' and '%s', whose names differ only by letter case: names bind exactly as written, so the two are "
			             "ambiguous (and their shape files would be one file where the case of names is not kept apart); rename or remove one of them",
			        path.c_str(), other->second.c_str(), name.c_str()),
			    messages);
			return false;
		}
		byLowerCase[toLowerAscii(name)] = name;
		CNodeProperties properties;
		const CJsonValue *extras = node->get("extras");
		if (extras && !extras->isObject())
		{
			tellSidecarProblem(logger, sourceFilePath, true, toString("The sidecar '%s', node '%s': \"extras\" is not an object: repair it", path.c_str(), name.c_str()), messages);
			return false;
		}
		std::string key, expected;
		if (extras && !readNodeKeys(*extras, properties, notRead, key, expected))
		{
			tellSidecarProblem(logger, sourceFilePath, true, toString("The sidecar '%s', node '%s': %s is not %s: repair it", path.c_str(), name.c_str(), key.c_str(), expected.c_str()), messages);
			return false;
		}
		if (properties.SkeletonRoot)
		{
			if (!rootName.empty())
			{
				tellSidecarProblem(logger, sourceFilePath, true, toString("The sidecar '%s' makes both '%s' and '%s' the skeleton root: keep Skeleton root (skeleton.root in nel_props, or the older nel_skeleton_root) on one of them", path.c_str(), rootName.c_str(), name.c_str()), messages);
				return false;
			}
			rootName = name;
		}
		nodes[name] = properties;
	}
	if (!notRead.empty())
	{
		std::string keys;
		for (std::set<std::string>::const_iterator it = notRead.begin(); it != notRead.end(); ++it)
			keys += (keys.empty() ? "" : ", ") + *it;
		tellSidecarProblem(logger, sourceFilePath, false, toString("The sidecar '%s' has node keys the assimp route does not read: %s", path.c_str(), keys.c_str()), messages);
	}

	// The scene properties of asset.extras: the assimp route reads none yet
	const CJsonValue *asset = json.get("asset");
	const CJsonValue *extras = asset && asset->isObject() ? asset->get("extras") : NULL;
	std::string sceneKeys;
	for (uint m = 0; extras && extras->isObject() && m < (uint)extras->members().size(); ++m)
		if (extras->members()[m].first.compare(0, 4, "nel_") == 0)
			sceneKeys += (sceneKeys.empty() ? "" : ", ") + extras->members()[m].first;
	if (!sceneKeys.empty())
		tellSidecarProblem(logger, sourceFilePath, false, toString("The sidecar '%s' has scene keys the assimp route does not read: %s", path.c_str(), sceneKeys.c_str()), messages);
	return true;
}

/* end of file */
