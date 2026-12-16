/**
 * \file max_load.cpp
 * \brief See max_load.h.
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

#include <nel/misc/types_nl.h>
#include "max_load.h"

#include <cstdio>
#include <map>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/config.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/full_registry.h"
#include "../pipeline_max/max_document.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace PMAXLOAD {

CSceneClassRegistry *sceneRegistry()
{
	return fullSceneClassRegistry();
}

std::string unsupportedVersionWarning(const SLoadedMax &lm)
{
	return lm.Scene ? unsupportedVersionWarning(lm.Scene->version()) : std::string();
}

std::string unsupportedVersionWarning(uint16 version)
{
	std::string why;
	if (CSceneClass::layoutVersionKnown(version, why)) return std::string();
	return NLMISC::toString("the Scene version 0x%04x is not supported: the library knows how the versions 0x200e and 0x2012 store a scene. The file is read "
	                        "as those are; what this version stores another way is read wrongly or not at all, and none of it was verified on a file of "
	                        "this version",
	    (uint32)version);
}

namespace {

void warnUnsupportedVersion(const std::string &path, uint16 version)
{
	const std::string warning = unsupportedVersionWarning(version);
	if (!warning.empty()) fprintf(stderr, "WARNING: %s: %s\n", path.c_str(), warning.c_str());
}

// The Scene version of a file from the head of its Scene stream (the id of the stream's container), before anything
// of it is parsed; false when the file has no such stream
bool sceneVersionOfFile(const std::string &path, uint16 &version)
{
	CStorageOleIn in;
	std::vector<uint8> b;
	if (!in.open(path) || !in.readStream("Scene", b) || b.size() < 2) return false;
	version = (uint16)(b[0] | ((uint16)b[1] << 8));
	return true;
}

} /* anonymous namespace */

bool loadMaxFile(const std::string &path, SLoadedMax &lm, bool loadConfig)
{
	CStorageOleIn in;
	if (!in.open(path))
	{
		fprintf(stderr, "WARNING: not an OLE compound file: %s\n", path.c_str());
		return false;
	}
	CDllDirectory *dll = new CDllDirectory();
	CClassDirectory3 *cd = new CClassDirectory3(dll);
	CScene *scene = new CScene(sceneRegistry(), dll, cd);
	bool ok = true;
	{ std::vector<uint8> b; if (in.readStream("DllDirectory", b)) { CStorageStream st(b); dll->serial(st); dll->parse(VersionUnknown); } else ok = false; }
	if (ok) { std::vector<uint8> b; if (in.readStream("ClassDirectory3", b)) { CStorageStream st(b); cd->serial(st); cd->parse(VersionUnknown); } else ok = false; }
	// the version is known once the stream is read, and said before the parse, which may stop on a file of another version
	if (ok)
	{
		std::vector<uint8> b;
		if (in.readStream("Scene", b))
		{
			CStorageStream st(b);
			scene->serial(st);
			warnUnsupportedVersion(path, scene->version());
			scene->parse(VersionUnknown);
		}
		else
			ok = false;
	}
	if (!ok)
	{
		fprintf(stderr, "WARNING: missing streams in %s\n", path.c_str());
		delete scene;
		delete cd;
		delete dll;
		return false;
	}
	CConfig *config = nullptr;
	{
		// The Config stream: the time the file was saved at, which every reader of the scene asks it for, and with
		// loadConfig the definitions of the scripted classes
		std::vector<uint8> b;
		const bool hasConfig = in.readStream("Config", b);
		if (hasConfig && loadConfig)
		{
			config = new CConfig();
			CStorageStream st(b);
			config->serial(st);
			config->parse(VersionUnknown);
			scene->readFileTime(*config);
		}
		else
		{
			scene->readFileTime(hasConfig ? &b : NULL);
		}
	}
	lm.Dll = dll;
	lm.Cd = cd;
	lm.Scene = scene;
	lm.Config = config;
	return true;
}

bool loadMaxDocument(const std::string &path, SLoadedMax &lm, std::string &err)
{
	// said before the document parses the scene (its load does both)
	uint16 version = 0;
	if (sceneVersionOfFile(path, version)) warnUnsupportedVersion(path, version);
	CMaxDocument *doc = new CMaxDocument(sceneRegistry());
	// A file another program was writing while it was read is read again, then refused: it is not
	// opened without its document for a reason that passes
	bool loaded = doc->load(path, err, false);
	for (int attempt = 0; attempt < 2 && !loaded && doc->loadInterrupted(); ++attempt)
		loaded = doc->load(path, err, false);
	if (!loaded && doc->loadInterrupted())
	{
		delete doc;
		return false;
	}
	if (!loaded)
	{
		delete doc;
		if (!loadMaxFile(path, lm)) return false;
		lm.DocumentError = err;
		fprintf(stderr, "WARNING: %s cannot be saved: %s\n", path.c_str(), err.c_str());
		return true;
	}
	lm.Dll = doc->dllDirectory();
	lm.Cd = doc->classDirectory();
	lm.Scene = doc->scene();
	lm.Config = nullptr;
	lm.Document = doc;
	std::string why;
	if (!doc->isWritable(why)) fprintf(stderr, "WARNING: %s cannot be saved: %s\n", path.c_str(), why.c_str());
	return true;
}

