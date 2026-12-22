/**
 * \file asset_paths.cpp
 * \brief See asset_paths.h.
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
#include "nel/pipeline/asset_paths.h"

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/string_common.h>

using namespace std;
using namespace NLMISC;

namespace NLPIPELINE {

namespace {

// Texture extensions in the order the other-extension and bare-name rules try them
const char *const s_TextureExtensions[] = { "png", "tga", "dds", "jpg" };
const uint s_TextureExtensionCount = sizeof(s_TextureExtensions) / sizeof(s_TextureExtensions[0]);

// Folders of a project root other than graphics: a drive path into one of them is outside the
// graphics folder
bool isRootFolderName(const std::string &lower)
{
	return lower == "leveldesign" || lower == "sound" || lower == "code" || lower == "patchman"
	    || lower == "pipeline" || lower == "redist" || lower == "distribution" || lower == "pub"
	    || lower.compare(0, 6, "build_") == 0;
}

bool isGraphicsName(const std::string &lower)
{
	return lower == "graphics" || lower == "database";
}

bool isDriveLetter(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// Cut at the first NUL (stored strings can carry bytes past their terminator), drop trailing
// spaces, backslashes to slashes.
std::string cleanString(const std::string &s)
{
	std::string res = s.c_str();
	while (!res.empty() && res[res.size() - 1] == ' ')
		res.resize(res.size() - 1);
	for (std::string::size_type i = 0; i < res.size(); ++i)
		if (res[i] == '\\')
			res[i] = '/';
	return res;
}

std::string joinPath(const std::vector<std::string> &parts, uint first, char sep)
{
	std::string res;
	for (uint i = first; i < parts.size(); ++i)
	{
		if (i > first)
			res += sep;
		res += parts[i];
	}
	return res;
}

bool samePathPrefix(const std::string &path, const std::string &prefix)
{
	if (path.size() < prefix.size())
		return false;
#ifdef NL_OS_WINDOWS
	return nlstricmp(path.substr(0, prefix.size()), prefix) == 0;
#else
	return path.compare(0, prefix.size(), prefix) == 0;
#endif
}

// Splits a cleaned relative path into components: empty and '.' components dropped. False when
// there is a '..' component.
bool splitComponents(const std::string &body, std::vector<std::string> &out)
{
	out.clear();
	std::vector<std::string> parts;
	explode(body, std::string("/"), parts, false);
	for (uint i = 0; i < parts.size(); ++i)
	{
		if (parts[i].empty() || parts[i] == ".")
			continue;
		if (parts[i] == "..")
			return false;
		out.push_back(parts[i]);
	}
	return true;
}

} /* anonymous namespace */

// ---------------------------------------------------------------------------------------------

const char *CAssetPathResult::ruleName(TRule rule)
{
	switch (rule)
	{
	case RuleNone: return "none";
	case RuleClean: return "1 cleaning";
	case RuleGraphicsPrefix: return "2 graphics or database prefix";
	case RuleNetworkDatabase: return "2 network database prefix";
	case RuleRelative: return "2 relative to the graphics folder";
	case RuleOutsideGraphics: return "2 outside the graphics folder";
	case RuleUnknownPrefix: return "2 unknown prefix";
	case RuleComponentMatch: return "3 component match";
	case RuleOtherExtension: return "4 other extension";
	case RuleBareName: return "4 bare name in the texture folders";
	case RuleReverse: return "file to authored path";
	}
	return "?";
}

const char *CAssetPathResult::failureName(TFailure failure)
{
	switch (failure)
	{
	case FailureNone: return "none";
	case FailureNotInitialised: return "no graphics folder";
	case FailureEmpty: return "names no file";
	case FailureParentComponent: return "'..' component";
	case FailureOutsideGraphics: return "outside the graphics folder";
	case FailureUnknownPrefix: return "unknown prefix";
	case FailureNotFound: return "not found";
	case FailureAmbiguousCase: return "ambiguous case";
	case FailureAmbiguous: return "ambiguous";
	case FailureNotUnderGraphics: return "not inside the graphics folder";
	}
	return "?";
}

// ---------------------------------------------------------------------------------------------

CAssetPaths::CAssetPaths()
{
}

