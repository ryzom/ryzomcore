/**
 * \file path_commands.cpp
 * \brief See path_commands.h.
 * \author Jan Boon (Kaetemi)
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

#include <nel/misc/types_nl.h>
#include "path_commands.h"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/path.h>

#include "../pipeline_max/max_document.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/stored_paths.h"
#include "../pipeline_max_export_common/db_path.h"
#include "../pipeline_max_export_common/tool_args.h"

using namespace PIPELINE::MAX;

namespace PATHCOMMANDS {

const char *const Tool = "pipeline_max_rewrite_assets";

namespace {

// The options of the commands that take a value (an option given without it is a usage error that names it)
const char *const s_ValueOptions[] = { "--db", NULL };

int refused(const std::string &file, const std::string &why)
{
	fprintf(stderr, "ERROR: %s: %s\n", file.c_str(), why.c_str());
	return TOOLARGS::ExitError;
}

/// Whether the graphics folder has the file of a path, at the place the export tools look it up
bool inGraphicsFolder(const std::string &path)
{
	std::string found;
	return DBPATH::resolve(path, found) && !NLMISC::CFile::isDirectory(found);
}

/// Where the file of a stored path is, as list says it
const char *placeOf(const std::string &path)
{
	std::string rest;
	if (isDatabaseSharePath(path, rest))
		return inGraphicsFolder(graphicsFolderPath(rest)) ? "share" : "missing";
	return inGraphicsFolder(path) ? "graphics" : "missing";
}

int list(CMaxDocument &document)
{
	std::vector<SStoredPath> paths;
	storedPaths(document.scene(), paths);
	for (size_t i = 0; i < paths.size(); ++i)
	{
		printf("%s\t%u\t%s\t%s", storedPathKindName(paths[i].Kind), paths[i].Index, placeOf(paths[i].Path), paths[i].Path.c_str());
		for (size_t n = 0; n < paths[i].Nodes.size(); ++n)
			printf("\t%s", paths[i].Nodes[n].c_str());
		printf("\n");
	}
	return TOOLARGS::ExitOk;
}

/// Stores the new path of every path of the map, and writes the scene to the target
int store(CMaxDocument &document, const std::string &target, std::vector<SStoredPath> &paths, const std::map<std::string, std::string> &newPaths)
{
	std::string why;
	std::map<std::string, uint> count;
	for (size_t i = 0; i < paths.size(); ++i)
	{
		const std::map<std::string, std::string>::const_iterator it = newPaths.find(paths[i].Path);
		if (it == newPaths.end()) continue;
		if (!setStoredPath(paths[i], it->second, why))
			return refused(document.path(), NLMISC::toString("the path '%s' of the object %u is not stored: %s", it->first.c_str(), paths[i].Index, why.c_str()));
		++count[it->first];
	}
	CMaxDocument::SSaveOptions options;
	options.KeepBackup = false;
	if (!document.saveCopy(target, why, options)) return refused(target, why);
	for (std::map<std::string, uint>::const_iterator it = count.begin(); it != count.end(); ++it)
		printf("%u\t%s\t%s\n", it->second, it->first.c_str(), newPaths.find(it->first)->second.c_str());
	return TOOLARGS::ExitOk;
}

int share(CMaxDocument &document, const std::string &target)
{
	std::vector<SStoredPath> paths;
	storedPaths(document.scene(), paths);
	std::map<std::string, std::string> newPaths;
	std::map<std::string, uint> left;
	for (size_t i = 0; i < paths.size(); ++i)
	{
		std::string rest;
		if (!isDatabaseSharePath(paths[i].Path, rest)) continue;
		const std::string path = graphicsFolderPath(rest);
		if (inGraphicsFolder(path))
			newPaths[paths[i].Path] = path;
		else
			++left[paths[i].Path];
	}
	for (std::map<std::string, uint>::const_iterator it = left.begin(); it != left.end(); ++it)
		fprintf(stderr, "WARNING: %s: the path '%s' (%u objects) stays as it is: the graphics folder '%s' has no such file\n", document.path().c_str(),
		    it->first.c_str(), it->second, DBPATH::defaultRoot().c_str());
	if (newPaths.empty())
	{
		fprintf(stderr, "WARNING: %s: no path of the network share has its file in the graphics folder: nothing written\n", document.path().c_str());
		return TOOLARGS::ExitNothing;
	}
	return store(document, target, paths, newPaths);
}

int set(CMaxDocument &document, const std::string &target, const std::map<std::string, std::string> &newPaths)
{
	std::vector<SStoredPath> paths;
	storedPaths(document.scene(), paths);
	for (std::map<std::string, std::string>::const_iterator it = newPaths.begin(); it != newPaths.end(); ++it)
	{
		bool stored = false;
		for (size_t i = 0; i < paths.size() && !stored; ++i)
			stored = paths[i].Path == it->first;
		if (!stored) return refused(document.path(), "no particle system and no node stores the path '" + it->first + "': give it as list writes it");
		std::string rest;
		if (isDatabaseSharePath(it->second, rest) || !inGraphicsFolder(it->second))
			return refused(document.path(),
			    "the new path '" + it->second + "' is no path of a file of the graphics folder '" + DBPATH::defaultRoot() + "': give one as "
			        + graphicsFolderPath("...") + " of a file that is there");
	}
	return store(document, target, paths, newPaths);
}

} /* anonymous namespace */