void freeLoadedMax(SLoadedMax &lm)
{
	if (lm.Document)
	{
		delete lm.Document;
	}
	else
	{
		delete lm.Config;
		delete lm.Scene;
		delete lm.Cd;
		delete lm.Dll;
	}
	lm = SLoadedMax();
}

static std::map<std::string, SLoadedMax> g_loadedScenes;
// One more each time a cached load is dropped
static uint g_cacheGeneration = 0;

// What the file looked like when it was read, to find out later whether it changed.
struct SFileStamp
{
	bool Exists;
	uint32 Size;
	uint32 Modified;
};
static std::map<std::string, SFileStamp> g_loadedStamps;

static SFileStamp fileStamp(const std::string &path)
{
	SFileStamp s;
	s.Exists = NLMISC::CFile::fileExists(path);
	s.Size = s.Exists ? NLMISC::CFile::getFileSize(path) : 0;
	s.Modified = s.Exists ? NLMISC::CFile::getFileModificationDate(path) : 0;
	return s;
}

SLoadedMax *loadMaxFileCached(const std::string &path)
{
	std::map<std::string, SLoadedMax>::iterator it = g_loadedScenes.find(path);
	if (it != g_loadedScenes.end()) return it->second.Scene ? &it->second : nullptr;
	g_loadedStamps[path] = fileStamp(path); // before the read: a write during the read shows as a change
	SLoadedMax &lm = g_loadedScenes[path]; // inserted empty: failure is cached too
	if (!loadMaxFile(path, lm)) return nullptr;
	return &lm;
}

bool isCachedFile(const std::string &path)
{
	return g_loadedScenes.find(path) != g_loadedScenes.end();
}

void cachedFiles(std::vector<std::string> &paths)
{
	paths.clear();
	for (std::map<std::string, SLoadedMax>::const_iterator it = g_loadedScenes.begin(); it != g_loadedScenes.end(); ++it)
		paths.push_back(it->first);
}

static void dropEntry(std::map<std::string, SLoadedMax>::iterator it)
{
	delete it->second.Scene;
	delete it->second.Cd;
	delete it->second.Dll;
	g_loadedStamps.erase(it->first);
	g_loadedScenes.erase(it);
	++g_cacheGeneration;
}

uint cacheGeneration()
{
	return g_cacheGeneration;
}

static bool samePath(const std::string &a, const std::string &b)
{
	std::string sa = NLMISC::CPath::standardizePath(a, false);
	std::string sb = NLMISC::CPath::standardizePath(b, false);
#ifdef NL_OS_WINDOWS
	return NLMISC::nlstricmp(sa, sb) == 0;
#else
	return sa == sb;
#endif
}

uint dropCachedFile(const std::string &path)
{
	uint dropped = 0;
	std::map<std::string, SLoadedMax>::iterator it = g_loadedScenes.begin();
	while (it != g_loadedScenes.end())
	{
		std::map<std::string, SLoadedMax>::iterator cur = it++;
		if (samePath(cur->first, path))
		{
			dropEntry(cur);
			++dropped;
		}
	}
	return dropped;
}

uint dropChangedCachedFiles()
{
	uint dropped = 0;
	std::map<std::string, SLoadedMax>::iterator it = g_loadedScenes.begin();
	while (it != g_loadedScenes.end())
	{
		std::map<std::string, SLoadedMax>::iterator cur = it++;
		SFileStamp now = fileStamp(cur->first);
		const SFileStamp &then = g_loadedStamps[cur->first];
		if (now.Exists != then.Exists || now.Size != then.Size || now.Modified != then.Modified)
		{
			dropEntry(cur);
			++dropped;
		}
	}
	return dropped;
}

void clearCache()
{
	while (!g_loadedScenes.empty())
		dropEntry(g_loadedScenes.begin());
}

const char *const FrameOptionHelp = "  --frame <n>  read the scene at frame n (a whole number, in the frames of the file) instead of the frame it was\n"
                                    "               saved at; --frame 0 reads it as a build that runs the export plugin from a script does\n";

bool parseFrameOption(const std::string &text, uint32 &frame, std::string &why)
{
	if (text.empty() || text.size() > 10 || text.find_first_not_of("0123456789") != std::string::npos)
	{
		why = "--frame takes a whole number of frames, 0 or more, not '" + text + "'";
		return false;
	}
	const sint64 value = NLMISC::atoiInt64(text.c_str());
	if (value > 0x7fffffff)
	{
		why = "--frame " + text + " is past the last frame a file holds";
		return false;
	}
	frame = (uint32)value;
	return true;
}

bool giveFrame(PIPELINE::MAX::CScene &scene, uint32 frame, const std::string &file)
{
	std::string why;
	if (scene.setGivenFrame(frame, why)) return true;
	fprintf(stderr, "ERROR: %s: --frame %u: %s\n", file.c_str(), frame, why.c_str());
	return false;
}

} /* namespace PMAXLOAD */

/* end of file */
