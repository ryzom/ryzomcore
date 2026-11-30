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

// the lighter tone of the cells of trame.png at its corners (a fit of its 64 cells: within 5 of every one)
const NLMISC::CRGBA CCheckerTexture::LightCorners[4] = { NLMISC::CRGBA(236, 171, 123), NLMISC::CRGBA(237, 125, 208), NLMISC::CRGBA(24, 91, 128), NLMISC::CRGBA(25, 126, 44) };
const NLMISC::CRGBA CCheckerTexture::DarkCorners[4] = { NLMISC::CRGBA(200, 106, 36), NLMISC::CRGBA(200, 39, 157), NLMISC::CRGBA(15, 61, 88), NLMISC::CRGBA(15, 86, 29) };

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

/// The white texel of the textures off.
NL3D::ITexture *whiteTexel()
{
	uint8 *pixel = new uint8[4];
	pixel[0] = pixel[1] = pixel[2] = pixel[3] = 255;
	NL3D::CTextureMem *texture = new NL3D::CTextureMem(pixel, 4, true, false, 1, 1);
	texture->setShareName("nl_material_editor:textures_off");
	return texture;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// CCheckerTexture

CCheckerTexture::CCheckerTexture()
    : m_Width(CellTexels)
    , m_Height(CellTexels)
{
}

CCheckerTexture::CCheckerTexture(uint32 width, uint32 height)
    : m_Width(std::max<uint32>(width, 1))
    , m_Height(std::max<uint32>(height, 1))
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

void CCheckerTexture::doGenerate(bool async)
{
	(void)async;
	makePicture(*this, m_Width, m_Height);
}

std::string CCheckerTexture::getShareName() const
{
	return NLMISC::toString("nl_material_editor:checker:%ux%u", m_Width, m_Height);
}

void CCheckerTexture::serial(NLMISC::IStream &f)
{
	(void)f;
	// the editor's textures live in memory only
	nlstop;
}

// ---------------------------------------------------------------------------------------------
// CTextureModes

bool CTextureModes::fileSize(const std::string &path, uint32 &width, uint32 &height)
{
	std::map<std::string, SSize>::iterator found = m_Sizes.find(path);
	if (found == m_Sizes.end())
	{
		SSize size;
		NLMISC::CIFile file;
		if (!path.empty() && NLMISC::CFile::fileExists(path) && file.open(path))
		{
			try
			{
				NLMISC::CBitmap::loadSize(file, size.Width, size.Height);
			}
			catch (const NLMISC::Exception &)
			{
				size.Width = size.Height = 0;
			}
		}
		// as the view reads the file (CPreviewTextureFile): a picture larger than it reads shows the placeholder
		size.Read = size.Width != 0 && size.Height != 0 && size.Width <= CPreviewTextureFile::MaxSize && size.Height <= CPreviewTextureFile::MaxSize;
		found = m_Sizes.insert(std::make_pair(path, size)).first;
	}
	width = found->second.Width;
	height = found->second.Height;
	return found->second.Read;
}

void CTextureModes::apply(NL3D::CMaterial &material, TTextureMode mode)
{
	if (mode == TexturesShown)
		return;
	for (uint8 stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
	{
		NL3D::ITexture *texture = material.getTexture(stage);
		// the textures mapped with the mesh's coordinates: not an environment map, not generated coordinates
		if (!texture || texture->isTextureCube() || material.getTexCoordGen(stage))
			continue;
		const CPreviewTextureFile *file = dynamic_cast<const CPreviewTextureFile *>(texture);
		const bool placeholder = dynamic_cast<const CPlaceholderTexture *>(texture) != nullptr;
		if (!file && !placeholder)
			continue;
		NL3D::ITexture *shown = nullptr;
		if (mode == TexturesOff)
		{
			shown = whiteTexel();
		}
		else
		{
			uint32 width = 0, height = 0;
			// a texture that is not found, or that the view cannot read, keeps its placeholder: it has no size to show
			if (!file || !fileSize(file->path(), width, height))
				continue;
			shown = new CCheckerTexture(width, height);
		}
		shown->setWrapS(texture->getWrapS());
		shown->setWrapT(texture->getWrapT());
		shown->setFilterMode(texture->getMagFilter(), texture->getMinFilter());
		material.setTexture(stage, shown);
	}
}
