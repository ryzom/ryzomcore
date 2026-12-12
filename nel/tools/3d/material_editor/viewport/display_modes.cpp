/**
 * \file display_modes.cpp
 * \brief See display_modes.h.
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

#include "viewport/display_modes.h"
#include "viewport/preview_material.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/stream.h>

#include <nel/3d/material.h>
#include <nel/3d/texture_mem.h>

#include <algorithm>
#include <cstring>

// the lighter tone of the cells of trame.png at its corners (a fit of its 64 cells: within 5 of every one)
const NLMISC::CRGBA CCheckerTexture::LightCorners[4] = { NLMISC::CRGBA(236, 171, 123), NLMISC::CRGBA(237, 125, 208), NLMISC::CRGBA(24, 91, 128), NLMISC::CRGBA(25, 126, 44) };
const NLMISC::CRGBA CCheckerTexture::DarkCorners[4] = { NLMISC::CRGBA(200, 106, 36), NLMISC::CRGBA(200, 39, 157), NLMISC::CRGBA(15, 61, 88), NLMISC::CRGBA(15, 86, 29) };
const uint32 CCheckerTexture::CellTexels = 64;
const uint64 CTextureModes::AlphaBudgetTexels = 32ull * 1024 * 1024;

namespace {

/// Whether a texel takes the darker tone of its cell, from its place alone: half of them do.
bool darkerTexel(uint32 x, uint32 y)
{
	uint32 h = x * 374761393u + y * 668265263u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h ^= h >> 16;
	return (h & 0x8000) != 0;
}

/// The darker tone of a channel of the trame's noise from its lighter one (0 to 255): as the trame has them, the lighter
/// is 1.77 times the darker in the dark half of the range and a third of the way from it to white in the light half.
float darkerTone(float lighter)
{
	return std::max(0.f, std::max(lighter / 1.77f, 255.f - (255.f - lighter) / 0.7f));
}

uint8 channel(float value)
{
	return (uint8)std::min(255.f, std::max(0.f, value + 0.5f));
}

/// The alpha of the first level of a picture, a byte a texel; false when it is opaque (no alpha channel, as a luminance
/// picture, or 255 everywhere) or of a kind with no alpha to read.
bool alphaOf(NLMISC::CBitmap &picture, std::vector<uint8> &alpha)
{
	const uint32 count = picture.getWidth() * picture.getHeight();
	alpha.clear();
	if (count == 0)
		return false;
	// the first level alone is read: a compressed picture is decompressed without its other levels
	if (picture.getMipMapCount() > 1)
		picture.releaseMipMaps();
	switch (picture.getPixelFormat())
	{
	case NLMISC::CBitmap::Luminance:
		// drawn opaque
		return false;
	case NLMISC::CBitmap::Alpha:
		alpha.assign(&picture.getPixels(0)[0], &picture.getPixels(0)[0] + count);
		break;
	case NLMISC::CBitmap::AlphaLuminance:
		alpha.resize(count);
		for (uint32 i = 0; i < count; ++i)
			alpha[i] = picture.getPixels(0)[i * 2 + 1];
		break;
	default:
		// RGBA, and the compressed kinds through it
		if (picture.getPixelFormat() != NLMISC::CBitmap::RGBA && !picture.convertToType(NLMISC::CBitmap::RGBA))
			return false;
		alpha.resize(count);
		for (uint32 i = 0; i < count; ++i)
			alpha[i] = picture.getPixels(0)[i * 4 + 3];
		break;
	}
	return std::any_of(alpha.begin(), alpha.end(), [](uint8 a) { return a != 255; });
}

/// Whether an argument of a stage reads an alpha: of its texture (only at the stage of the texture itself) or of what the
/// stages before it made.
bool argumentReadsAlpha(uint source, uint operand, bool ownStage)
{
	const bool alpha = operand == NL3D::CMaterial::SrcAlpha || operand == NL3D::CMaterial::InvSrcAlpha;
	return alpha && (source == NL3D::CMaterial::Previous || (ownStage && source == NL3D::CMaterial::Texture));
}

} // namespace

// ---------------------------------------------------------------------------------------------
// CStandInTexture

CStandInTexture::CStandInTexture(uint32 width, uint32 height, const TAlpha &alpha, const std::string &source)
    : m_Width(std::max<uint32>(width, 1))
    , m_Height(std::max<uint32>(height, 1))
    , m_Alpha(alpha && alpha->size() == (size_t)std::max<uint32>(width, 1) * std::max<uint32>(height, 1) ? alpha : TAlpha())
    , m_Source(m_Alpha ? source : std::string())
{
}

void CStandInTexture::doGenerate(bool async)
{
	(void)async;
	makeColours(*this);
	if (!m_Alpha)
		return;
	NLMISC::CRGBA *pixels = (NLMISC::CRGBA *)&getPixels()[0];
	const std::vector<uint8> &alpha = *m_Alpha;
	for (size_t i = 0; i < alpha.size(); ++i)
		pixels[i].A = alpha[i];
}

std::string CStandInTexture::getShareName() const
{
	// an opaque stand-in by its size; one with an alpha by the texture whose alpha it has
	std::string name = NLMISC::toString("nl_material_editor:%s:%ux%u", kind(), m_Width, m_Height);
	if (m_Alpha)
		name += ":alpha:" + m_Source;
	return name;
}

void CStandInTexture::serial(NLMISC::IStream &f)
{
	(void)f;
	// the editor's textures live in memory only
	nlstop;
}

// ---------------------------------------------------------------------------------------------
// CCheckerTexture

CCheckerTexture::CCheckerTexture()
    : CStandInTexture(CellTexels, CellTexels, TAlpha(), std::string())
{
}

CCheckerTexture::CCheckerTexture(uint32 width, uint32 height, const TAlpha &alpha, const std::string &source)
    : CStandInTexture(width, height, alpha, source)
{
}

NLMISC::CRGBA CCheckerTexture::texel(uint32 x, uint32 y, uint32 width, uint32 height)
{
	// the gradient of the corners of the cell's kind at the centre of the texel
	const float u = width > 1 ? ((float)x + 0.5f) / (float)width : 0.5f;
	const float v = height > 1 ? ((float)y + 0.5f) / (float)height : 0.5f;
	const float weights[4] = { (1.f - u) * (1.f - v), u * (1.f - v), (1.f - u) * v, u * v };
	const NLMISC::CRGBA *corners = lightCell(x, y) ? LightCorners : DarkCorners;
	float rgb[3] = { 0.f, 0.f, 0.f };
	for (int c = 0; c < 4; ++c)
	{
		rgb[0] += weights[c] * corners[c].R;
		rgb[1] += weights[c] * corners[c].G;
		rgb[2] += weights[c] * corners[c].B;
	}
	// the noise of the trame: every texel in one of two tones of its cell, the lighter or the darker
	if (darkerTexel(x, y))
	{
		for (int c = 0; c < 3; ++c)
			rgb[c] = darkerTone(rgb[c]);
	}
	return NLMISC::CRGBA(channel(rgb[0]), channel(rgb[1]), channel(rgb[2]), 255);
}

void CCheckerTexture::makePicture(NLMISC::CBitmap &dest, uint32 width, uint32 height)
{
	width = std::max<uint32>(width, 1);
	height = std::max<uint32>(height, 1);
	dest.resize(width, height, NLMISC::CBitmap::RGBA);
	NLMISC::CRGBA *pixels = (NLMISC::CRGBA *)&dest.getPixels()[0];
	for (uint32 y = 0; y < height; ++y)
	{
		for (uint32 x = 0; x < width; ++x)
			pixels[(size_t)y * width + x] = texel(x, y, width, height);
	}
}

// ---------------------------------------------------------------------------------------------
// CWhiteTexture

CWhiteTexture::CWhiteTexture()
    : CStandInTexture(1, 1, TAlpha(), std::string())
{
}

CWhiteTexture::CWhiteTexture(uint32 width, uint32 height, const TAlpha &alpha, const std::string &source)
    : CStandInTexture(alpha ? width : 1, alpha ? height : 1, alpha, source)
{
}

void CWhiteTexture::makeColours(NLMISC::CBitmap &dest) const
{
	dest.resize(standInWidth(), standInHeight(), NLMISC::CBitmap::RGBA);
	std::memset(&dest.getPixels()[0], 255, dest.getPixels().size());
}

// ---------------------------------------------------------------------------------------------
// CTileStandInTexture

CTileStandInTexture::CTileStandInTexture()
    : m_Kind(White)
    , m_Width(1)
    , m_Height(1)
{
}

CTileStandInTexture::CTileStandInTexture(TKind kind, uint32 width, uint32 height, const std::string &fileName)
    : m_Kind(kind)
    , m_Width(kind == Checker ? std::max<uint32>(width, 1) : 1)
    , m_Height(kind == Checker ? std::max<uint32>(height, 1) : 1)
    , m_ShareName(NLMISC::toLowerAscii(fileName))
{
	// as CLandscape::findTileTexture makes the texture of a tile's file: the format is part of the driver's share name
	setUploadFormat(NL3D::ITexture::DXTC5);
}

void CTileStandInTexture::doGenerate(bool async)
{
	(void)async;
	if (m_Kind == Checker)
	{
		CCheckerTexture::makePicture(*this, m_Width, m_Height);
		return;
	}
	resize(1, 1, NLMISC::CBitmap::RGBA);
	const uint8 value = m_Kind == White ? 255 : 0;
	NLMISC::CRGBA *pixel = (NLMISC::CRGBA *)&getPixels()[0];
	*pixel = NLMISC::CRGBA(value, value, value, 255);
}

void CTileStandInTexture::serial(NLMISC::IStream &f)
{
	(void)f;
	// the editor's textures live in memory only
	nlstop;
}

// ---------------------------------------------------------------------------------------------
// CTextureModes

CTextureModes::CTextureModes(uint64 alphaBudgetTexels)
    : m_Budget(alphaBudgetTexels)
{
}

void CTextureModes::clear()
{
	m_Sources.clear();
	m_AlphaTexels = 0;
	m_Dropped = 0;
	m_Problem.clear();
}

void CTextureModes::beginPass()
{
	++m_Pass;
	// counted again by the pass, as the materials show the textures; a texture left without its alpha for the budget is
	// tried again
	m_AlphaTexels = 0;
	m_Dropped = 0;
	m_Problem.clear();
	for (std::map<std::string, SSource>::iterator it = m_Sources.begin(); it != m_Sources.end(); ++it)
	{
		if (it->second.Dropped)
		{
			it->second.Dropped = false;
			it->second.AlphaRead = false;
		}
	}
}

void CTextureModes::endPass()
{
	// the textures no material of the pass showed are forgotten (their alpha was not counted by the pass)
	for (std::map<std::string, SSource>::iterator it = m_Sources.begin(); it != m_Sources.end();)
	{
		if (it->second.Pass != m_Pass)
		{
			it = m_Sources.erase(it);
		}
		else
		{
			++it;
		}
	}
}

void CTextureModes::dropAlpha(const std::string &key, SSource &source)
{
	// beyond the budget: an opaque stand-in
	source.Dropped = true;
	++m_Dropped;
	if (m_Problem.empty())
		nlwarning("Material editor: the Checker and Textures Off keep the alpha of textures up to %u million texels for a scene; '%s' and the "
		          "textures with an alpha after it are shown without theirs",
		    (uint)(m_Budget >> 20), key.c_str());
	m_Problem = NLMISC::toString("Checker and Textures Off: %u texture%s of the scene %s shown without %s alpha channel (no cut-outs, transparency "
	                             "or masks): the view keeps the alpha of up to %u million texels. Textured shows them as they are.",
	    m_Dropped, m_Dropped == 1 ? "" : "s", m_Dropped == 1 ? "is" : "are", m_Dropped == 1 ? "its" : "their", (uint)(m_Budget >> 20));
}

bool CTextureModes::readsAlpha(const NL3D::CMaterial &material, uint stage)
{
	switch (material.getShader())
	{
	case NL3D::CMaterial::Specular:
	case NL3D::CMaterial::UserColor:
	case NL3D::CMaterial::PerPixelLighting:
	case NL3D::CMaterial::PerPixelLightingNoSpec:
		// the specular mask, the user color mask; the per pixel lighting taken as reading it too (the drivers' passes differ,
		// and a stand-in with an alpha nothing reads costs only memory)
		return stage == 0;
	case NL3D::CMaterial::Normal:
		break;
	default:
		// a LightMap material and the others: their alpha for an alpha test or a blend
		return material.getAlphaTest() || material.getBlend();
	}
	if (material.getAlphaTest() || material.getBlend())
		return true;
	// a stage that mixes by an alpha: its own texture's, or what the stages before it made from this one
	for (uint s = stage; s < NL3D::IDRV_MAT_MAXTEXTURES; ++s)
	{
		if (s > stage && !material.getTexture((uint8)s))
			break;
		const NL3D::CMaterial::CTexEnv &env = material._TexEnvs[s];
		const bool own = s == stage;
		switch (env.Env.OpRGB)
		{
		case NL3D::CMaterial::InterpolateTexture:
			if (own)
				return true;
			break;
		case NL3D::CMaterial::InterpolatePrevious:
			if (!own)
				return true;
			break;
		default:
			break;
		}
		if (argumentReadsAlpha(env.Env.SrcArg0RGB, env.Env.OpArg0RGB, own) || argumentReadsAlpha(env.Env.SrcArg1RGB, env.Env.OpArg1RGB, own)
		    || argumentReadsAlpha(env.Env.SrcArg2RGB, env.Env.OpArg2RGB, own))
			return true;
	}
	return false;
}

bool CTextureModes::readPicture(NL3D::ITexture *texture, NLMISC::CBitmap &picture, bool headerOnly, uint32 &width, uint32 &height)
{
	width = height = 0;
	if (const CPreviewTextureFile *file = dynamic_cast<const CPreviewTextureFile *>(texture))
	{
		// as the view reads the file: a picture larger than it reads shows the placeholder
		if (headerOnly)
		{
			NLMISC::CIFile stream;
			if (file->path().empty() || !NLMISC::CFile::fileExists(file->path()) || !stream.open(file->path()))
				return false;
			try
			{
				NLMISC::CBitmap::loadSize(stream, width, height);
			}
			catch (const NLMISC::Exception &)
			{
				return false;
			}
			return width != 0 && height != 0 && width <= CPreviewTextureFile::MaxSize && height <= CPreviewTextureFile::MaxSize;
		}
		std::string error;
		if (!CPreviewTextureFile::loadFile(picture, file->path(), error))
			return false;
	}
	else
	{
		// another texture, which stands in for a file (the colors of a panoply...): as the driver generates it
		const bool generated = !texture->getPixels(0).empty();
		texture->generate();
		picture = static_cast<const NLMISC::CBitmap &>(*texture);
		if (!generated)
			texture->release();
	}
	width = picture.getWidth();
	height = picture.getHeight();
	return width != 0 && height != 0;
}

void CTextureModes::readAlpha(NL3D::ITexture *texture, const std::string &key, SSource &source)
{
	source.AlphaRead = true;
	// beyond the budget by the size alone: not read at all
	if (!key.empty() && m_AlphaTexels + (uint64)source.Width * source.Height > m_Budget)
	{
		dropAlpha(key, source);
		return;
	}
	NLMISC::CBitmap picture;
	uint32 width = 0, height = 0;
	// a picture whose header reads and whose content does not: the stand-in at the header's size, without an alpha, for
	// every material that shows it (Textured shows the placeholder)
	if (!readPicture(texture, picture, false, width, height))
		return;
	std::shared_ptr<std::vector<uint8>> alpha = std::make_shared<std::vector<uint8>>();
	if (!alphaOf(picture, *alpha))
		return;
	const uint64 texels = alpha->size();
	if (!key.empty() && m_AlphaTexels + texels > m_Budget)
	{
		dropAlpha(key, source);
		return;
	}
	if (!key.empty())
		m_AlphaTexels += texels;
	source.Width = width;
	source.Height = height;
	source.Alpha = alpha;
}

CTextureModes::SSource &CTextureModes::source(NL3D::ITexture *texture, bool alpha, SSource &unshared)
{
	// what is read of a texture the driver shares is kept by its share name (a file's path, a panoply's colors)
	const std::string key = texture->supportSharing() ? texture->getShareName() : std::string();
	SSource &source = key.empty() ? unshared : m_Sources[key];
	if (!key.empty() && source.Pass != m_Pass)
	{
		// first shown in this pass: its alpha counts again, if it still fits
		source.Pass = m_Pass;
		if (source.Alpha)
		{
			if (m_AlphaTexels + source.Alpha->size() > m_Budget)
			{
				source.Alpha.reset();
				dropAlpha(key, source);
			}
			else
			{
				m_AlphaTexels += source.Alpha->size();
			}
		}
	}
	if (!source.Sized)
	{
		source.Sized = true;
		NLMISC::CBitmap picture;
		source.Read = readPicture(texture, picture, true, source.Width, source.Height);
	}
	if (alpha && source.Read && !source.AlphaRead)
		readAlpha(texture, key, source);
	return source;
}

void CTextureModes::apply(NL3D::CMaterial &material, TTextureMode mode)
{
	if (mode == TexturesShown)
		return;
	// the UserColor and LightMap shaders take a texture on stage 0 alone (UserColor puts it on stage 1 too)
	const uint8 stages = (material.getShader() == NL3D::CMaterial::UserColor || material.getShader() == NL3D::CMaterial::LightMap) ? 1 : NL3D::IDRV_MAT_MAXTEXTURES;
	for (uint8 stage = 0; stage < stages; ++stage)
	{
		NL3D::ITexture *texture = material.getTexture(stage);
		// the textures mapped with the mesh's coordinates: not an environment map, not generated coordinates
		if (!texture || texture->isTextureCube() || material.getTexCoordGen(stage) || dynamic_cast<const CStandInTexture *>(texture))
			continue;
		const bool placeholder = dynamic_cast<const CPlaceholderTexture *>(texture) != nullptr;
		SSource unshared;
		const bool alpha = readsAlpha(material, stage);
		const SSource *found = placeholder ? nullptr : &source(texture, alpha, unshared);
		const bool read = found && found->Read;
		const std::string key = texture->supportSharing() ? texture->getShareName() : std::string();
		NL3D::ITexture *shown = nullptr;
		if (mode == TexturesOff)
		{
			shown = read && alpha ? new CWhiteTexture(found->Width, found->Height, found->Alpha, key) : new CWhiteTexture();
		}
		else
		{
			// a texture that is not found, or that the view cannot read, keeps its placeholder: it has no size to show
			if (!read)
				continue;
			shown = new CCheckerTexture(found->Width, found->Height, alpha ? found->Alpha : CStandInTexture::TAlpha(), key);
		}
		shown->setWrapS(texture->getWrapS());
		shown->setWrapT(texture->getWrapT());
		shown->setFilterMode(texture->getMagFilter(), texture->getMinFilter());
		material.setTexture(stage, shown);
	}
}