bool isCommand(const char *command)
{
	const std::string name = command;
	return name == "list" || name == "share" || name == "set";
}

int run(int argc, char **argv)
{
	const std::string command = argv[1];
	const size_t files = command == "list" ? 1 : 2;
	std::vector<std::string> args;
	for (int i = 2; i < argc; ++i)
	{
		const std::string a = argv[i];
		if (a == "--db" && i + 1 < argc) DBPATH::setDefaultRoot(argv[++i]);
		// (the paths of set may be any text)
		else if ((command != "set" || args.size() < files) && TOOLARGS::refused(Tool, a, s_ValueOptions)) return TOOLARGS::ExitUsage;
		else args.push_back(a);
	}
	if (command != "set" && args.size() > files)
	{
		TOOLARGS::sayUnexpected(Tool, args[files]);
		return TOOLARGS::ExitUsage;
	}
	if (args.size() < files)
	{
		fprintf(stderr, "ERROR: %s takes %s (%s --help lists what it takes)\n", command.c_str(), files == 1 ? "a file" : "a file and the file it writes", Tool);
		return TOOLARGS::ExitUsage;
	}
	std::map<std::string, std::string> newPaths;
	if (command == "set")
	{
		if (args.size() < 4 || args.size() % 2)
		{
			fprintf(stderr, "ERROR: set takes a stored path and its new path, one or more times (%s --help lists what it takes)\n", Tool);
			return TOOLARGS::ExitUsage;
		}
		for (size_t i = 2; i < args.size(); i += 2)
		{
			if (!newPaths.insert(std::make_pair(args[i], args[i + 1])).second)
			{
				fprintf(stderr, "ERROR: the stored path '%s' is given twice\n", args[i].c_str());
				return TOOLARGS::ExitUsage;
			}
		}
	}
	const std::string source = TOOLARGS::inputPath(args[0]);
	if (files == 2 && CMaxDocument::samePath(source, args[1]))
	{
		fprintf(stderr, "ERROR: the edit is written to another file than '%s': name one\n", source.c_str());
		return TOOLARGS::ExitUsage;
	}
	std::string why;
	if (DBPATH::defaultRoot().empty())
	{
		std::string root;
		if (!DBPATH::deduceRoot(source, root, why))
		{
			fprintf(stderr, "ERROR: %s\n", why.c_str());
			return TOOLARGS::ExitError;
		}
		DBPATH::setDefaultRoot(root);
	}
	CMaxDocument document;
	if (!document.load(source, why, true)) return refused(source, why);
	if (command == "list") return list(document);
	return command == "share" ? share(document, args[1]) : set(document, args[1], newPaths);
}

} /* namespace PATHCOMMANDS */

/* end of file */
