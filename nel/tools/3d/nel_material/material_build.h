/**
 * \file material_build.h
 * \brief A NeL material's script-level parameters to NL3D::CMaterial, plus the mesh-side record
 * the mesh build needs (UV routing, UV channel remap with crop and UV matrix, vertex colour and
 * alpha needs, texture matrix flag). The build half of the headless shape exporter's material
 * code, shared by the exporters, the material editor preview and the sidecar writer.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The behaviour is the reference exporter plugin's buildAMaterial / buildATexture as the headless
 * exporter has always reproduced it; the exporters' outputs must not change by a byte when they
 * build through here. Where that behaviour depends on how a value was read from the file (a
 * parameter that is not a stored constant), the parameter set carries a note and the build says so
 * at that place.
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

#ifndef NLMTL_MATERIAL_BUILD_H
#define NLMTL_MATERIAL_BUILD_H

#include <nel/misc/types_nl.h>
#include <nel/misc/matrix.h>
#include <nel/3d/material.h>

#include <string>
#include <vector>

#include "material_params.h"

namespace NL3D {
class ITexture;
}

namespace NLMTL {

/// Number of UV routings of a mesh (the reference exporter's MAX_MAX_TEXTURE).
const uint NumUVRoutings = 8;
/// UV source of a stage without a UV channel, and of a reflection texgen stage.
const sint UVGenMissing = -1;
const sint UVGenReflexion = -2;

/// A UV transform in the modelling program's convention: 4 rows of 3 floats (rows 0..2 the basis,
/// row 3 the translation), row vectors (v' = v * M).
struct CUVMatrix
{
	float m[4][3];

	static CUVMatrix identity();
	bool operator==(const CUVMatrix &o) const;
};

/// The UV transform of a texmap's placement, as the modelling program computes it: scale by the
/// tiling, rotate about U, V and W, translate by the offset.
CUVMatrix placementMatrix(const CTextureSlot &slot);
/// The same matrix as a NeL texture matrix (the V axis flipped to NeL's UV origin).
NLMISC::CMatrix uvMatrixToNel(const CUVMatrix &m);

/// One UV channel of a material (one per exported stage, plus one for the lightmap UVs).
struct SMaterialDesc
{
	/// Map channel of the source UVs, UVGenMissing, or UVGenReflexion.
	sint IndexInMaxMaterial;
	/// Channel used when the mesh lacks IndexInMaxMaterial (the lightmap channel falls back to
	/// stage 0's channel).
	sint IndexInMaxMaterialAlternative;
	CUVMatrix UVMatrix;
	/// Crop baked into the UVs: u' = u * CropW + CropU, v' = (1 - v) * CropH + CropV.
	float CropU, CropV, CropW, CropH;

	SMaterialDesc();
};

/// The mesh-side record of one built material.
struct SMaterialInfo
{
	std::vector<SMaterialDesc> RemapChannel;
	std::string MaterialName;
	bool AlphaVertex;
	uint8 UVRouting[NumUVRoutings];
	bool ColorVertex;
	uint AlphaVertexChannel;
	bool TextureMatrixEnabled;

	SMaterialInfo();
};

/// Maps an authored texture string to the file name the NeL texture carries.
class ITextureResolver
{
public:
	virtual ~ITextureResolver() { }
	virtual std::string textureFileName(const std::string &authored) const = 0;
};

/// The exporters' rule: the file name without its directory.
class CBaseNameResolver : public ITextureResolver
{
public:
	virtual std::string textureFileName(const std::string &authored) const NL_OVERRIDE;
};

struct CBuildOptions
{
	/// LightMap materials build with the LightMap shader; without, as Normal (the exporters'
	/// lighting option).
	bool ExportLighting;
	/// Refuse a parameter set that NL3D would assert on or that has values outside their item
	/// lists (alpha arguments with an RGB operand, texture shaders past the list, an unknown shader
	/// type...): the build returns false with the reasons in the report. The exporters pass false:
	/// their materials reach NL3D as they always did, its asserts included.
	bool CheckValues;

	CBuildOptions()
	    : ExportLighting(true)
	    , CheckValues(true)
	{
	}
};

struct CBuildReport
{
	std::vector<std::string> Warnings;
	std::vector<std::string> Errors;
};

/// The values a build with CheckValues refuses, one message per problem (parameter, value, why,
/// remedy). Empty when the parameter set builds.
void checkBuildValues(const CMaterialParams &params, const CBuildOptions &options, std::vector<std::string> &errors);

/// The texture of one texture slot and its UV channel description (crop, map channel, UV matrix),
/// as buildMaterial makes it for each exported stage. forceCubic copies a 2D texture onto the six
/// faces of a cube (the Specular shader's stage 1). NULL for an empty or unsupported slot (a
/// warning in the report for the latter).
NL3D::ITexture *buildSlotTexture(const CTextureSlot &slot, SMaterialDesc &remap, bool forceCubic, const ITextureResolver &resolver,
    CBuildReport *report = nullptr);

/// Build a NeL material (Kind MaterialNel). material must be freshly constructed; info is filled
/// (RemapChannel cleared first). Returns false only when CheckValues refuses the parameters.
bool buildMaterial(const CMaterialParams &params, const ITextureResolver &resolver, const CBuildOptions &options,
    NL3D::CMaterial &material, SMaterialInfo &info, CBuildReport *report = nullptr);

} /* namespace NLMTL */

#endif /* NLMTL_MATERIAL_BUILD_H */

/* end of file */
