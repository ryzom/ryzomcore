/**
 * \file main.cpp
 * \brief pipeline_max_node_props: lists the NeL properties the nodes of a .max file store, and sets or
 * erases one on a copy of the file, by the keys of the property table (nel_scene_props). The same
 * edit the node properties dialog of the modelling program makes, from a command line: the build's
 * scripts and the tests that compare an edit of a .max file with the same edit of its glTF use it.
 *
 *   pipeline_max_node_props list <file.max> [<node name>]
 *   pipeline_max_node_props keys      (the table: key, type, default, range, captions, glTF route)
 *   pipeline_max_node_props set <file.max> <out.max> <node name> <key> <value>
 *   pipeline_max_node_props erase <file.max> <out.max> <node name> <key>
 *
 * A value is written as the type of its row: true or false, a number, a text, a color as "r g b",
 * a list of names as "a|b|c" ("" for the empty list), an enumeration by its number. The source file
 * is never written: the edit goes to <out.max>, which must be another file.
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

#include <nel/misc/types_nl.h>
#include <nel/misc/app_context.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/string_common.h>
#include <nel/misc/ucstring.h>

#include "../pipeline_max/max_document.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/builtin/node_impl.h"

#include "../pipeline_max_export_common/node_props.h"
#include "../pipeline_max_export_common/tool_args.h"
#include "../nel_scene_props/scene_props.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace NLSCENEPROPS;

namespace {

const char *const s_Tool = "pipeline_max_node_props";

void usage(FILE *f)
{
	fprintf(f, "usage: pipeline_max_node_props list <file.max> [<node name>]\n"
	           "       pipeline_max_node_props keys\n"
	           "       pipeline_max_node_props references <file.max>\n"
	           "       pipeline_max_node_props set <file.max> <out.max> <node name> <key> <value>\n"
	           "       pipeline_max_node_props erase <file.max> <out.max> <node name> <key>\n"
	           "       pipeline_max_node_props --help\n");
	fprintf(f, "%s", TOOLARGS::exitCodesHelp(false));
}

std::string nameOf(const CNodeImpl &node)
{
	return ucstring(node.userName()).toUtf8();
}

/// The value of a row from its text on the command line. False with the reason.
bool parseValue(TNodeProp prop, const std::string &text, CPropValue &value, std::string &why)
{
	const SNodePropDesc &desc = nodePropDesc(prop);
	switch (desc.Type)
	{
	case PropBool:
		if (text == "true" || text == "1")
			value = CPropValue::fromBool(true);
		else if (text == "false" || text == "0")
			value = CPropValue::fromBool(false);
		else
		{
			why = "a switch is true or false";
			return false;
		}
		return true;
	case PropInt:
	case PropEnum: {
		sint32 i = 0;
		if (!NLMISC::fromString(text, i) || NLMISC::toString(i) != text)
		{
			why = "a whole number is expected";
			return false;
		}
		value = CPropValue::fromInt(i);
		return true;
	}
	case PropFloat: {
		char *end = NULL;
		const double d = strtod(text.c_str(), &end);
		if (text.empty() || !end || *end != 0)
		{
			why = "a number is expected";
			return false;
		}
		value = CPropValue::fromFloat((float)d);
		return true;
	}
	case PropString:
		value = CPropValue::fromString(text);
		return true;
	case PropColor: {
		std::vector<std::string> parts;
		NLMISC::explode(text, std::string(" "), parts, true);
		uint c[4] = { 0, 0, 0, 255 };
		if (parts.size() != 3 && parts.size() != 4)
		{
			why = "a color is three numbers from 0 to 255, \"r g b\"";
			return false;
		}
		for (size_t i = 0; i < parts.size(); ++i)
		{
			if (!NLMISC::fromString(parts[i], c[i]) || c[i] > 255)
			{
				why = "a color is three numbers from 0 to 255, \"r g b\"";
				return false;
			}
		}
		value = CPropValue::fromColor(NLMISC::CRGBA((uint8)c[0], (uint8)c[1], (uint8)c[2], (uint8)c[3]));
		return true;
	}
	case PropStringList: {
		std::vector<std::string> names;
		if (!text.empty())
			NLMISC::explode(text, std::string("|"), names, false);
		value = CPropValue::fromStringList(names);
		return true;
	}
	}
	why = "the row has a type this tool does not know";
	return false;
}

void listNode(CNodeImpl &node)
{
	const NODEPROPS::CMaxNodeProps props(&node);
	bool any = false;
	for (uint p = 0; p < (uint)NodePropCount; ++p)
	{
		CPropValue value;
		if (!props.stored((TNodeProp)p, value))
			continue;
		if (!any)
			printf("NODE %s\n", nameOf(node).c_str());
		any = true;
		printf("  %s = %s\n", nodePropDesc((TNodeProp)p).Key, value.toString().c_str());
	}
}

} /* anonymous namespace */