std::string CAssetPaths::findProjectRoot(const std::string &start)
{
	std::string dir = CPath::standardizePath(start, false);
	if (!dir.empty() && CFile::fileExists(dir) && !CFile::isDirectory(dir))
		dir = CPath::standardizePath(CFile::getPath(dir), false);
	while (dir.size() > 1 && dir[dir.size() - 1] == '/')
		dir.resize(dir.size() - 1);
	while (!dir.empty())
	{
		if (CFile::isDirectory(dir + "/.nel"))
			return dir + "/";
		std::string::size_type sep = CFile::getLastSeparator(dir);
		if (sep == std::string::npos)
			break;
		if (sep == 0)
			return CFile::isDirectory("/.nel") ? std::string("/") : std::string();
		dir = dir.substr(0, sep);
	}
	return std::string();
}

bool CAssetPaths::initFromRoot(const std::string &root, std::string &error)
{
	m_Root.clear();
	m_Graphics.clear();
	clearCache();
	std::string r = CPath::standardizePath(root, true);
	if (!CFile::isDirectory(r + ".nel"))
	{
		error = toString("'%s' holds no '.nel' directory. The project root is the folder that holds '.nel'; "
		                 "open a file inside a project root, or give its graphics folder explicitly.",
		    r.c_str());
		return false;
	}
	std::string real;
	if (matchEntry(r, "graphics", EntryDir, real, nullptr) != 0)
	{
		error = toString("The project root '%s' has no 'graphics' folder. The graphics folder must be "
		                 "'<root>/graphics'; check the graphics repository out there.",
		    r.c_str());
		return false;
	}
	m_Root = r;
	m_Graphics = r + real + "/";
	m_TextureFolders.clear();
	m_TextureFolderErrors.clear();
	return true;
}

bool CAssetPaths::initFromGraphicsFolder(const std::string &graphics, std::string &error)
{
	m_Root.clear();
	m_Graphics.clear();
	clearCache();
	std::string g = CPath::standardizePath(graphics, true);
	if (!CFile::isDirectory(g))
	{
		error = toString("The graphics folder '%s' does not exist; give an existing folder.", g.c_str());
		return false;
	}
	m_Graphics = g;
	m_TextureFolders.clear();
	m_TextureFolderErrors.clear();
	return true;
}

void CAssetPaths::clearCache()
{
	m_Listings.clear();
}

const CAssetPaths::CListing &CAssetPaths::listing(const std::string &dir) const
{
	std::map<std::string, CListing>::iterator it = m_Listings.find(dir);
	if (it != m_Listings.end())
		return it->second;
	CListing &l = m_Listings[dir];
	l.Exists = CFile::isDirectory(dir);
	if (l.Exists)
	{
		std::vector<std::string> dirs, files;
		CPath::getPathContent(dir, false, true, false, dirs, nullptr, true);
		CPath::getPathContent(dir, false, false, true, files, nullptr, true);
		for (uint i = 0; i < dirs.size(); ++i)
		{
			std::string d = dirs[i];
			while (!d.empty() && d[d.size() - 1] == '/')
				d.resize(d.size() - 1);
			l.Dirs.push_back(CFile::getFilename(d));
		}
		for (uint i = 0; i < files.size(); ++i)
			l.Files.push_back(CFile::getFilename(files[i]));
		for (uint i = 0; i < l.Dirs.size(); ++i)
			l.DirsByName.insert(std::make_pair(toLowerAscii(l.Dirs[i]), i));
		for (uint i = 0; i < l.Files.size(); ++i)
			l.FilesByName.insert(std::make_pair(toLowerAscii(l.Files[i]), i));
	}
	return l;
}

int CAssetPaths::matchEntry(const std::string &dir, const std::string &name, TEntryKind kind, std::string &out,
    std::vector<std::string> *candidates) const
{
	const CListing &l = listing(dir);
	const std::vector<std::string> &entries = kind == EntryDir ? l.Dirs : l.Files;
	const std::multimap<std::string, uint> &byName = kind == EntryDir ? l.DirsByName : l.FilesByName;
	typedef std::multimap<std::string, uint>::const_iterator TPlace;
	const std::pair<TPlace, TPlace> range = byName.equal_range(toLowerAscii(name));
	std::vector<std::string> matches;
	for (TPlace it = range.first; it != range.second; ++it)
	{
		if (entries[it->second] == name)
		{
			out = name;
			return 0;
		}
		matches.push_back(entries[it->second]);
	}
	if (matches.size() == 1)
	{
		out = matches[0];
		return 0;
	}
	if (matches.empty())
		return 1;
	if (candidates)
	{
		candidates->clear();
		for (uint i = 0; i < matches.size(); ++i)
			candidates->push_back(dir + matches[i]);
	}
	return 2;
}

