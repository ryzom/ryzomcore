/**
 * \file asset_paths.h
 * \brief Authored path strings (the absolute paths .max files store, the bare names NeL data
 * stores) to files under the graphics folder of a project, and files back to authored strings.
 * Explicit object, no process-wide state of its own: a tool constructs one per project root (the
 * directory listings it reads have some, see CAssetPaths).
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

#ifndef NLPIPELINE_ASSET_PATHS_H
#define NLPIPELINE_ASSET_PATHS_H

#include <nel/misc/types_nl.h>

#include <map>
#include <string>
#include <vector>

namespace NLPIPELINE {

/// The outcome of one resolution. On failure it names the authored string, its normalised form,
/// the rule that failed and a remedy; nothing is substituted silently: when a texture is found by
/// another rule than its authored path (another extension, the bare name), Rule says which and
/// Message says why the authored path did not resolve.
class CAssetPathResult
{
public:
	/// The rules, in the order they apply.
	enum TRule
	{
		RuleNone,
		/// 1. Cleaning: cut at the first NUL, trailing spaces dropped, '\' to '/', repeated '/'
		/// collapsed (except a leading '//'), '.' components dropped, '..' rejected.
		RuleClean,
		/// 2. A drive (R:, W:, any letter) or a leading '/' followed by 'graphics' or 'database',
		/// or a relative path starting with one of them: the rest is relative to the graphics folder.
		RuleGraphicsPrefix,
		/// 2. The historical network forms '//amiga/3d/database/' and '//database/': the rest is
		/// relative to the graphics folder.
		RuleNetworkDatabase,
		/// 2. A relative path: relative to the graphics folder.
		RuleRelative,
		/// 2. A drive path into another folder of the project root (leveldesign, sound, code,
		/// patchman, pipeline, redist, build_*): outside the graphics folder, not read.
		RuleOutsideGraphics,
		/// 2. A drive or network path whose first folder is neither graphics nor a folder of the
		/// project root (E:\Work\...).
		RuleUnknownPrefix,
		/// 3. Each component matched against the real directory listing: the exact name, else the
		/// one entry that differs only in ASCII case.
		RuleComponentMatch,
		/// 4. Textures: the same directory and stem with another extension, in the order png, tga,
		/// dds, jpg.
		RuleOtherExtension,
		/// 4. Textures: the bare file name (then the same stem with another extension) in the
		/// texture folders.
		RuleBareName,
		/// A file to the authored string written into a .max file.
		RuleReverse
	};

	enum TFailure
	{
		FailureNone,
		FailureNotInitialised, ///< the object has no graphics folder
		FailureEmpty, ///< nothing that names a file is left after cleaning
		FailureParentComponent, ///< a '..' component
		FailureOutsideGraphics, ///< refers to another folder of the project root
		FailureUnknownPrefix, ///< a drive or network path the rules do not map
		FailureNotFound, ///< a component does not exist
		FailureAmbiguousCase, ///< a component matches several entries that differ only in case
		FailureAmbiguous, ///< the bare name is in several texture folders, as files that differ
		FailureNotUnderGraphics ///< reverse: the file is not inside the graphics folder
	};

	CAssetPathResult()
	    : Rule(RuleNone)
	    , Failure(FailureNone)
	    , PathRule(RuleNone)
	    , PathFailure(FailureNone)
	{
	}

	bool ok() const { return Failure == FailureNone; }

	/// The string as given. In the reverse direction: the authored string produced, or on failure
	/// the file as given.
	std::string Authored;
	/// The string after cleaning (forward slashes, drive or network prefix kept).
	std::string Normalised;
	/// On success the rule that found the file, on failure the rule that failed.
	TRule Rule;
	TFailure Failure;
	/// For a texture searched further than its authored path (Rule is RuleOtherExtension or
	/// RuleBareName): the rule and failure of the authored path itself. RuleNone otherwise.
	TRule PathRule;
	TFailure PathFailure;
	/// The file, absolute, with the case of the file system (empty on failure).
	std::string Path;
	/// Path relative to the graphics folder, '/' separated, with the case of the file system.
	std::string Relative;
	/// The files of an ambiguity, or the identical copies a bare name was found as.
	std::vector<std::string> Candidates;
	/// What happened, naming the authored string, the normalised form, the graphics folder and the
	/// rule. Also set on a success by another rule than the authored path.
	std::string Message;
	/// What to do about a failure.
	std::string Remedy;

	static const char *ruleName(TRule rule);
	static const char *failureName(TFailure failure);
};

/** The path rules of one project.
 *
 *	The file system as it is given: the components are matched against the directory listings the
 *	file system gives (NLMISC::CPath::getPathContent, CFile::isDirectory). A symbolic link or a junction
 *	inside the graphics folder is followed as the file system follows it and keeps its own name in
 *	Path and Relative: nothing is canonicalised, so a link to a folder elsewhere is taken as the folder
 *	inside the graphics folder that it stands for. On Windows an entry with the system attribute is not
 *	listed, and so is not found. Paths of 260 characters and more are not supported on Windows (the file
 *	calls use no long-path prefix, and the tools declare no long-path awareness): what lies past that
 *	length is reported as not found.
 *
 *	One thread at a time: the const methods fill a cache of the directory listings, and the listings
 *	come from NLMISC::CPath::getPathContent, which keeps its state in globals of the process, so two
 *	objects used in two threads at once are not safe either.
 */
