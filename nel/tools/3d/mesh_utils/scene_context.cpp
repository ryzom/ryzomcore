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

#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/path.h>
#include <nel/pipeline/tool_logger.h>

#include "../nel_gltf/json_value.h"

using namespace std;
using namespace NLMISC;

void dummy_scene_context_cpp();

bool usableFileName(const std::string &fileName, std::string &why)
{
	if (fileName.empty())
	{
		why = "it is empty";
		return false;
	}
	if (!NLGLTF::isValidUtf8(fileName))
	{
		why = "it is not valid UTF-8";
		return false;
	}
	for (size_t i = 0; i < fileName.size(); ++i)
	{
		const unsigned char c = (unsigned char)fileName[i];
		if (c < 0x20 || c == 0x7F)
		{
			why = "it holds a control character";
			return false;
		}
		if (strchr("/\\:*?\"<>|", c))
		{
			why = toString("it holds '%c', which a file name cannot hold on every system", (char)c);
			return false;
		}
	}
	// Windows takes the part before the first dot, without the spaces that end it, for the device
	std::string base = fileName.substr(0, fileName.find('.'));
	while (!base.empty() && base[base.size() - 1] == ' ')
		base.erase(base.size() - 1);
	base = toLowerAscii(base);
	static const char *const s_Devices[] = { "con", "prn", "aux", "nul" };
	bool device = false;
	for (size_t i = 0; i < sizeof(s_Devices) / sizeof(s_Devices[0]); ++i)
		device = device || base == s_Devices[i];
	// COM and LPT with a digit, or with a superscript 1, 2 or 3
	if (base.size() >= 4 && (base.compare(0, 3, "com") == 0 || base.compare(0, 3, "lpt") == 0))
	{
		const std::string number = base.substr(3);
		device = device || (number.size() == 1 && number[0] >= '0' && number[0] <= '9') || number == "\xC2\xB9" || number == "\xC2\xB2"
		    || number == "\xC2\xB3";
	}
	if (device)
	{
		why = "it is the name of a device on Windows";
		return false;
	}
	return true;
}

std::string printableName(const std::string &name)
{
	const bool utf8 = NLGLTF::isValidUtf8(name);
	std::string res;
	for (size_t i = 0; i < name.size(); ++i)
	{
		const unsigned char c = (unsigned char)name[i];
		if (c < 0x20 || c == 0x7F || (!utf8 && c >= 0x80))
			res += toString("\\x%02X", (uint)c);
		else
			res += (char)c;
	}
	return res;
}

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
