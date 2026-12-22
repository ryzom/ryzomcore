/**
 * \file db_path.cpp
 * \brief See db_path.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5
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
#include "db_path.h"

#include <nel/misc/algo.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/pipeline/asset_paths.h>

#include "../pipeline_max/stored_paths.h"

#include <cstdio>
#include <vector>

namespace DBPATH {

namespace {

std::string g_defaultRoot;
// why the input gave no root (setRootFromInput), said at the first resolve that needs it
std::string g_missingRoot;
bool g_missingRootSaid = false;

struct SAlias
{
	std::string Prefix; // normalized: forward slashes, lowercased, no trailing slash
	std::string Root;
};
std::vector<SAlias> g_aliases;

std::string normalizeSlashes(const std::string &path)
{
	std::string s = path;
	for (uint i = 0; i < s.size(); ++i)
		if (s[i] == '\\') s[i] = '/';
	return s;
}

std::string rstripSlash(const std::string &path)
{
	std::string s = path;
	while (!s.empty() && s[s.size() - 1] == '/') s.resize(s.size() - 1);
	return s;
}

// A root as resolve joins the paths under it: forward slashes and no trailing slash (the root of a disk, "/", is kept). A root
// given as "C:\db\" or "C:/db/" gives each file the spelling it has under "C:/db", not a second one with "//", which would be a
// second entry in the caches keyed by path.
std::string normalizeRoot(const std::string &root)
{
	std::string s = normalizeSlashes(root);
	while (s.size() > 1 && s[s.size() - 1] == '/') s.resize(s.size() - 1);
	return s;
}

// Case-insensitive resolution under root: directory components lowercased (the checkout is
// lowercase on disk except possibly some filenames), filename lowercase first then verbatim.
bool resolvePathCI(const std::string &root, const std::string &relative, std::string &out)
{
	std::vector<std::string> parts;
	NLMISC::splitString(relative, "/", parts);
	while (!parts.empty() && parts[0].empty()) parts.erase(parts.begin());
	if (parts.empty()) return false;
	std::string dir = rstripSlash(root); // (the root of a disk, "/", joins as "")
	for (uint i = 0; i + 1 < parts.size(); ++i)
	{
		if (parts[i].empty()) continue;
		dir += "/" + NLMISC::toLowerAscii(parts[i]);
	}
	const std::string &file = parts[parts.size() - 1];
	std::string lower = dir + "/" + NLMISC::toLowerAscii(file);
	if (NLMISC::CFile::fileExists(lower) || NLMISC::CFile::isDirectory(lower))
	{
		out = lower;
		return true;
	}
	std::string verbatim = dir + "/" + file;
	if (NLMISC::CFile::fileExists(verbatim) || NLMISC::CFile::isDirectory(verbatim))
	{
		out = verbatim;
		return true;
	}
	return false;
}

// The absolute path of a file without "." and ".." components: the search of the project goes up by the names of the folders,
// and a folder the path goes into and out of again is not above the file
std::string absolutePath(const std::string &path)
{
	const std::string full = normalizeSlashes(NLMISC::CPath::getFullPath(path, false));
	// (makePathAbsolute ends what it returns with a slash, and keeps one of the two slashes a network path starts with)
	const std::string clean = rstripSlash(NLMISC::CPath::makePathAbsolute(full, NLMISC::CPath::getCurrentPath(), true));
	return full.compare(0, 2, "//") == 0 ? "/" + clean : clean;
}

} /* anonymous namespace */

void setDefaultRoot(const std::string &root)
{
	g_defaultRoot = normalizeRoot(root);
}

const std::string &defaultRoot()
{
	return g_defaultRoot;
}

void addAlias(const std::string &windowsPrefix, const std::string &replacementRoot)
{
	SAlias a;
	a.Prefix = NLMISC::toLowerAscii(rstripSlash(normalizeSlashes(windowsPrefix)));
	a.Root = normalizeRoot(replacementRoot);
	g_aliases.push_back(a);
}

void reset()
{
	g_defaultRoot.clear();
	g_aliases.clear();
	g_missingRoot.clear();
	g_missingRootSaid = false;
}

