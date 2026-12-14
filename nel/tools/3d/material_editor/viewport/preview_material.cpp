/**
 * \file preview_material.cpp
 * \brief The NeL material of a parameter set as the view and the samples draw it: the exporter's
 * build, with every texture read from exactly the file the project's path rules name.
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

#include "viewport/preview_material.h"

#include "nel_material/material_build.h"
#include "nel_material/material_params.h"

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/string_common.h>

#include <nel/3d/material.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>

const uint32 CPreviewTextureFile::MaxSize;

namespace {

/// The share names of the editor's textures cannot meet those of the game's textures.
const char *s_SharePrefix = "nl_material_editor:";

/// The builder keeps the authored strings: the preview replaces the textures afterwards.
class CAuthoredNames : public NLMTL::ITextureResolver
{
public:
	std::string textureFileName(const std::string &authored) const NL_OVERRIDE { return authored; }
};

uint8 clampChannel(float value)
{
	sint v = (sint)(value * 255.f + 0.5f);
	NLMISC::clamp(v, 0, 255);
	return (uint8)v;
}

/// The user colour mask merged into the alpha of an uncompressed texture, as CTextureFile does.
void mergeUserColor(NLMISC::CBitmap &dest, const std::string &path)
{
	const std::string extension = NLMISC::CFile::getExtension(path);
	if (extension.empty())
		return;
	const std::string mask = path.substr(0, path.size() - extension.size() - 1) + "_usercolor." + extension;
	if (!NLMISC::CFile::fileExists(mask))
		return;
	NLMISC::CIFile file;
	if (!file.open(mask))
		return;
	NLMISC::CBitmap bitmap;
	bitmap.loadGrayscaleAsAlpha(true);
	if (!bitmap.loadUntrusted(file, CPreviewTextureFile::MaxSize))
	{
		nlwarning("Material editor: the user color mask '%s' cannot be read", mask.c_str());
		return;
	}
	if (dest.getWidth() != bitmap.getWidth() || dest.getHeight() != bitmap.getHeight() || !bitmap.convertToType(NLMISC::CBitmap::Alpha))
	{
		nlwarning("Material editor: the user color mask '%s' is not the size of its texture", mask.c_str());
		return;
	}
	const uint8 *userColor = &bitmap.getPixels()[0];
	NLMISC::CRGBA *color = (NLMISC::CRGBA *)&dest.getPixels()[0];
	const uint count = dest.getWidth() * dest.getHeight();
	for (uint pixel = 0; pixel < count; ++pixel)
	{
		if (userColor[pixel] != 0)
			continue;
		// the arithmetic of CTextureFile::buildBitmapFromFile
		const float rt = (float)color[pixel].R / 255.f;
		const float gt = (float)color[pixel].G / 255.f;
		const float bt = (float)color[pixel].B / 255.f;
		const float lt = rt * 0.3f + gt * 0.56f + bt * 0.14f;
		const float at = (float)userColor[pixel] / 255.f;
		const float atm = 1.f - lt * (1.f - at);
		float rtm = 0.f, gtm = 0.f, btm = 0.f;
		if (atm > 0.f)
		{
			rtm = rt * at / atm;
			gtm = gt * at / atm;
			btm = bt * at / atm;
		}
		color[pixel].R = clampChannel(rtm);
		color[pixel].G = clampChannel(gtm);
		color[pixel].B = clampChannel(btm);
		color[pixel].A = clampChannel(atm);
	}
}

std::string lowerPath(const std::string &path)
{
	return NLMISC::toLowerAscii(NLMISC::CPath::standardizePath(path, false));
}

/// The texture of a build with its file replaced; returns the texture to use (may be the same).
NL3D::ITexture *previewTexture(NL3D::ITexture *texture, const IPreviewTextureResolver &resolver, std::vector<std::string> *problems)
{
	if (!texture)
		return nullptr;
	if (NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(texture))
	{
		for (uint face = 0; face < 6; ++face)
		{
			NL3D::ITexture *faceTexture = cube->getTexture((NL3D::CTextureCube::TFace)face);
			if (faceTexture)
				cube->setTexture((NL3D::CTextureCube::TFace)face, previewTexture(faceTexture, resolver, problems));
		}
		return cube;
	}
	if (NL3D::CTextureMultiFile *multi = dynamic_cast<NL3D::CTextureMultiFile *>(texture))
	{
		std::vector<std::string> paths(multi->getNumFileName());
		std::vector<bool> unresolved(paths.size(), false);
		for (uint i = 0; i < paths.size(); ++i)
		{
			const std::string &authored = multi->getFileName(i);
			if (authored.empty())
				continue;
			std::string message;
			if (!resolver.resolvePreviewTexture(authored, paths[i], message))
			{
				paths[i].clear();
				unresolved[i] = true;
				if (problems)
					problems->push_back(message);
			}
		}
		CPreviewMultiTexture *result = new CPreviewMultiTexture();
		(NL3D::ITexture &)*result = (NL3D::ITexture &)*multi;
		result->setEntries(paths, unresolved);
		return result;
	}
	if (NL3D::CTextureFile *file = dynamic_cast<NL3D::CTextureFile *>(texture))
	{
		std::string path, message;
		NL3D::ITexture *result;
		if (!file->getFileName().empty() && resolver.resolvePreviewTexture(file->getFileName(), path, message))
		{
			result = new CPreviewTextureFile(path);
		}
		else
		{
			if (problems)
				problems->push_back(file->getFileName().empty() ? std::string("A texture slot names no file.") : message);
			result = new CPlaceholderTexture();
		}
		(NL3D::ITexture &)*result = (NL3D::ITexture &)*file;
		return result;
	}
	return texture;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// CPreviewTextureFile

CPreviewTextureFile::CPreviewTextureFile()
{
}

CPreviewTextureFile::CPreviewTextureFile(const std::string &path)
    : m_Path(path)
{
}

void CPreviewTextureFile::setPath(const std::string &path)
{
	m_Path = path;
	touch();
}

bool CPreviewTextureFile::loadFile(NLMISC::CBitmap &dest, const std::string &path, std::string &error)
{
	NLMISC::CIFile file;
	if (path.empty() || !NLMISC::CFile::fileExists(path) || !file.open(path))
	{
		error = NLMISC::toString("The texture '%s' cannot be opened.", path.c_str());
		CPlaceholderTexture::makePicture(dest);
		return false;
	}
	if (!dest.loadUntrusted(file, MaxSize))
	{
		error = NLMISC::toString("The texture '%s' is not a picture NeL reads, or it is larger than %u pixels a side.", path.c_str(), MaxSize);
		CPlaceholderTexture::makePicture(dest);
		return false;
	}
	if (dest.getPixelFormat() == NLMISC::CBitmap::RGBA)
		mergeUserColor(dest, path);
	return true;
}

void CPreviewTextureFile::doGenerate(bool async)
{
	(void)async;
	std::string error;
	if (!loadFile(*this, m_Path, error))
		nlwarning("Material editor: %s", error.c_str());
}

std::string CPreviewTextureFile::getShareName() const
{
	return s_SharePrefix + std::string("file:") + lowerPath(m_Path);
}

void CPreviewTextureFile::serial(NLMISC::IStream &f)
{
	// the prototype of a particle system the view draws holds it (registerPreviewTextures): in memory only
	f.serialVersion(0);
	ITexture::serial(f);
	f.serial(m_Path);
	if (f.isReading())
		touch();
}

// ---------------------------------------------------------------------------------------------
// CPreviewMultiTexture

CPreviewMultiTexture::CPreviewMultiTexture()
    : m_Selected(0)
{
}

void CPreviewMultiTexture::setEntries(const std::vector<std::string> &paths, const std::vector<bool> &unresolved)
{
	m_Paths = paths;
	m_Unresolved = unresolved;
	m_Unresolved.resize(m_Paths.size(), false);
	touch();
}

sint CPreviewMultiTexture::entryOf(uint set) const
{
	// CTextureMultiFile::getTexIndex: past the end the first set, an empty set the first one
	if (m_Paths.empty())
		return -2;
	uint used = set >= m_Paths.size() ? 0 : set;
	if (m_Paths[used].empty() && !m_Unresolved[used])
	{
		if (used == 0)
			return -2;
		used = 0;
	}
	if (m_Unresolved[used])
		return -1;
	if (m_Paths[used].empty())
		return -2;
	return (sint)used;
}

void CPreviewMultiTexture::selectTexture(uint index)
{
	if (index != m_Selected)
	{
		m_Selected = index;
		touch();
	}
}

NL3D::ITexture *CPreviewMultiTexture::buildNonSelectableVersion(uint index)
{
	const sint entry = entryOf(index);
	NL3D::ITexture *result;
	if (entry >= 0)
		result = new CPreviewTextureFile(m_Paths[entry]);
	else
		result = new CPlaceholderTexture();
	(NL3D::ITexture &)*result = (NL3D::ITexture &)*this;
	return result;
}

void CPreviewMultiTexture::doGenerate(bool async)
{
	(void)async;
	const sint entry = entryOf(m_Selected);
	if (entry == -2)
	{
		makeDummy();
		return;
	}
	if (entry == -1)
	{
		CPlaceholderTexture::makePicture(*this);
		return;
	}
	std::string error;
	if (!CPreviewTextureFile::loadFile(*this, m_Paths[entry], error))
		nlwarning("Material editor: %s", error.c_str());
}

std::string CPreviewMultiTexture::getShareName() const
{
	const sint entry = entryOf(m_Selected);
	if (entry == -2)
		return s_SharePrefix + std::string("dummy");
	if (entry == -1)
		return s_SharePrefix + std::string("placeholder");
	return s_SharePrefix + std::string("file:") + lowerPath(m_Paths[entry]);
}

void CPreviewMultiTexture::serial(NLMISC::IStream &f)
{
	(void)f;
	nlstop;
}

// ---------------------------------------------------------------------------------------------
// CPlaceholderTexture

const NLMISC::CRGBA CPlaceholderTexture::Light(230, 0, 200);
const NLMISC::CRGBA CPlaceholderTexture::Dark(40, 40, 40);

CPlaceholderTexture::CPlaceholderTexture()
{
	setFilterMode(NL3D::ITexture::Nearest, NL3D::ITexture::NearestMipMapOff);
}

void CPlaceholderTexture::makePicture(NLMISC::CBitmap &dest)
{
	const uint side = 16;
	const uint check = 4;
	dest.resize(side, side, NLMISC::CBitmap::RGBA);
	NLMISC::CRGBA *pixels = (NLMISC::CRGBA *)&dest.getPixels()[0];
	for (uint y = 0; y < side; ++y)
	{
		for (uint x = 0; x < side; ++x)
			pixels[y * side + x] = (((x / check) + (y / check)) & 1) ? Dark : Light;
	}
}

void CPlaceholderTexture::doGenerate(bool async)
{
	(void)async;
	makePicture(*this);
}

std::string CPlaceholderTexture::getShareName() const
{
	return s_SharePrefix + std::string("placeholder");
}

void CPlaceholderTexture::serial(NLMISC::IStream &f)
{
	// as CPreviewTextureFile
	f.serialVersion(0);
	ITexture::serial(f);
	if (f.isReading())
		touch();
}

void registerPreviewTextures()
{
	static bool s_Registered = false;
	if (s_Registered)
		return;
	NLMISC_REGISTER_CLASS(CPreviewTextureFile);
	NLMISC_REGISTER_CLASS(CPlaceholderTexture);
	s_Registered = true;
}

// ---------------------------------------------------------------------------------------------

bool buildPreviewMaterial(const NLMTL::CMaterialParams &params, const IPreviewTextureResolver &resolver, NL3D::CMaterial &material,
    NLMTL::SMaterialInfo *info, std::vector<std::string> &errors, std::vector<std::string> *problems, bool exportLighting)
{
	const CAuthoredNames names;
	NLMTL::CBuildOptions options;
	// without the lightmap preview the view has no lightmaps: a lightmapped material shows its diffuse
	// texture with the normal shader
	options.ExportLighting = exportLighting;
	options.CheckValues = true;
	NLMTL::SMaterialInfo localInfo;
	NLMTL::CBuildReport report;
	if (!NLMTL::buildMaterial(params, names, options, material, info ? *info : localInfo, &report))
	{
		errors = report.Errors;
		return false;
	}
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
	{
		NL3D::ITexture *texture = material.getTexture((uint8)stage);
		if (!texture)
			continue;
		NL3D::ITexture *replaced = previewTexture(texture, resolver, problems);
		if (replaced != texture)
			material.setTexture((uint8)stage, replaced);
	}
	return true;
}

void buildErrorMaterial(NL3D::CMaterial &material)
{
	material.initUnlit();
	material.setColor(NLMISC::CRGBA::White);
	material.setDoubleSided(true);
	material.setTexture(0, new CPlaceholderTexture());
}
