/**
 * \file backend.cpp
 * \brief See backend.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "backend.h"

#include <QFileInfo>

#include <algorithm>
#include <string>
#include <vector>

#include "document.h"
#include "sidecar.h"

#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>

#include <set>

#ifdef NL_MTLED_WITH_MAX
#include "backend_max.h"
#endif
#ifdef NL_MTLED_WITH_ASSIMP
#include "backend_assimp.h"
#endif

namespace NLMTLDOC {

namespace {

/// The file of a texture name: what the document's materials lead to, else in the folders; empty when
/// none has it.
std::string findTextureFile(const std::string &name, const std::map<std::string, std::string> &known, const std::vector<std::string> &folders)
{
	if (name.empty() || NLMISC::CFile::fileExists(name))
		return std::string();
	const std::string file = NLMISC::CFile::getFilename(name);
	std::map<std::string, std::string>::const_iterator found = known.find(NLMISC::toLowerAscii(file));
	if (found != known.end())
		return found->second;
	const std::string stem = NLMISC::CFile::getFilenameWithoutExtension(file);
	const char *extensions[] = { "png", "tga", "dds", "jpg" };
	for (const std::string &folder : folders)
	{
		const std::string base = NLMISC::CPath::standardizePath(folder, true);
		if (NLMISC::CFile::fileExists(base + file))
			return base + file;
		for (const char *extension : extensions)
		{
			if (NLMISC::CFile::fileExists(base + stem + "." + extension))
				return base + stem + "." + extension;
		}
	}
	return std::string();
}

void resolveMaterialTextures(NL3D::CMaterial &material, const std::map<std::string, std::string> &known, const std::vector<std::string> &folders,
    std::set<std::string> &missing)
{
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
	{
		NL3D::ITexture *texture = material.getTexture((uint8)stage);
		if (NL3D::CTextureFile *file = dynamic_cast<NL3D::CTextureFile *>(texture))
		{
			if (file->getFileName().empty() || NLMISC::CFile::fileExists(file->getFileName()))
				continue;
			const std::string found = findTextureFile(file->getFileName(), known, folders);
			if (found.empty())
				missing.insert(file->getFileName());
			else
				file->setFileName(found);
		}
		else if (NL3D::CTextureMultiFile *multi = dynamic_cast<NL3D::CTextureMultiFile *>(texture))
		{
			for (uint i = 0; i < multi->getNumFileName(); ++i)
			{
				const std::string name = multi->getFileName(i);
				if (name.empty() || NLMISC::CFile::fileExists(name))
					continue;
				const std::string found = findTextureFile(name, known, folders);
				if (found.empty())
					missing.insert(name);
				else
					multi->setFileName(i, found.c_str());
			}
		}
	}
}

#ifdef NL_MTLED_WITH_ASSIMP
const std::vector<std::string> &assimpExtensions()
{
	static std::vector<std::string> s_Extensions;
	static bool s_Read = false;
	if (!s_Read)
	{
		getImportExtensions(s_Extensions);
		s_Read = true;
	}
	return s_Extensions;
}
#endif

} // namespace

bool modelFileKind(const QString &path, TDocumentKind &kind)
{
	const QString suffix = QFileInfo(path).suffix().toLower();
	if (suffix == "max")
	{
		kind = DocumentMax;
		return true;
	}
	if (isSidecarFileName(toUtf8(path)))
		return false;
#ifdef NL_MTLED_WITH_ASSIMP
	const std::vector<std::string> &extensions = assimpExtensions();
	if (std::find(extensions.begin(), extensions.end(), toUtf8(suffix)) != extensions.end())
	{
		kind = DocumentAssimp;
		return true;
	}
#endif
	return false;
}

void resolveLightmapSceneTextures(NL3D::CLightmapScene &scene, const std::map<std::string, std::string> &known, const std::vector<std::string> &folders,
    std::vector<std::string> &missing)
{
	std::set<std::string> notFound;
	for (NL3D::CLightmapSceneMesh &occluder : scene.Occluders)
	{
		for (NL3D::CMaterial &material : occluder.BaseBuild.Materials)
			resolveMaterialTextures(material, known, folders, notFound);
	}
	for (NL3D::CLightmapReceiver &receiver : scene.Receivers)
	{
		for (NL3D::CMaterial &material : receiver.BaseBuild.Materials)
			resolveMaterialTextures(material, known, folders, notFound);
	}
	missing.assign(notFound.begin(), notFound.end());
}

void documentTextureFiles(const CDocument &document, std::map<std::string, std::string> &known)
{
	const std::vector<TNodeId> ids = document.nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *node = document.node(ids[i]);
		if (!node)
			continue;
		std::vector<std::string> strings;
		for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
		{
			const NLMTL::CTextureSlot &slot = node->params().Slots[s];
			strings.push_back(slot.File);
			for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
				strings.push_back(slot.MultiFiles[k]);
		}
		for (const std::string &authored : strings)
		{
			if (authored.empty())
				continue;
			const NLPIPELINE::CAssetPathResult result = document.resolveTexture(authored);
			if (!result.ok())
				continue;
			// as the build names it (the bare name of the string), and as the file is named
			known[NLMISC::toLowerAscii(NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(authored, false)))] = result.Path;
			known[NLMISC::toLowerAscii(NLMISC::CFile::getFilename(result.Path))] = result.Path;
		}
	}
}

std::unique_ptr<IBackend> createBackend(const QString &path, QString *error)
{
	TDocumentKind kind;
	if (!modelFileKind(path, kind))
	{
		if (error)
			*error = QString("'%1' is not a model file: the editor opens .max files and the formats assimp reads.").arg(path);
		return std::unique_ptr<IBackend>();
	}
	if (kind == DocumentMax)
	{
#ifdef NL_MTLED_WITH_MAX
		return std::unique_ptr<IBackend>(new CMaxBackend());
#else
		if (error)
			*error = "This build of the editor reads no .max files (the .max library was not built).";
		return std::unique_ptr<IBackend>();
#endif
	}
#ifdef NL_MTLED_WITH_ASSIMP
	return std::unique_ptr<IBackend>(new CAssimpBackend());
#else
	if (error)
		*error = "This build of the editor has no assimp importer.";
	return std::unique_ptr<IBackend>();
#endif
}

} /* namespace NLMTLDOC */

/* end of file */
