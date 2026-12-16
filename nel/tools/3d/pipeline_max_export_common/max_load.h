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
class CMaxDocument;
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
	/// Only with loadMaxDocument: the document the file was loaded through, which owns Dll, Cd
	/// and Scene (they point into it) and saves the file; NULL otherwise
	PIPELINE::MAX::CMaxDocument *Document;
	/// Only with loadMaxDocument, when the document class did not take the file: why (the file is
	/// loaded without a document, and cannot be saved)
	std::string DocumentError;
	SLoadedMax()
	    : Dll(nullptr)
	    , Cd(nullptr)
	    , Scene(nullptr)
	    , Config(nullptr)
	    , Document(nullptr)
	{
	}
};

// The library's registry of every class it types (PIPELINE::MAX::fullSceneClassRegistry), the
// one the loads of the export toolchain parse against.
PIPELINE::MAX::CSceneClassRegistry *sceneRegistry();

// Load and parse a .max file's DllDirectory/ClassDirectory3/Scene streams (VersionUnknown), and
// with loadConfig its Config stream (the stored scripted plugin definitions, see
// CConfig::findScriptClass). Returns false and leaves lm empty on failure. Caller owns the
// pointers (or use loadMaxFileCached).
bool loadMaxFile(const std::string &path, SLoadedMax &lm, bool loadConfig = false);

// Load a .max file to edit and save it: through a PIPELINE::MAX::CMaxDocument (no Config), which
// lm.Document owns along with the parsed streams. A file whose Scene does not rebuild byte for
// byte loads with its document, whose save says why (CMaxDocument::isWritable). A file the
// document class does not take (other entries than root streams, stream names it cannot keep, a
// Scene that cannot be rebuilt) loads as loadMaxFile does, without a document: lm.DocumentError
// says why, and it cannot be saved. Both print a warning. Returns false with err set when the
// file cannot be read or parsed at all. Free with freeLoadedMax.
bool loadMaxDocument(const std::string &path, SLoadedMax &lm, std::string &err);

// What to say of a loaded file whose Scene version the library does not know
// (PIPELINE::MAX::CSceneClass::layoutVersionKnown): such a file is read all the same, as the versions
// it knows are, and a load of it fails only where it fails. Empty for a version the library knows.
// loadMaxFile and loadMaxDocument print it as a warning, before the scene is parsed (so that a file whose parse
// stops the tool has said why it may); a tool with a window shows it.
std::string unsupportedVersionWarning(const SLoadedMax &lm);
std::string unsupportedVersionWarning(uint16 version);

// Free what loadMaxFile or loadMaxDocument put in lm (not the struct itself) and clear it. Never
// for the results of loadMaxFileCached (the cache owns those).
void freeLoadedMax(SLoadedMax &lm);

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

// A number that changes each time a cached load is dropped (clearCache, dropCachedFile, dropChangedCachedFiles): what a
// caller keeps of the scenes of the cache, under the number it read, is stale once the number differs.
uint cacheGeneration();

// The option of the tools that read a scene at a time: --frame <n> reads it at frame n instead of the frame it was saved
// at (CScene::setGivenFrame). The help line every tool prints for it
extern const char *const FrameOptionHelp;

// The value of --frame: a whole number of frames, 0 or more, in decimal digits. False with why for anything else (a sign,
// a fraction, a letter, nothing, a number past 2147483647): a usage error
bool parseFrameOption(const std::string &text, uint32 &frame, std::string &why);

// The scene of file read at the frame of --frame: false, the error printed with the file and the reason, when the
// frame is no time of the file (CScene::setGivenFrame)
bool giveFrame(PIPELINE::MAX::CScene &scene, uint32 frame, const std::string &file);

} /* namespace PMAXLOAD */

#endif /* PIPELINE_MAX_EXPORT_COMMON_MAX_LOAD_H */

/* end of file */