int main(int argc, char **argv)
{
	NLMISC::CApplicationContext appContext;
	if (argc < 2)
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	const std::string command = argv[1];
	if (TOOLARGS::isHelp(command))
	{
		usage(stdout);
		return TOOLARGS::ExitOk;
	}
	if (TOOLARGS::refused(s_Tool, command, NULL))
		return TOOLARGS::ExitUsage;
	// the arguments of the command: at least and at most (the node name of list may be left out)
	int least = 0, most = 0;
	if (command == "keys") least = most = 2;
	else if (command == "list") least = 3, most = 4;
	else if (command == "references") least = most = 3;
	else if (command == "set") least = most = 7;
	else if (command == "erase") least = most = 6;
	else
	{
		fprintf(stderr, "ERROR: unknown command '%s' (%s --help lists what it takes)\n", command.c_str(), s_Tool);
		return TOOLARGS::ExitUsage;
	}
	// the files (the source, and the copy the edit is written to): an option there is none
	for (int i = 2; i < argc && i < ((command == "set" || command == "erase") ? 4 : 3); ++i)
		if (TOOLARGS::refused(s_Tool, argv[i], NULL))
			return TOOLARGS::ExitUsage;
	if (argc > most)
	{
		TOOLARGS::sayUnexpected(s_Tool, argv[most]);
		return TOOLARGS::ExitUsage;
	}
	if (argc < least)
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	if (command == "keys")
	{
		// one row per line: key, type, default, the range (0 and 0: none), the number of captions of an enumeration,
		// and what a build from a glTF does with it: reads it from the node (selects: a switch that selects the node
		// for a shape; built: another property of a shape), refuses a change of it (not-built), or has no shape that
		// depends on it (no-shape-input)
		static const char *const types[] = { "bool", "int", "float", "string", "color", "enum", "list" };
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			const SNodePropDesc &desc = nodePropDesc((TNodeProp)p);
			std::vector<std::string> items;
			nodePropItems((TNodeProp)p, items);
			printf("%s\t%s\t%s\t%g\t%g\t%u\t%s\n", desc.Key, types[desc.Type], nodePropDefault((TNodeProp)p).toString().c_str(), desc.Min, desc.Max,
			    (uint)items.size(), nodePropSelectsShape((TNodeProp)p) ? "selects" : (nodePropBuiltFromGltf((TNodeProp)p) ? "built" : (nodePropReadByShapeProcess((TNodeProp)p) ? "not-built" : "no-shape-input")));
		}
		return 0;
	}
	const std::string source = argv[2];
	CMaxDocument document;
	std::string err;
	if (!document.load(source, err, true))
	{
		fprintf(stderr, "ERROR: %s: %s\n", source.c_str(), err.c_str());
		return 1;
	}
	std::vector<CNodeImpl *> nodes;
	CSceneClassContainer *container = document.scene()->container();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		if (CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second))
			nodes.push_back(node);

	if (command == "list")
	{
		const std::string only = argc == 4 ? argv[3] : "";
		uint named = 0;
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			if (only.empty() || nameOf(*nodes[i]) == only)
			{
				listNode(*nodes[i]);
				++named;
			}
		}
		// a node asked for that the file does not have: nothing listed, said
		if (!only.empty() && !named)
			fprintf(stderr, "WARNING: %s: no node is named '%s': nothing listed\n", source.c_str(), only.c_str());
		return 0;
	}

	if (command == "references")
	{
		// Every property that names another node of the scene by its name, one per line: the node, the key, the name
		// and how many nodes of the scene have that name (any case: the modelling program's lookup ignores it). One
		// is a reference a tool can follow; none names nothing; of several, which one the modelling program takes is
		// in nothing the file stores.
		std::vector<std::string> names;
		std::vector<NODEPROPS::CMaxNodeProps> sources;
		sources.reserve(nodes.size());
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			names.push_back(nameOf(*nodes[i]));
			sources.push_back(NODEPROPS::CMaxNodeProps(nodes[i]));
		}
		std::vector<const INodePropSource *> props;
		for (size_t i = 0; i < sources.size(); ++i)
			props.push_back(&sources[i]);
		std::vector<SNodeNameReference> refs;
		nodeNameReferences(names, props, refs);
		for (size_t r = 0; r < refs.size(); ++r)
			printf("%s\t%s\t%s\t%u\n", names[refs[r].Node].c_str(), nodePropDesc(refs[r].Prop).Key, refs[r].Name.c_str(), (uint)refs[r].Named.size());
		return 0;
	}

	const std::string target = argv[3];
	const std::string nodeName = argv[4];
	const std::string key = argv[5];
	if (CMaxDocument::samePath(source, target))
	{
		fprintf(stderr, "ERROR: the edit is written to another file than '%s': name one\n", source.c_str());
		return 2;
	}
	const TNodeProp prop = findNodeProp(key);
	if (prop == NodePropCount)
	{
		fprintf(stderr, "ERROR: '%s' is no key of the property table (the command keys lists them)\n", key.c_str());
		return 2;
	}
	CNodeImpl *node = NULL;
	uint found = 0;
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		if (nameOf(*nodes[i]) == nodeName)
		{
			node = nodes[i];
			++found;
		}
	}
	if (found != 1)
	{
		fprintf(stderr, "ERROR: %s: %u nodes are named '%s': the edit needs exactly one\n", source.c_str(), found, nodeName.c_str());
		return 1;
	}
	NODEPROPS::CMaxNodeProps props(node);
	std::string why;
	if (command == "set")
	{
		CPropValue value;
		if (!parseValue(prop, argv[6], value, why) || !nodePropAccepts(prop, value, why))
		{
			fprintf(stderr, "ERROR: '%s' is no value of '%s': %s\n", argv[6], key.c_str(), why.c_str());
			return 2;
		}
		uint replaced = 0;
		if (!props.set(prop, value, why, &replaced))
		{
			fprintf(stderr, "ERROR: %s: '%s' of the node '%s' is not set: %s\n", source.c_str(), key.c_str(), nodeName.c_str(), why.c_str());
			return 1;
		}
		if (replaced)
			fprintf(stderr, "WARNING: %u characters of the text are not of the code page the file stores it in: each is stored as '_'\n", replaced);
	}
	else if (!props.erase(prop, why))
	{
		fprintf(stderr, "ERROR: %s: '%s' of the node '%s' is not erased: %s\n", source.c_str(), key.c_str(), nodeName.c_str(), why.c_str());
		return 1;
	}
	CMaxDocument::SSaveOptions options;
	options.KeepBackup = false;
	if (!document.saveCopy(target, err, options))
	{
		fprintf(stderr, "ERROR: %s: %s\n", target.c_str(), err.c_str());
		return 1;
	}
	CPropValue now;
	printf("%s: %s = %s\n", nodeName.c_str(), key.c_str(), props.stored(prop, now) ? now.toString().c_str() : "(not stored)");
	return 0;
}

/* end of file */
