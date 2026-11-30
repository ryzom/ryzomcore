/**
 * \file display_modes.h
 * \brief The Textures switch of the view: the procedural checker that stands in for a texture at its size, and the
 * textures of a material the switch replaces.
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

#ifndef NL_MATERIAL_EDITOR_DISPLAY_MODES_H
#define NL_MATERIAL_EDITOR_DISPLAY_MODES_H

#include "viewport/viewport_options.h"

#include <nel/misc/rgba.h>

#include <nel/3d/texture.h>

#include <map>
#include <string>

namespace NL3D {
class CMaterial;
}

/**
 * The checker that stands in for a texture: generated in code (no file), at the size the texture has, so that a texel of
 * the checker covers what a texel of the texture covers. It is drawn after the trame pictures of the graphics repository
 * (stuff/lod_actors/texture_lod/trame.png): square cells of CellTexels texels, light and dark (a texture that is not square
 * keeps square cells), coloured by a gradient between four corner colours across the whole texture (orange at the top
 * left, magenta at the top right, blue at the bottom left, green at the bottom right, darker toward the bottom: the
 * orientation, a mirroring and the seams of the mapping read from it), and every texel in one of two tones of its cell,
 * the lighter one less saturated where the colour is light, as the trame's noise. Deterministic: the same size gives the
 * same picture, and the driver shares it between the materials of that size (getShareName).
 */
class CCheckerTexture : public NL3D::ITexture
{
public:
	/// The side of a cell, in texels: the trame's.
	static const uint32 CellTexels = 64;
	/// The lighter tone at the corners, of the light cells and of the dark ones: top left, top right, bottom left, bottom right
	/// (the top row of the picture is the first row of a texture, v = 0).
	static const NLMISC::CRGBA LightCorners[4];
	static const NLMISC::CRGBA DarkCorners[4];

	CCheckerTexture();
	CCheckerTexture(uint32 width, uint32 height);

	uint32 checkerWidth() const { return m_Width; }
	uint32 checkerHeight() const { return m_Height; }

	/// The texel at a place of a checker of a size: the gradient of the corners of its kind of cell, in one of the two tones.
	static NLMISC::CRGBA texel(uint32 x, uint32 y, uint32 width, uint32 height);
	/// Whether a texel is in a light cell (the cell of the top left texel is light).
	static bool lightCell(uint32 x, uint32 y) { return (((x / CellTexels) + (y / CellTexels)) & 1) == 0; }
	/// Fills a bitmap with the checker of a size (RGBA, opaque).
	static void makePicture(NLMISC::CBitmap &dest, uint32 width, uint32 height);

	void doGenerate(bool async = false) NL_OVERRIDE;
	bool supportSharing() const NL_OVERRIDE { return true; }
	std::string getShareName() const NL_OVERRIDE;
	void serial(NLMISC::IStream &f) NL_OVERRIDE;
	NLMISC_DECLARE_CLASS(CCheckerTexture);

private:
	uint32 m_Width;
	uint32 m_Height;
};

/**
 * Applies the Textures switch to a material the view shows (after its texture set: the file of the set a Multi Bitmap
 * shows). The textures it replaces are those of the material read from a picture file of the model and sampled with the
 * mesh's own texture coordinates: every stage of the material whose texture is not a cube (an environment map, the
 * specular map of the Specular shader) and whose coordinates are not generated (a reflection). With the checker each of
 * them becomes the checker at the size of its file; a texture whose file is not found keeps its placeholder, which says
 * so. With the textures off each becomes a white texel, so that the material shows its colours, its vertex colours and
 * its lighting. The cut-outs of a texture's alpha go with the texture (the checker and the white texel are opaque). The
 * lightmaps of a LightMap material are not textures of its stages: they stay, multiplied with the checker or alone.
 * Generated textures (a lightmap's white base, a bump map) and the environment maps stay as they are.
 */
class CTextureModes
{
public:
	/// The material with the textures of the mode; TexturesShown leaves it as it is.
	void apply(NL3D::CMaterial &material, TTextureMode mode);
	/// The size of the picture of a file (its header alone), cached per file; false when it is not a picture NeL reads or
	/// is larger than the view reads (it shows the placeholder then).
	bool fileSize(const std::string &path, uint32 &width, uint32 &height);
	/// Forgets the sizes of the files (another model, a texture changed on disk).
	void clear() { m_Sizes.clear(); }

private:
	struct SSize
	{
		bool Read = false;
		uint32 Width = 0;
		uint32 Height = 0;
	};
	std::map<std::string, SSize> m_Sizes;
};

#endif // NL_MATERIAL_EDITOR_DISPLAY_MODES_H
