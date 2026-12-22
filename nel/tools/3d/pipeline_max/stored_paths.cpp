/**
 * \file stored_paths.cpp
 * \brief See stored_paths.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 */

/*
 * Copyright (C) 2026 by authors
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
#include "stored_paths.h"

// STL includes
#include <set>

// NeL includes
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

// Project includes
#include "config.h"
#include "scene.h"
#include "scene_referrers.h"
#include "stored_text.h"
#include "builtin/bitmap_tex.h"
#include "builtin/derived_object.h"
#include "builtin/nel_multi_bitmap.h"
#include "builtin/nel_objects.h"
#include "builtin/node_impl.h"
#include "builtin/param_block_2.h"
#include "builtin/storage/app_data.h"

using namespace PIPELINE::MAX::BUILTIN;

namespace PIPELINE {
namespace MAX {

namespace {

/// The names of the nodes that show an object, themselves or through the modifiers on it
void nodesOf(const CReferrerIndex &uses, const CSceneClass *object, std::set<const CSceneClass *> &seen, std::vector<std::string> &names)
{
	const std::vector<SReferrer> &referrers = uses.referrers(object);
	for (size_t i = 0; i < referrers.size(); ++i)
	{
		const CSceneClass *owner = referrers[i].Owner;
		const bool node = dynamic_cast<const CNodeImpl *>(owner) != NULL;
		if ((!node && !dynamic_cast<const CDerivedObject *>(owner)) || !seen.insert(owner).second) continue;
		if (node)
			names.push_back(ucstring(static_cast<const CNodeImpl *>(owner)->userName()).toUtf8());
		else
			nodesOf(uses, owner, seen, names);
	}
}

/// The entry in which a particle system object repeats its file, when it has one that holds the same text
STORAGE::CAppData *repeatedFile(const CNelParticleSystem *system, const std::string &path)
{
	STORAGE::CAppData *data = system->existingAppData();
	std::string text;
	return data && data->getScriptText(CNelParticleSystem::InstanceShapeEntry, text) && text == path ? data : NULL;
}

/// The textures of a flare
const uint s_FlareTextures = CNelFlare::ParamFlareUsed0 - CNelFlare::ParamTexFileName0;

} /* anonymous namespace */

const char *storedPathKindName(SStoredPath::TKind kind)
{
	switch (kind)
	{
	case SStoredPath::ParticleSystem: return "particle system";
	case SStoredPath::MeshInterface: return "mesh interface";
	case SStoredPath::Bitmap: return "bitmap";
	case SStoredPath::MultiBitmap: return "multi bitmap";
	case SStoredPath::Flare: return "flare";
	}
	return "";
}

void storedPaths(CScene *scene, std::vector<SStoredPath> &paths)
{
	paths.clear();
	CSceneClassContainer *container = scene->container();
	const CReferrerIndex uses(container);
	const uint32 count = container->storageObjectCount();
	for (uint32 i = 0; i < count; ++i)
	{
		CSceneClass *object = container->getByStorageIndex(i);
		SStoredPath stored;
		stored.Object = object;
		stored.Index = i;
		if (const CNelParticleSystem *system = dynamic_cast<const CNelParticleSystem *>(object))
		{
			stored.Kind = SStoredPath::ParticleSystem;
			if (!system->fileName(stored.Path) || stored.Path.empty()) continue;
			std::set<const CSceneClass *> seen;
			nodesOf(uses, object, seen, stored.Nodes);
		}
		else if (const CNodeImpl *node = dynamic_cast<const CNodeImpl *>(object))
		{
			stored.Kind = SStoredPath::MeshInterface;
			STORAGE::CAppData *data = node->existingAppData();
			if (!data || !data->getScriptText(MeshInterfaceFileEntry, stored.Path) || stored.Path.empty()) continue;
			stored.Nodes.push_back(ucstring(node->userName()).toUtf8());
		}
		else
			continue;
		paths.push_back(stored);
	}
}

void storedTextures(CScene *scene, std::vector<SStoredPath> &paths)
{
	paths.clear();
	CSceneClassContainer *container = scene->container();
	const uint32 count = container->storageObjectCount();
	for (uint32 i = 0; i < count; ++i)
	{
		SStoredPath stored;
		stored.Object = container->getByStorageIndex(i);
		stored.Index = i;
		std::string why;
		if (const CBitmapTex *bitmap = dynamic_cast<const CBitmapTex *>(stored.Object))
		{
			stored.Kind = SStoredPath::Bitmap;
			if (bitmap->path(stored.Path, why) && !stored.Path.empty()) paths.push_back(stored);
		}
		else if (const CNelMultiBitmap *names = dynamic_cast<const CNelMultiBitmap *>(stored.Object))
		{
			stored.Kind = SStoredPath::MultiBitmap;
			for (stored.Slot = 0; stored.Slot < CNelMultiBitmap::NumFileNames; ++stored.Slot)
				if (names->fileName(stored.Slot, stored.Path) && !stored.Path.empty()) paths.push_back(stored);
		}
		else if (const CNelFlare *flare = dynamic_cast<const CNelFlare *>(stored.Object))
		{
			stored.Kind = SStoredPath::Flare;
			const CParamBlock2 *pb2 = flare->paramBlock();
			for (stored.Slot = 0; pb2 && stored.Slot < s_FlareTextures; ++stored.Slot)
				if (pb2->getText((uint16)(CNelFlare::ParamTexFileName0 + stored.Slot), stored.Path) && !stored.Path.empty()) paths.push_back(stored);
		}
	}
}

