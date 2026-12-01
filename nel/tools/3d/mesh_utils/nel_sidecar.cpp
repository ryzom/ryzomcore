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
		else if (key.compare(0, 4, "nel_") == 0)
		{
			notRead.insert(key);
		}
		if (!expected.empty())
			return false;
	}
	key.clear();
	// The switches that keep a node with meshes from giving a shape, from the properties the node stores
	if (converterLayout >= 3 || (converterLayout < 0 && extras.get(NLGLTF::NodePropsMember)))
	{
		const NLGLTF::CGltfNodeProps props(&extras);
		// (the values of the two enumerations are the same, in the same order)
		uint8 why = (uint8)NLSCENEPROPS::nodeShapeSwitch(props);
		// a place that is no converter's file: nel_shape is the older name of Don't export, where the properties
		// have no entry for it
		if (why == CNodeProperties::ExportedNode && converterLayout < 0 && !props.hasEntry(NLSCENEPROPS::DontExport) && properties.HasShape
		    && !properties.Shape)
			why = CNodeProperties::FlaggedOff;
		if (converterLayout >= 3 || why != CNodeProperties::ExportedNode || props.hasEntry(NLSCENEPROPS::DontExport))
		{
			properties.HasShape = true;
			properties.Shape = why == CNodeProperties::ExportedNode;
		}
		properties.NotExported = why;
	}
	else
	{
		properties.NotExported = properties.HasShape && !properties.Shape ? CNodeProperties::FlaggedOff : CNodeProperties::ExportedNode;
	}
	return true;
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
				tellSidecarProblem(logger, sourceFilePath, true, toString("The sidecar '%s' makes both '%s' and '%s' the skeleton root: keep nel_skeleton_root on one of them", path.c_str(), rootName.c_str(), name.c_str()), messages);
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