class CAssetPaths
{
public:
	CAssetPaths();

	/// The nearest directory from start upward (start included) that holds a '.nel' directory, with
	/// a final slash; empty when there is none. A file as start begins at its directory. The root of
	/// the file system ('/', a drive) is one of the directories (CProjectConfig::init walks the same way).
	static std::string findProjectRoot(const std::string &start);

	/// Uses a project root (the directory that holds '.nel'); the graphics folder is
	/// '<root>/graphics'. False, with the reason in error, when root has no '.nel' directory or no
	/// graphics folder. Nothing is created.
	bool initFromRoot(const std::string &root, std::string &error);
	/// Uses a graphics folder directly, for a layout without '.nel'. There is no project root then:
	/// a reference into another folder of a root is still reported as outside the graphics folder.
	bool initFromGraphicsFolder(const std::string &graphics, std::string &error);

	bool valid() const { return !m_Graphics.empty(); }
	/// With a final slash; empty without a project root.
	const std::string &projectRoot() const { return m_Root; }
	/// With a final slash.
	const std::string &graphicsFolder() const { return m_Graphics; }

	/// The folders the bare-name search looks in, in order: absolute, or relative to the graphics
	/// folder (as the projects of a build workspace list them). A folder that does not exist or
	/// is not inside the graphics folder is left out and listed in textureFolderErrors.
	void setTextureFolders(const std::vector<std::string> &folders);
	/// The folders in use, absolute, with the case of the file system and a final slash.
	const std::vector<std::string> &textureFolders() const { return m_TextureFolders; }
	const std::vector<std::string> &textureFolderErrors() const { return m_TextureFolderErrors; }

	/// An authored path to a file (XRef source, interface file): rules 1 to 3.
	CAssetPathResult resolveFile(const std::string &authored) const;
	/// An authored texture path to a texture file: rules 1 to 4. A path that does not resolve
	/// (other than a reference outside the graphics folder or with '..') goes on to the bare-name
	/// search; the result then says so.
	CAssetPathResult resolveTexture(const std::string &authored) const;
	/// A texture by its bare file name (a path is cut to its file name) through extraFolders
	/// (absolute directories, may be NULL) and then the texture folders: the exact name first, then
	/// the same stem with png, tga, dds, jpg. Found in several folders as files that differ is a
	/// failure listing them (FailureAmbiguous), never a silent pick.
	CAssetPathResult findTexture(const std::string &bareName, const std::vector<std::string> *extraFolders) const;

	/// A file inside the graphics folder to the string written into a .max file:
	/// 'R:\graphics\<relative path>' with backslashes and the case of the file system. The file must
	/// exist. The result's Authored holds the string.
	CAssetPathResult toAuthoredPath(const std::string &file) const;
	/// The bare name NeL data stores for a file (CTextureFile, the nel_tex*_file of a sidecar): its
	/// file name as given.
	static std::string bareName(const std::string &file);

	/// A folder, absolute or relative to the graphics folder (as the texture folders are given), to the
	/// folder on disk: each component matched as rule 3 matches it. out receives it absolute, with the
	/// case of the file system and a final slash. False, with the reason in error, for a folder outside
	/// the graphics folder, with a '..' component, missing, or matching several entries that differ only
	/// in case.
	bool resolveFolder(const std::string &folder, std::string &out, std::string &error) const;

	/// Forgets the directory listings read so far (after files were added, removed or renamed).
	void clearCache();

private:
	struct CListing
	{
		bool Exists;
		std::vector<std::string> Dirs;
		std::vector<std::string> Files;
		/// The places of the entries in Dirs and in Files, by their names in ASCII lower case.
		std::multimap<std::string, uint> DirsByName;
		std::multimap<std::string, uint> FilesByName;
	};
	const CListing &listing(const std::string &dir) const;

	enum TEntryKind
	{
		EntryDir,
		EntryFile
	};
	/// Finds name in dir: the exact entry, else the single ASCII case-insensitive one. Returns 0
	/// when found (out = the real name), 1 when missing, 2 when ambiguous (candidates filled).
	int matchEntry(const std::string &dir, const std::string &name, TEntryKind kind, std::string &out,
	    std::vector<std::string> *candidates) const;
	/// Rules 1 and 2: fills result.Normalised, the components relative to the graphics folder and
	/// result.Rule; false with result's failure set.
	bool classify(const std::string &authored, CAssetPathResult &result, std::vector<std::string> &components) const;
	/// Rule 3 on components relative to the graphics folder, the last one a file.
	bool matchComponents(const std::vector<std::string> &components, CAssetPathResult &result) const;
	void fail(CAssetPathResult &result, CAssetPathResult::TFailure failure, const std::string &message,
	    const std::string &remedy) const;

	std::string m_Root;
	std::string m_Graphics;
	std::vector<std::string> m_TextureFolders;
	std::vector<std::string> m_TextureFolderErrors;
	mutable std::map<std::string, CListing> m_Listings;
};

} /* namespace NLPIPELINE */

#endif /* NLPIPELINE_ASSET_PATHS_H */

/* end of file */