bool canSetStoredPath(const SStoredPath &stored, const std::string &path, std::string &why, const CConfig *config)
{
	uint replaced = 0;
	utf8ToStoredText(path, &replaced);
	if (path.empty())
	{
		why = "the path is empty";
		return false;
	}
	if (replaced || path.find('\0') != std::string::npos)
	{
		why = "the path '" + path + "' has characters the file cannot hold: it stores the text in Windows-1252";
		return false;
	}
	if (stored.Kind == SStoredPath::ParticleSystem)
	{
		const CNelParticleSystem *system = dynamic_cast<const CNelParticleSystem *>(stored.Object);
		if (system) return system->canSetFileName(why);
		why = "the object is no particle system";
		return false;
	}
	if (stored.Kind == SStoredPath::Bitmap)
	{
		const CBitmapTex *bitmap = dynamic_cast<const CBitmapTex *>(stored.Object);
		if (bitmap) return bitmap->canSetPath(path, why);
		why = "the object is no bitmap";
		return false;
	}
	if (stored.Kind == SStoredPath::MultiBitmap)
	{
		const CNelMultiBitmap *names = dynamic_cast<const CNelMultiBitmap *>(stored.Object);
		SScriptClassDef definition;
		if (names && config)
			return CNelMultiBitmap::definition(*config, definition, why) && names->canSetFileName(definition, stored.Slot, path, why)
			    && names->fileNamesBlock()->canWrite((uint16)stored.Slot, why);
		why = names ? "the definition of the NeL Multi Bitmap script is not read (the Config stream of the file)" : "the object is no NeL Multi Bitmap";
		return false;
	}
	if (stored.Kind == SStoredPath::Flare)
	{
		const CNelFlare *flare = dynamic_cast<const CNelFlare *>(stored.Object);
		if (flare && flare->paramBlock() && stored.Slot < s_FlareTextures)
			return flare->paramBlock()->canWrite((uint16)(CNelFlare::ParamTexFileName0 + stored.Slot), why);
		why = "the object is no flare with that texture";
		return false;
	}
	const CNodeImpl *node = dynamic_cast<const CNodeImpl *>(stored.Object);
	STORAGE::CAppData *data = node ? node->existingAppData() : NULL;
	if (data) return data->scriptStringWritable(MeshInterfaceFileEntry, why);
	why = "the object is no node with an interface file";
	return false;
}

bool setStoredPath(SStoredPath &stored, const std::string &path, std::string &why, const CConfig *config)
{
	if (!canSetStoredPath(stored, path, why, config)) return false;
	if (stored.Kind == SStoredPath::Bitmap)
	{
		if (!static_cast<CBitmapTex *>(stored.Object)->setPath(path, why)) return false;
	}
	else if (stored.Kind == SStoredPath::MultiBitmap)
	{
		SScriptClassDef definition;
		if (!CNelMultiBitmap::definition(*config, definition, why) || !static_cast<CNelMultiBitmap *>(stored.Object)->setFileName(definition, stored.Slot, path, why))
			return false;
	}
	else if (stored.Kind == SStoredPath::Flare)
	{
		if (!static_cast<CNelFlare *>(stored.Object)->paramBlock()->setString((uint16)(CNelFlare::ParamTexFileName0 + stored.Slot), path, why)) return false;
	}
	else if (stored.Kind == SStoredPath::ParticleSystem)
	{
		CNelParticleSystem *system = static_cast<CNelParticleSystem *>(stored.Object);
		STORAGE::CAppData *repeated = repeatedFile(system, stored.Path);
		if (!system->paramBlock()->setString(CNelParticleSystem::ParamFileName, path, why)) return false;
		if (repeated && !repeated->setScriptText(CNelParticleSystem::InstanceShapeEntry, path))
		{
			why = "the script entry in which the particle system repeats its file was not written";
			return false;
		}
	}
	else if (!static_cast<CNodeImpl *>(stored.Object)->existingAppData()->setScriptText(MeshInterfaceFileEntry, path))
	{
		why = "the script entry of the interface file was not written";
		return false;
	}
	stored.Path = path;
	return true;
}

bool isDatabaseSharePath(const std::string &path, std::string &rest)
{
	static const char share[] = "amiga/3d/database/";
	const std::string::size_type size = sizeof(share) - 1;
	std::string::size_type first = 0;
	while (first < path.size() && first < 2 && (path[first] == '\\' || path[first] == '/')) ++first;
	std::string head = NLMISC::toLowerAscii(path.substr(first, size));
	for (std::string::size_type i = 0; i < head.size(); ++i)
		if (head[i] == '\\') head[i] = '/';
	if (head != share || path.size() == first + size) return false;
	rest = path.substr(first + size);
	return true;
}

std::string graphicsFolderPath(const std::string &rest)
{
	return "R:\\graphics\\" + rest;
}

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