void CAssetPaths::fail(CAssetPathResult &result, CAssetPathResult::TFailure failure, const std::string &message,
    const std::string &remedy) const
{
	result.Failure = failure;
	result.Path.clear();
	result.Relative.clear();
	result.Message = toString("'%s' (normalised '%s'): %s [rule %s, graphics folder '%s']",
	    result.Authored.c_str(), result.Normalised.c_str(), message.c_str(),
	    CAssetPathResult::ruleName(result.Rule), m_Graphics.c_str());
	result.Remedy = remedy;
}

bool CAssetPaths::classify(const std::string &authored, CAssetPathResult &result, std::vector<std::string> &components) const
{
	components.clear();
	result.Authored = authored;
	result.Rule = CAssetPathResult::RuleClean;
	if (!valid())
	{
		fail(result, CAssetPathResult::FailureNotInitialised, "no graphics folder is set", "initialise the paths from a project root or a graphics folder");
		return false;
	}

	std::string s = cleanString(authored);

	// Prefix: network ('//'), drive ('X:'), rooted ('/') or relative
	enum TPrefix
	{
		PrefixNetwork,
		PrefixDrive,
		PrefixRooted,
		PrefixRelative
	} prefix;
	std::string head, body;
	if (s.size() >= 2 && s[0] == '/' && s[1] == '/')
	{
		prefix = PrefixNetwork;
		head = "//";
		body = s.substr(2);
	}
	else if (s.size() >= 2 && isDriveLetter(s[0]) && s[1] == ':')
	{
		prefix = PrefixDrive;
		head = s.substr(0, 2) + "/";
		body = s.substr(2);
	}
	else if (!s.empty() && s[0] == '/')
	{
		prefix = PrefixRooted;
		head = "/";
		body = s.substr(1);
	}
	else
	{
		prefix = PrefixRelative;
		body = s;
	}

	std::vector<std::string> parts;
	bool noParent = splitComponents(body, parts);
	result.Normalised = head + joinPath(parts, 0, '/');
	if (!noParent)
	{
		std::vector<std::string> raw;
		explode(body, std::string("/"), raw, true);
		result.Normalised = head + joinPath(raw, 0, '/');
		fail(result, CAssetPathResult::FailureParentComponent, "contains a '..' component, which is not followed",
		    "store the path without '..' (pick the file again)");
		return false;
	}
	if (parts.empty())
	{
		fail(result, CAssetPathResult::FailureEmpty, "names no file", "pick the file again");
		return false;
	}

	uint first = 0;
	std::string c0 = toLowerAscii(parts[0]);
	if (prefix == PrefixNetwork)
	{
		if (parts.size() >= 3 && c0 == "amiga" && toLowerAscii(parts[1]) == "3d" && toLowerAscii(parts[2]) == "database")
			first = 3;
		else if (c0 == "database")
			first = 1;
		else
		{
			result.Rule = CAssetPathResult::RuleUnknownPrefix;
			fail(result, CAssetPathResult::FailureUnknownPrefix,
			    "is a network path other than the historical database shares '//amiga/3d/database/' and '//database/'",
			    "pick the file again from the graphics folder");
			return false;
		}
		result.Rule = CAssetPathResult::RuleNetworkDatabase;
	}
	else if (prefix == PrefixDrive || prefix == PrefixRooted)
	{
		if (isGraphicsName(c0))
		{
			first = 1;
			result.Rule = CAssetPathResult::RuleGraphicsPrefix;
		}
		else if (isRootFolderName(c0))
		{
			result.Rule = CAssetPathResult::RuleOutsideGraphics;
			std::string where = m_Root.empty()
			    ? std::string("a folder of the project root, not the graphics folder")
			    : toString("'%s%s', outside the graphics folder", m_Root.c_str(), joinPath(parts, 0, '/').c_str());
			fail(result, CAssetPathResult::FailureOutsideGraphics,
			    toString("refers to %s; only the graphics folder is read", where.c_str()),
			    "move the file into the graphics folder and pick it again");
			return false;
		}
		else
		{
			result.Rule = CAssetPathResult::RuleUnknownPrefix;
			fail(result, CAssetPathResult::FailureUnknownPrefix,
			    toString("starts with '%s', which is neither 'graphics' nor 'database' nor a folder of the project root", parts[0].c_str()),
			    "pick the file again from the graphics folder");
			return false;
		}
	}
	else
	{
		if (isGraphicsName(c0))
		{
			first = 1;
			result.Rule = CAssetPathResult::RuleGraphicsPrefix;
		}
		else
		{
			result.Rule = CAssetPathResult::RuleRelative;
		}
	}

	for (uint i = first; i < parts.size(); ++i)
		components.push_back(parts[i]);
	if (components.empty())
	{
		fail(result, CAssetPathResult::FailureEmpty, "names the graphics folder itself, no file", "pick the file again");
		return false;
	}
	return true;
}

