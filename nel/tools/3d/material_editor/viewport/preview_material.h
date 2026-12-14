/**
 * \file preview_material.h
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

#ifndef NL_MATERIAL_EDITOR_PREVIEW_MATERIAL_H
#define NL_MATERIAL_EDITOR_PREVIEW_MATERIAL_H

#include <nel/misc/types_nl.h>

#include <nel/3d/texture.h>

#include <string>
#include <vector>

namespace NL3D {
class CMaterial;
}

namespace NLMTL {
class CMaterialParams;
struct SMaterialInfo;
}

/// The file of an authored texture string, by the project's rules (NLPIPELINE::CAssetPaths).
class IPreviewTextureResolver
{
public:
	virtual ~IPreviewTextureResolver() { }
	/// The absolute path of the file; false with the resolver's message.
	virtual bool resolvePreviewTexture(const std::string &authored, std::string &path, std::string &message) const = 0;
};

/**
 * A texture read from exactly one file: no search path is consulted, so a file of the same name in
 * a build output or another folder is never taken instead. The picture is read with
 * CBitmap::loadUntrusted (a broken file becomes the placeholder, it does not stop the editor), and
 * an uncompressed one is merged with its `<name>_usercolor<ext>` mask from the same folder, as
 * CTextureFile does for the game.
 */
class CPreviewTextureFile : public NL3D::ITexture
{
public:
	/// The largest side read; a larger picture shows the placeholder.
	static const uint32 MaxSize = 8192;

	CPreviewTextureFile();
	explicit CPreviewTextureFile(const std::string &path);

	const std::string &path() const { return m_Path; }
	void setPath(const std::string &path);

	/// Reads the file into a bitmap; false (with the placeholder picture in dest) when it cannot.
	static bool loadFile(NLMISC::CBitmap &dest, const std::string &path, std::string &error);

	void doGenerate(bool async = false) NL_OVERRIDE;
	bool supportSharing() const NL_OVERRIDE { return !m_Path.empty(); }
	std::string getShareName() const NL_OVERRIDE;
	void serial(NLMISC::IStream &f) NL_OVERRIDE;
	NLMISC_DECLARE_CLASS(CPreviewTextureFile);

private:
	std::string m_Path;
};

/**
 * The eight files of a multi bitmap, one shown at a time (the texture set): CTextureMultiFile with
 * exact files. An entry without a file shows the first set, as in the game; an entry whose file
 * does not resolve shows the placeholder.
 */
class CPreviewMultiTexture : public NL3D::ITexture
{
public:
	CPreviewMultiTexture();

	/// One entry per texture set; an empty path with unresolved false: the set has no file.
	void setEntries(const std::vector<std::string> &paths, const std::vector<bool> &unresolved);
	uint entryCount() const { return (uint)m_Paths.size(); }
	const std::string &entryPath(uint index) const { return m_Paths[index]; }

	void selectTexture(uint index) NL_OVERRIDE;
	bool isSelectable() const NL_OVERRIDE { return true; }
	NL3D::ITexture *buildNonSelectableVersion(uint index) NL_OVERRIDE;

	void doGenerate(bool async = false) NL_OVERRIDE;
	bool supportSharing() const NL_OVERRIDE { return true; }
	std::string getShareName() const NL_OVERRIDE;
	void serial(NLMISC::IStream &f) NL_OVERRIDE;
	NLMISC_DECLARE_CLASS(CPreviewMultiTexture);

private:
	/// The entry a texture set shows: -1 the placeholder, -2 nothing (dummy).
	sint entryOf(uint set) const;

	std::vector<std::string> m_Paths;
	std::vector<bool> m_Unresolved;
	uint m_Selected;
};

/// The picture shown for a texture that does not resolve: magenta and dark grey checks, sharp.
class CPlaceholderTexture : public NL3D::ITexture
{
public:
	CPlaceholderTexture();

	static const NLMISC::CRGBA Light;
	static const NLMISC::CRGBA Dark;
	/// Fills a bitmap with the placeholder checks.
	static void makePicture(NLMISC::CBitmap &dest);

	void doGenerate(bool async = false) NL_OVERRIDE;
	bool supportSharing() const NL_OVERRIDE { return true; }
	std::string getShareName() const NL_OVERRIDE;
	void serial(NLMISC::IStream &f) NL_OVERRIDE;
	NLMISC_DECLARE_CLASS(CPlaceholderTexture);
};

/// Registers CPreviewTextureFile and CPlaceholderTexture as classes of the streams of NeL, once: the prototype of a
/// particle system the view draws holds them in place of the texture files it names (particle_preview.h), and NeL reads
/// a system of an instance from that prototype. Only the prototypes in memory hold them; no file does.
void registerPreviewTextures();

/**
 * Builds the NeL material of a NeL Material for the view: NLMTL::buildMaterial with its value
 * checks (a parameter set NL3D would assert on is refused), then every texture of the build is
 * replaced by one that reads the resolver's file (CPreviewTextureFile, CPreviewMultiTexture, the
 * faces of a cube), or by the placeholder for a texture that does not resolve. False with the
 * reasons in errors when the build refuses the values; problems receives one line per texture that
 * does not resolve. material must be freshly constructed. With exportLighting the material is built
 * as the exporter builds it for the lightmapper: a LightMap material keeps its shader.
 */
bool buildPreviewMaterial(const NLMTL::CMaterialParams &params, const IPreviewTextureResolver &resolver, NL3D::CMaterial &material,
    NLMTL::SMaterialInfo *info, std::vector<std::string> &errors, std::vector<std::string> *problems, bool exportLighting = false);

/// The material shown for a material that cannot be built: unlit, the placeholder checks.
void buildErrorMaterial(NL3D::CMaterial &material);

#endif // NL_MATERIAL_EDITOR_PREVIEW_MATERIAL_H
