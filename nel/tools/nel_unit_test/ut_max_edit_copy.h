/**
 * \file ut_max_edit_copy.h
 * \brief A copy of a .max file with NeL properties of its nodes set, as pipeline_max_node_props set makes it, for the
 * tests of the .max tools.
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

#ifndef NL_UT_MAX_EDIT_COPY_H
#define NL_UT_MAX_EDIT_COPY_H

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

#include <string>
#include <vector>

#include "../3d/pipeline_max_export_common/node_props.h"
#include "../3d/nel_scene_props/scene_props.h"
#include "../3d/pipeline_max/max_document.h"
#include "../3d/pipeline_max/scene.h"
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

} /* namespace NLUTPIPELINE */

#endif /* NL_UT_MAX_EDIT_COPY_H */

/* end of file */