bool CAssetPaths::matchComponents(const std::vector<std::string> &components, CAssetPathResult &result) const
{
	std::string dir = m_Graphics;
	std::string rel;
	for (uint i = 0; i < components.size(); ++i)
	{
		bool last = i + 1 == components.size();
		std::string real;
		std::vector<std::string> candidates;
		int m = matchEntry(dir, components[i], last ? EntryFile : EntryDir, real, &candidates);
		if (m != 0)
		{
			CAssetPathResult::TRule prefixRule = result.Rule;
			result.Rule = CAssetPathResult::RuleComponentMatch;
			if (m == 1)
			{
				fail(result, CAssetPathResult::FailureNotFound,
				    toString("%s '%s' not found in '%s' (resolved by rule %s)", last ? "file" : "folder",
				        components[i].c_str(), dir.c_str(), CAssetPathResult::ruleName(prefixRule)),
				    "update the graphics folder, or pick the file again");
			}
			else
			{
				result.Candidates = candidates;
				fail(result, CAssetPathResult::FailureAmbiguousCase,
				    toString("'%s' matches %u entries of '%s' that differ only in case", components[i].c_str(),
				        (uint)candidates.size(), dir.c_str()),
				    "rename the entries so their names differ by more than case");
			}
			// The directory of the last component, for the other-extension rule
			result.Path = (m == 1 && last) ? dir : std::string();
			return false;
		}
		rel += rel.empty() ? real : "/" + real;
		if (!last)
			dir += real + "/";
	}
	result.Relative = rel;
	result.Path = m_Graphics + rel;
	return true;
}

CAssetPathResult CAssetPaths::resolveFile(const std::string &authored) const
{
	CAssetPathResult result;
	std::vector<std::string> components;
	if (!classify(authored, result, components))
		return result;
	CAssetPathResult::TRule prefixRule = result.Rule;
	if (!matchComponents(components, result))
	{
		result.Path.clear();
		return result;
	}
	result.Rule = prefixRule;
	return result;
}

CAssetPathResult CAssetPaths::resolveTexture(const std::string &authored) const
{
	CAssetPathResult result;
	std::vector<std::string> components;
	if (!classify(authored, result, components))
	{
		// A reference outside the graphics folder, a '..' path, a missing root: never searched for
		if (result.Failure != CAssetPathResult::FailureUnknownPrefix)
			return result;
	}
	else
	{
		CAssetPathResult::TRule prefixRule = result.Rule;
		if (matchComponents(components, result))
		{
			result.Rule = prefixRule;
			return result;
		}
		if (result.Failure == CAssetPathResult::FailureAmbiguousCase)
			return result;

		// 4. The same directory and stem with another extension
		std::string lastDir = result.Path;
		result.Path.clear();
		if (!lastDir.empty())
		{
			const std::string &file = components.back();
			std::string stem = CFile::getFilenameWithoutExtension(file);
			std::string ext = toLowerAscii(CFile::getExtension(file));
			for (uint e = 0; e < s_TextureExtensionCount; ++e)
			{
				if (ext == s_TextureExtensions[e])
					continue;
				std::string real;
				if (matchEntry(lastDir, stem + "." + s_TextureExtensions[e], EntryFile, real, nullptr) == 0)
				{
					CAssetPathResult found = result;
					found.PathFailure = result.Failure;
					found.PathRule = result.Rule;
					found.Failure = CAssetPathResult::FailureNone;
					found.Rule = CAssetPathResult::RuleOtherExtension;
					found.Remedy.clear();
					found.Path = lastDir + real;
					found.Relative = found.Path.substr(m_Graphics.size());
					found.Message = result.Message + toString("; found '%s' (same stem, other extension)", real.c_str());
					return found;
				}
			}
		}
	}

	// 4. The bare name in the texture folders
	CAssetPathResult byName = findTexture(components.empty() ? result.Normalised : components.back(), nullptr);
	byName.Authored = result.Authored;
	byName.Normalised = result.Normalised;
	byName.PathFailure = result.Failure;
	byName.PathRule = result.Rule;
	byName.Message = result.Message + "; " + byName.Message;
	if (!byName.ok() && byName.Remedy.empty())
		byName.Remedy = result.Remedy;
	return byName;
}

