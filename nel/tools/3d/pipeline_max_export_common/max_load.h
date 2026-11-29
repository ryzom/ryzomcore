/**
 * \file max_load.h
 * \brief The one .max scene loader of the export toolchain: OLE compound file in,
 * DllDirectory/ClassDirectory3/Scene parsed against the full class registry. Previously this
 * ~25-line orchestration (and the registry list, with accidentally drifting subsets) was
 * hand-rolled in every tool main; the per-file process flows now RECEIVE a loaded scene from
 * their caller instead of parsing their own — the standalone tools load once here and call the
 * flow, and the glTF writer loads once and feeds all of its process flows the same instance.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_MAX_LOAD_H
#define PIPELINE_MAX_EXPORT_COMMON_MAX_LOAD_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

namespace PIPELINE {
namespace MAX {
class CDllDirectory;
class CClassDirectory3;
class CConfig;
class CScene;
class CSceneClassRegistry;
}
}

namespace PMAXLOAD {

struct SLoadedMax
{
	PIPELINE::MAX::CDllDirectory *Dll;
	PIPELINE::MAX::CClassDirectory3 *Cd;
	PIPELINE::MAX::CScene *Scene;
	/// Only with loadConfig: the parsed Config stream (scripted plugin definitions), NULL when
	/// the file has none
	PIPELINE::MAX::CConfig *Config;
	SLoadedMax()
	    : Dll(nullptr)
	    , Cd(nullptr)
	    , Scene(nullptr)
	    , Config(nullptr)
	{
	}
};

// One-time registry construction — the FULL class set (builtin + update1 + epoly + biped +
// nelpatch). Chunks of unregistered classes parse as raw containers, so the superset is the
// safe default for every tool (verified byte-stable corpus-wide when the tools that carried
// partial lists moved here).
PIPELINE::MAX::CSceneClassRegistry *sceneRegistry();

// Load and parse a .max file's DllDirectory/ClassDirectory3/Scene streams (VersionUnknown), and
// with loadConfig its Config stream (the stored scripted plugin definitions, see
// CConfig::findScriptClass). Returns false and leaves lm empty on failure. Caller owns the
// pointers (or use loadMaxFileCached).
bool loadMaxFile(const std::string &path, SLoadedMax &lm, bool loadConfig = false);

// Cached load, keyed by path (also caches failure). Used for XRef and interface files.
SLoadedMax *loadMaxFileCached(const std::string &path);

// Is this path's load in the cache (a success or a cached failure)?
bool isCachedFile(const std::string &path);

// The paths in the cache (successes and cached failures), in key order.
void cachedFiles(std::vector<std::string> &paths);

// Drops the cached load of one file, for a caller that has just written it. The path is compared
// with the cache keys as a standardized path, case-insensitively on Windows. Returns the number of
// entries dropped. Pointers the cache handed out for that file are invalid afterwards.
uint dropCachedFile(const std::string &path);

// Drops the cached loads whose file changed since it was read (size or modification time
// differ, or the file appeared or disappeared). Returns the number of entries dropped. The
// modification time has a resolution of one second: a caller that rewrites a file within the
// second it was read uses dropCachedFile.
uint dropChangedCachedFiles();

// Drops every cached load.
void clearCache();

} /* namespace PMAXLOAD */

#endif /* PIPELINE_MAX_EXPORT_COMMON_MAX_LOAD_H */

/* end of file */
