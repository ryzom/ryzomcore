/**
 * \file display_modes.h
 * \brief The Textures switch of the view: the stand-ins of a texture (the procedural checker at its size, the white of
 * Textures Off, each with the texture's alpha where the material reads it), and the textures of a material it replaces.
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
#include <memory>
#include <string>
#include <vector>

namespace NL3D {
class CMaterial;
}

/**
 * A texture the Textures switch puts in place of another (a stand-in): a picture of its own at the size of the texture it
 * stands for, generated in code (no file), opaque, or with the alpha channel of that texture when the material reads it (its
 * cut-outs, its transparency, a specular or user color mask). An opaque stand-in is shared by the driver between the
 * textures of a size, one with an alpha between the materials that show that texture (getShareName).
 */
class CStandInTexture : public NL3D::ITexture
{
public:
	/// The alpha of the texture stood for, one byte a texel of its first level, rows from the top.
	typedef std::shared_ptr<const std::vector<uint8>> TAlpha;

	uint32 standInWidth() const { return m_Width; }
	uint32 standInHeight() const { return m_Height; }
	/// Whether it has the alpha of the texture it stands for.
	bool keepsAlpha() const { return (bool)m_Alpha; }

	void doGenerate(bool async = false) NL_OVERRIDE;
	bool supportSharing() const NL_OVERRIDE { return !m_Alpha || !m_Source.empty(); }
	std::string getShareName() const NL_OVERRIDE;
	void serial(NLMISC::IStream &f) NL_OVERRIDE;

protected:
	/// alpha (of width x height texels) with source, the share name of the texture stood for; or no alpha (opaque).
	CStandInTexture(uint32 width, uint32 height, const TAlpha &alpha, const std::string &source);
	/// The picture of the stand-in, opaque (RGBA).
	virtual void makeColours(NLMISC::CBitmap &dest) const = 0;
	/// The first part of the share name.
	virtual const char *kind() const = 0;

private:
	uint32 m_Width;
	uint32 m_Height;
	TAlpha m_Alpha;
	std::string m_Source;
};

/**
 * The checker that stands in for a texture, so that a texel of the checker covers what a texel of the texture covers. It is
 * drawn after the trame pictures of the graphics repository (stuff/lod_actors/texture_lod/trame.png): square cells of
 * CellTexels texels, light and dark (a texture that is not square keeps square cells), coloured by a gradient between four
 * corner colours across the whole texture (orange at the top left, magenta at the top right, blue at the bottom left,
 * green at the bottom right, darker toward the bottom: the orientation, a mirroring and the seams of the mapping read from
 * it), and every texel in one of two tones of its cell, the lighter one less saturated where the colour is light, as the
 * trame's noise. Deterministic: the same size gives the same picture.
 */
class CCheckerTexture : public CStandInTexture
{
public:
	/// The side of a cell, in texels: the trame's.
	static const uint32 CellTexels = 64;
	/// The lighter tone at the corners, of the light cells and of the dark ones: top left, top right, bottom left, bottom right
	/// (the top row of the picture is the first row of a texture, v = 0).
	static const NLMISC::CRGBA LightCorners[4];
	static const NLMISC::CRGBA DarkCorners[4];

	CCheckerTexture();
	CCheckerTexture(uint32 width, uint32 height, const TAlpha &alpha = TAlpha(), const std::string &source = std::string());

	uint32 checkerWidth() const { return standInWidth(); }
	uint32 checkerHeight() const { return standInHeight(); }

	/// The texel at a place of a checker of a size: the gradient of the corners of its kind of cell, in one of the two tones.
	static NLMISC::CRGBA texel(uint32 x, uint32 y, uint32 width, uint32 height);
	/// Whether a texel is in a light cell (the cell of the top left texel is light).
	static bool lightCell(uint32 x, uint32 y) { return (((x / CellTexels) + (y / CellTexels)) & 1) == 0; }
	/// Fills a bitmap with the checker of a size (RGBA, opaque).
	static void makePicture(NLMISC::CBitmap &dest, uint32 width, uint32 height);

	NLMISC_DECLARE_CLASS(CCheckerTexture);

protected:
	void makeColours(NLMISC::CBitmap &dest) const NL_OVERRIDE { makePicture(dest, standInWidth(), standInHeight()); }
	const char *kind() const NL_OVERRIDE { return "checker"; }
};

/// The white that stands in for a texture with Textures Off: one texel, or the texture's size with its alpha.
class CWhiteTexture : public CStandInTexture
{
public:
	CWhiteTexture();
	CWhiteTexture(uint32 width, uint32 height, const TAlpha &alpha, const std::string &source);
	NLMISC_DECLARE_CLASS(CWhiteTexture);

protected:
	void makeColours(NLMISC::CBitmap &dest) const NL_OVERRIDE;
	const char *kind() const NL_OVERRIDE { return "textures_off"; }
};

