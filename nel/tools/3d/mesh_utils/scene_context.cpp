// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2015  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2016  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
//
// Author: Jan BOON (Kaetemi) <jan.boon@kaetemi.be>

#include <nel/misc/types_nl.h>
#include "scene_context.h"

#include <nel/misc/debug.h>
#include <nel/misc/path.h>
#include <nel/pipeline/tool_logger.h>

using namespace std;
using namespace NLMISC;

void dummy_scene_context_cpp();

std::string nodeRuleName(const CMeshUtilsContext &context, const void *node, const std::string &name)
{
	return node && node == context.SceneRootNode ? context.SceneRootName : name;
}

CNodeProperties nodePropertiesOf(const CMeshUtilsContext &context, const void *node, const std::string &name)
{
	CNodeProperties properties;
	std::map<const void *, uint>::const_iterator index = context.ModelFileNodeIndex.find(node);
	if (index != context.ModelFileNodeIndex.end() && index->second < context.ModelExtras.Nodes.size())
		properties = context.ModelExtras.Nodes[index->second].Properties;
	const std::string ruleName = nodeRuleName(context, node, name);
	if (const CNodeProperties *sidecar = ruleName.empty() ? NULL : findNodeProperties(context.NodeProperties, ruleName))
		mergeNodeProperties(*sidecar, properties);
	return properties;
}

/* end of file */