bool CAssetPaths::resolveFolder(const std::string &folder, std::string &out, std::string &error) const
{
	std::string f = cleanString(folder);
	std::string rel;
	if (CPath::isAbsolutePath(f))
	{
		f = CPath::standardizePath(f, true);
		if (!samePathPrefix(f, m_Graphics))
		{
			error = toString("'%s' is not inside the graphics folder '%s'", folder.c_str(), m_Graphics.c_str());
			return false;
		}
		rel = f.substr(m_Graphics.size());
	}
	else
	{
		rel = f;
	}
	std::vector<std::string> parts;
	if (!splitComponents(rel, parts))
	{
		error = toString("'%s' contains a '..' component", folder.c_str());
		return false;
	}
	std::string dir = m_Graphics;
	for (uint i = 0; i < parts.size(); ++i)
	{
		std::string real;
		std::vector<std::string> candidates;
		int m = matchEntry(dir, parts[i], EntryDir, real, &candidates);
		if (m == 1)
		{
			error = toString("'%s': folder '%s' not found in '%s'", folder.c_str(), parts[i].c_str(), dir.c_str());
			return false;
		}
		if (m == 2)
		{
			error = toString("'%s': '%s' matches %u folders of '%s' that differ only in case", folder.c_str(),
			    parts[i].c_str(), (uint)candidates.size(), dir.c_str());
			return false;
		}
		dir += real + "/";
	}
	out = dir;
	return true;
}

void CAssetPaths::setTextureFolders(const std::vector<std::string> &folders)
{
	m_TextureFolders.clear();
	m_TextureFolderErrors.clear();
	for (uint i = 0; i < folders.size(); ++i)
	{
		std::string real, error;
		if (!resolveFolder(folders[i], real, error))
		{
			m_TextureFolderErrors.push_back(error);
			continue;
		}
		bool known = false;
		for (uint j = 0; j < m_TextureFolders.size() && !known; ++j)
			known = m_TextureFolders[j] == real;
		if (!known)
			m_TextureFolders.push_back(real);
	}
}