/**
 * A stand-in for a tile texture of the landscape (Checker and Textures Off): the checker at the size of the tile's
 * picture, white, or black for an additive tile, under the name the landscape gives the driver for the tile's file (its
 * CTextureFile: the file name in lower case, compressed to DXTC5 on upload, with mipmaps). The driver shares a texture by
 * that name, so while a stand-in is set up in the driver the landscape's own texture of that file draws it; the landscape
 * is made again when the stand-ins change (CViewportCore).
 */
class CTileStandInTexture : public NL3D::ITexture
{
public:
	enum TKind
	{
		Checker,
		White,
		Black
	};
	CTileStandInTexture();
	CTileStandInTexture(TKind kind, uint32 width, uint32 height, const std::string &fileName);

	TKind kind() const { return m_Kind; }
	uint32 standInWidth() const { return m_Width; }
	uint32 standInHeight() const { return m_Height; }

	void doGenerate(bool async = false) NL_OVERRIDE;
	bool supportSharing() const NL_OVERRIDE { return true; }
	std::string getShareName() const NL_OVERRIDE { return m_ShareName; }
	void serial(NLMISC::IStream &f) NL_OVERRIDE;
	NLMISC_DECLARE_CLASS(CTileStandInTexture);

private:
	TKind m_Kind;
	uint32 m_Width;
	uint32 m_Height;
	std::string m_ShareName;
};

/**
 * Applies the Textures switch to a material the view shows, after the replacements made before it (the file of the set a
 * Multi Bitmap shows, another texture put in place of a file): it stands in for the texture actually there. The textures it
 * replaces are those sampled with the mesh's own texture coordinates: every stage of the material whose texture is not a
 * cube (an environment map, the specular map of the Specular shader) and whose coordinates are not generated (a
 * reflection); stage 0 alone for the UserColor and LightMap shaders (their other stages follow it, or are not textures of
 * the material). With the checker each of them becomes the checker at the size of its picture; a texture whose file is
 * not found, or cannot be read, keeps its placeholder, which says so. With the textures off each becomes white, so that the
 * material shows its colours, its vertex colours and its lighting. Where the material reads the alpha of the texture (an
 * alpha test, a blend, the mask of the Specular or UserColor shader, a stage that mixes by an alpha), the stand-in has that
 * alpha, texel for texel, so the cut-outs, the transparency and the masks stay as they are with the texture; up to
 * AlphaBudgetTexels texels of alpha are kept for a scene, and a texture met beyond it gets an opaque stand-in (droppedAlpha
 * counts them, problem() says so). The lightmaps of a LightMap material are not textures of its stages: they stay,
 * multiplied with the checker or alone.
 */
class CTextureModes
{
public:
	/// The texels of alpha kept for the stand-ins of a scene (a byte each, and four on the card while they are shown).
	static const uint64 AlphaBudgetTexels = 32ull * 1024 * 1024;

	explicit CTextureModes(uint64 alphaBudgetTexels = AlphaBudgetTexels);
	/// Another bound for the alpha kept, from the next texture read on.
	void setAlphaBudget(uint64 texels) { m_Budget = texels; }

	/// The material with the textures of the mode; TexturesShown leaves it as it is.
	void apply(NL3D::CMaterial &material, TTextureMode mode);
	/// Whether the material reads the alpha of the texture of a stage.
	static bool readsAlpha(const NL3D::CMaterial &material, uint stage);
	/// Forgets what was read of the textures (another scene, textures changed on disk).
	void clear();
	/// Around the application of the switch to every material of the view: the textures no material of the pass shows are
	/// forgotten and give their alpha back to the budget, and those the budget left without their alpha are tried again
	/// (the budget counts what the view shows, not every texture seen since the scene opened).
	void beginPass();
	void endPass();

	/// The texels of alpha kept, the bound, and the textures whose alpha is not kept for the budget.
	uint64 alphaTexels() const { return m_AlphaTexels; }
	uint64 alphaBudget() const { return m_Budget; }
	uint droppedAlpha() const { return m_Dropped; }
	/// What the user is told when the budget leaves textures without their alpha; empty otherwise.
	const std::string &problem() const { return m_Problem; }

private:
	struct SSource
	{
		bool Sized = false;
		/// Whether the view reads its picture: false shows the placeholder (a file not found or not read).
		bool Read = false;
		uint32 Width = 0;
		uint32 Height = 0;
		bool AlphaRead = false;
		CStandInTexture::TAlpha Alpha;
		/// Its alpha was not kept for the budget.
		bool Dropped = false;
		/// The pass that last showed it.
		uint Pass = 0;
	};
	SSource &source(NL3D::ITexture *texture, bool alpha, SSource &unshared);
	bool readPicture(NL3D::ITexture *texture, NLMISC::CBitmap &picture, bool headerOnly, uint32 &width, uint32 &height);
	void readAlpha(NL3D::ITexture *texture, const std::string &key, SSource &source);
	void dropAlpha(const std::string &key, SSource &source);

	uint64 m_Budget;
	uint64 m_AlphaTexels = 0;
	uint m_Dropped = 0;
	uint m_Pass = 0;
	std::string m_Problem;
	std::map<std::string, SSource> m_Sources;
};

#endif // NL_MATERIAL_EDITOR_DISPLAY_MODES_H