bool deduceRoot(const std::string &inputPath, std::string &root, std::string &why)
{
	const std::string notFound = inputPath + ": the graphics folder is not found";
	const std::string project = NLPIPELINE::CAssetPaths::findProjectRoot(absolutePath(inputPath));
	if (project.empty())
	{
		why = notFound + ": it is the folder 'graphics' of the project of the input, the nearest folder above it that holds a '.nel' folder, "
		                 "and no folder above it holds one; give the graphics folder with --db <graphics folder>";
		return false;
	}
	NLPIPELINE::CAssetPaths paths;
	std::string error;
	if (!paths.initFromRoot(project, error))
	{
		why = notFound + ". " + error + " Or give the graphics folder with --db <graphics folder>";
		return false;
	}
	root = normalizeRoot(paths.graphicsFolder());
	return true;
}

bool setRootFromInput(const std::string &inputPath)
{
	if (!g_defaultRoot.empty())
		return true;
	std::string root, why;
	if (deduceRoot(inputPath, root, why))
	{
		setDefaultRoot(root);
		g_missingRoot.clear();
		return true;
	}
	g_missingRoot = why;
	return false;
}

bool missingRootNeeded()
{
	return g_missingRootSaid;
}

bool resolve(const std::string &authoredPath, std::string &out)
{
	std::string norm = normalizeSlashes(authoredPath);
	std::string normLower = NLMISC::toLowerAscii(norm);

	// Longest matching registered alias wins.
	const SAlias *best = nullptr;
	for (uint i = 0; i < g_aliases.size(); ++i)
	{
		const SAlias &a = g_aliases[i];
		if (a.Prefix.empty()) continue;
		if (normLower.compare(0, a.Prefix.size(), a.Prefix) != 0) continue;
		if (norm.size() > a.Prefix.size() && norm[a.Prefix.size()] != '/') continue;
		if (!best || a.Prefix.size() > best->Prefix.size()) best = &a;
	}
	if (best)
	{
		std::string rel = norm.substr(best->Prefix.size());
		while (!rel.empty() && rel[0] == '/') rel = rel.substr(1);
		return resolvePathCI(best->Root, rel, out);
	}

	// Fallback: strip the drive letter and a leading "graphics"/"database" path component,
	// resolve the remainder under the default root.
	std::string rel = norm;
	std::string::size_type colon = rel.find(':');
	if (colon != std::string::npos) rel = rel.substr(colon + 1);
	// The historical network share of the database (\\Amiga\3D\Database), still stored in old files,
	// is the same as the "database" component of W:\database
	{
		static const char share[] = "//amiga/3d/database/";
		if (NLMISC::toLowerAscii(rel.substr(0, sizeof(share) - 1)) == share)
			rel = rel.substr(sizeof(share) - 1);
	}
	while (!rel.empty() && rel[0] == '/') rel = rel.substr(1);
	{
		std::string::size_type slash = rel.find('/');
		if (slash != std::string::npos)
		{
			std::string first = NLMISC::toLowerAscii(rel.substr(0, slash));
			if (first == "graphics" || first == "database")
				rel = rel.substr(slash + 1);
		}
	}
	if (g_defaultRoot.empty())
	{
		if (!g_missingRoot.empty() && !g_missingRootSaid)
		{
			fprintf(stderr, "ERROR: %s\n", g_missingRoot.c_str());
			g_missingRootSaid = true;
		}
		return false;
	}
	return resolvePathCI(g_defaultRoot, rel, out);
}

std::string notResolved(const std::string &authoredPath)
{
	const std::string folder = "the graphics folder" + (g_defaultRoot.empty() ? std::string(" (none is given: --db)") : " '" + g_defaultRoot + "'");
	std::string rest, found;
	if (PIPELINE::MAX::isDatabaseSharePath(authoredPath, rest) && normalizeSlashes(authoredPath).compare(0, 2, "//") != 0)
	{
		const std::string form = "is a path of the network share of the database without the two backslashes before its name, which opens no file";
		const std::string stored = PIPELINE::MAX::graphicsFolderPath(rest);
		if (resolve(stored, found))
			return form + "; " + folder + " has the file: store its path there, '" + stored + "' (pipeline_max_rewrite_assets share does it)";
		return form + ", and " + folder + " has no such file: store the path of a file that is there, " + PIPELINE::MAX::graphicsFolderPath("...");
	}
	return "is no file of " + folder + " (the drive and the first folder 'graphics' or 'database' of the path dropped): store the path of a file that is there, "
	    + PIPELINE::MAX::graphicsFolderPath("...");
}

} /* namespace DBPATH */

/* end of file */
