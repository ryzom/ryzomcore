/**
 * \file ut_max_edit_copy.h
 * \brief Copies of .max files for the tests of the .max tools: one with NeL properties of its nodes set, as
 * pipeline_max_node_props set makes it, and one whose node shows the Boolean object again that a mesh is in place of.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * \author Claude Opus 5.6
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

#ifndef NL_UT_MAX_EDIT_COPY_H
#define NL_UT_MAX_EDIT_COPY_H

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "../3d/pipeline_max_export_common/node_props.h"
#include "../3d/nel_scene_props/scene_props.h"
#include "../3d/pipeline_max/max_document.h"
#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/scene_referrers.h"
#include "../3d/pipeline_max/stored_paths.h"
#include "../3d/pipeline_max/builtin/derived_object.h"
#include "../3d/pipeline_max/builtin/node_impl.h"

namespace NLUTPIPELINE {

/// A NeL property of a node of a .max file to set
struct SPropEdit
{
	std::string Node;
	std::string Key;
	NLSCENEPROPS::CPropValue Value;
	SPropEdit(const std::string &node, const std::string &key, const NLSCENEPROPS::CPropValue &value)
	    : Node(node)
	    , Key(key)
	    , Value(value)
	{
	}
};

/// Sets NeL properties of nodes of a .max file as pipeline_max_node_props set does, and saves the result to another
/// file. False with the reason. The tool's set path is CMaxNodeProps::set after the value is read from its text: it
/// refuses what the property table refuses (canSet, NLSCENEPROPS::nodePropAccepts), here as in the tool.
inline bool editCopy(const std::string &source, const std::string &target, const std::vector<SPropEdit> &edits, std::string &why)
{
	using namespace PIPELINE::MAX;
	using namespace PIPELINE::MAX::BUILTIN;
	CMaxDocument document;
	if (!document.load(source, why, true))
		return false;
	CSceneClassContainer *container = document.scene()->container();
	for (size_t e = 0; e < edits.size(); ++e)
	{
		CNodeImpl *node = NULL;
		uint found = 0;
		for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
			if (n && ucstring(n->userName()).toUtf8() == edits[e].Node)
			{
				node = n;
				++found;
			}
		}
		if (found != 1)
		{
			why = NLMISC::toString("%u nodes are named '%s'", found, edits[e].Node.c_str());
			return false;
		}
		const NLSCENEPROPS::TNodeProp prop = NLSCENEPROPS::findNodeProp(edits[e].Key);
		if (prop == NLSCENEPROPS::NodePropCount)
		{
			why = "'" + edits[e].Key + "' is no key of the property table";
			return false;
		}
		NODEPROPS::CMaxNodeProps props(node);
		if (!props.set(prop, edits[e].Value, why))
			return false;
	}
	CMaxDocument::SSaveOptions options;
	options.KeepBackup = false;
	return document.saveCopy(target, why, options);
}

/// Writes a copy of a .max file in which nodes store the file of their particle system or interface as the paths given, node
/// and path each (every node of the name): what a test says of a form of a path does not rest on which form a file of the
/// graphics folder stores. False with the reason, also for a node that stores none.
inline bool pathCopy(const std::string &source, const std::string &target, const std::vector<std::pair<std::string, std::string> > &nodePaths, std::string &why)
{
	using namespace PIPELINE::MAX;
	CMaxDocument document;
	if (!document.load(source, why, true))
		return false;
	std::vector<SStoredPath> paths;
	storedPaths(document.scene(), paths);
	for (size_t n = 0; n < nodePaths.size(); ++n)
	{
		uint found = 0;
		for (size_t i = 0; i < paths.size(); ++i)
		{
			if (std::find(paths[i].Nodes.begin(), paths[i].Nodes.end(), nodePaths[n].first) == paths[i].Nodes.end())
				continue;
			if (!setStoredPath(paths[i], nodePaths[n].second, why))
				return false;
			++found;
		}
		if (!found)
		{
			why = "no node '" + nodePaths[n].first + "' stores the path of a file";
			return false;
		}
	}
	CMaxDocument::SSaveOptions options;
	options.KeepBackup = false;
	return document.saveCopy(target, why, options);
}

/// Writes a copy of a .max file in which the node shows a Boolean object under its modifiers, which the export reads no
/// mesh of: the file as it is when the node shows one, else with the one pipeline_max_node_mesh put a mesh in place of,
/// which stays in the file, used by nothing (pipeline_max/node_mesh.h). The two files of the matis town hall annexe of
/// the graphics folder are such files: the tests of what the tools say of a Boolean read them so before the mesh was put
/// in place and after. False with the reason.
inline bool booleanCopy(const std::string &source, const std::string &target, const std::string &nodeName, std::string &why)
{
	using namespace PIPELINE::MAX;
	using namespace PIPELINE::MAX::BUILTIN;
	const NLMISC::CClassId booleanClass(0x51db4f2f, 0x1c596b1a);
	CMaxDocument document;
	if (!document.load(source, why, true))
		return false;
	CSceneClassContainer *container = document.scene()->container();
	CNodeImpl *node = NULL;
	CDerivedObject *unused = NULL;
	{
		const CReferrerIndex uses(container);
		for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
			if (n && ucstring(n->userName()).toUtf8() == nodeName)
				node = n;
			CDerivedObject *derived = dynamic_cast<CDerivedObject *>(it->second);
			if (derived && derived->baseObject() && derived->baseObject()->classDesc()->classId() == booleanClass && uses.referrers(derived).empty())
				unused = derived;
		}
	}
	if (!node)
	{
		why = "no node is named '" + nodeName + "'";
		return false;
	}
	const CDerivedObject *shown = dynamic_cast<const CDerivedObject *>(node->getReference(1));
	if (!shown || !shown->baseObject() || shown->baseObject()->classDesc()->classId() != booleanClass)
	{
		if (!unused)
		{
			why = "the node '" + nodeName + "' shows no Boolean object, and the file holds none that nothing uses";
			return false;
		}
		if (!node->replaceReference(1, unused, why))
			return false;
	}
	CMaxDocument::SSaveOptions options;
	options.KeepBackup = false;
	return document.saveCopy(target, why, options);
}

} /* namespace NLUTPIPELINE */

#endif /* NL_UT_MAX_EDIT_COPY_H */

/* end of file */