CAssetPathResult CAssetPaths::findTexture(const std::string &bareName, const std::vector<std::string> *extraFolders) const
{
	CAssetPathResult result;
	result.Authored = bareName;
	result.Rule = CAssetPathResult::RuleBareName;
	std::string name = CFile::getFilename(cleanString(bareName));
	result.Normalised = name;
	if (!valid())
	{
		fail(result, CAssetPathResult::FailureNotInitialised, "no graphics folder is set", "initialise the paths from a project root or a graphics folder");
		return result;
	}
	if (name.empty())
	{
		fail(result, CAssetPathResult::FailureEmpty, "names no file", "pick the texture again");
		return result;
	}

	// The folders: the extra ones first, then the texture folders, each once
	std::vector<std::string> folders;
	std::string notes;
	if (extraFolders)
	{
		for (uint i = 0; i < extraFolders->size(); ++i)
		{
			std::string real, error;
			if (resolveFolder((*extraFolders)[i], real, error))
				folders.push_back(real);
			else
				notes += toString("; extra folder skipped: %s", error.c_str());
		}
	}
	for (uint i = 0; i < m_TextureFolders.size(); ++i)
	{
		bool known = false;
		for (uint j = 0; j < folders.size() && !known; ++j)
			known = folders[j] == m_TextureFolders[i];
		if (!known)
			folders.push_back(m_TextureFolders[i]);
	}

	// The names in rank order: the name itself, then the stem with the other extensions
	std::vector<std::string> names;
	names.push_back(name);
	{
		std::string stem = CFile::getFilenameWithoutExtension(name);
		std::string ext = toLowerAscii(CFile::getExtension(name));
		for (uint e = 0; e < s_TextureExtensionCount; ++e)
			if (ext != s_TextureExtensions[e])
				names.push_back(stem + "." + s_TextureExtensions[e]);
	}

	std::vector<std::string> found;
	uint rank = 0;
	for (; rank < names.size() && found.empty(); ++rank)
	{
		for (uint f = 0; f < folders.size(); ++f)
		{
			std::string real;
			std::vector<std::string> candidates;
			int m = matchEntry(folders[f], names[rank], EntryFile, real, &candidates);
			if (m == 0)
				found.push_back(folders[f] + real);
			else if (m == 2)
				found.insert(found.end(), candidates.begin(), candidates.end());
		}
	}

	if (found.empty())
	{
		fail(result, CAssetPathResult::FailureNotFound,
		    toString("bare name '%s' (or its stem with png, tga, dds, jpg) is in none of the %u texture folders%s",
		        name.c_str(), (uint)folders.size(), notes.c_str()),
		    "add the texture to a texture folder, or pick it again");
		return result;
	}

	bool identical = true;
	for (uint i = 1; i < found.size() && identical; ++i)
		identical = CFile::thoroughFileCompare(found[0], found[i]);
	if (!identical)
	{
		result.Candidates = found;
		std::string list;
		for (uint i = 0; i < found.size(); ++i)
			list += (i ? ", '" : "'") + found[i] + "'";
		fail(result, CAssetPathResult::FailureAmbiguous,
		    toString("bare name '%s' is found as %u different files: %s%s", name.c_str(), (uint)found.size(), list.c_str(), notes.c_str()),
		    "remove or rename the duplicates, or pick the texture by its path");
		return result;
	}

	result.Failure = CAssetPathResult::FailureNone;
	result.Path = found[0];
	if (samePathPrefix(result.Path, m_Graphics))
		result.Relative = result.Path.substr(m_Graphics.size());
	if (found.size() > 1)
		result.Candidates = found;
	result.Message = toString("bare name '%s' found as '%s'%s%s", name.c_str(), result.Path.c_str(),
	    found.size() > 1 ? toString(" (%u identical copies)", (uint)found.size()).c_str() : "", notes.c_str());
	return result;
}

CAssetPathResult CAssetPaths::toAuthoredPath(const std::string &file) const
{
	CAssetPathResult result;
	result.Rule = CAssetPathResult::RuleReverse;
	std::string f = CPath::standardizePath(file, false);
	result.Authored = file;
	result.Normalised = f;
	if (!valid())
	{
		fail(result, CAssetPathResult::FailureNotInitialised, "no graphics folder is set", "initialise the paths from a project root or a graphics folder");
		return result;
	}
	if (f.size() <= m_Graphics.size() || !samePathPrefix(f, m_Graphics))
	{
		fail(result, CAssetPathResult::FailureNotUnderGraphics, "is not inside the graphics folder",
		    "copy the file into the graphics folder and pick it from there");
		return result;
	}
	std::vector<std::string> components;
	if (!splitComponents(f.substr(m_Graphics.size()), components))
	{
		fail(result, CAssetPathResult::FailureParentComponent, "contains a '..' component", "pick the file again");
		return result;
	}
	if (components.empty())
	{
		fail(result, CAssetPathResult::FailureEmpty, "names the graphics folder itself, no file", "pick a file");
		return result;
	}
	if (!matchComponents(components, result))
	{
		result.Path.clear();
		return result;
	}
	result.Rule = CAssetPathResult::RuleReverse;
	std::string rel = result.Relative;
	for (std::string::size_type i = 0; i < rel.size(); ++i)
		if (rel[i] == '/')
			rel[i] = '\\';
	result.Authored = "R:\\graphics\\" + rel;
	return result;
}

std::string CAssetPaths::bareName(const std::string &file)
{
	return CFile::getFilename(cleanString(file));
}

} /* namespace NLPIPELINE */

/* end of file */
