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

/// The UV transform of a texmap's placement (uvw' = uvw * matrix): take the offset off, then, about the middle of
/// the map, (0.5, 0.5, 0.5), rotate about U, V and W and scale by the tiling. The mesh build bakes it into the UVs
/// of a material that does not export its texture matrix, and it is that matrix of a material that does
/// (uvMatrixToNel). It is the matrix the modelling program gives the export plugin, to the bit for the placements whose
/// matrix the plugin wrote (angles, tilings, offsets). A turn about U or V goes through the third coordinate of the map
/// channel. See the comment in material_build.cpp for how the matrix is made, what is measured and what is not.
CUVMatrix placementMatrix(const CTextureSlot &slot);
/// What the export plugin bakes into the UVs of a mesh for a coordinate (\a u, \a v, \a w) of a map channel: the
/// coordinate through \a m, then the crop, with V turned to NeL's (from the top).
void bakeCoordinates(const CUVMatrix &m, float u, float v, float w, float cropU, float cropV, float cropW, float cropH, float &outU, float &outV);
/// The value of the track of an animated coordinate at the time of its file, where its keys give it: in a track of a
/// file saved at tick 0, the value at frame 0 as the .max library reads a Linear Float or a Bezier Float controller
/// there (CControlKeyFramerBase::floatValueAt at tick 0): the key at frame 0, the nearest key when all are before or
/// after it, and between two keys the interpolation of a Linear track. Of a Bezier track the earlier key is given there,
/// which is not on its curve: the reader of a .max file, which has the tangents, puts the value into the slot then.
/// False for a track without keys or of another kind, and for one whose value at the time of its file the slot holds
/// (CParamTrack::AtTime): the coordinate has the value the slot stores.
bool trackValueAtFileTime(const CParamTrack &track, float &out);
/// The slot with each coordinate of its placement that has such a track at its value there: the placement the
/// export takes, as the export plugin takes the placement at the time of the time slider it exports a file at.
/// placementMatrix and placementText are of this slot.
CTextureSlot placementAtFileTime(const CTextureSlot &slot);
/// The coordinates placementAtFileTime takes from a track, for a message: "V offset (Linear Float, 0.25 at frame
/// 0)", with what the facts of the file name the same way (CTextureSlotFacts::AnimatedRead, which names the
/// coordinates read at the time of a file saved at another time); empty when there is none.
std::string animatedPlacementText(const CTextureSlot &slot);
/// The same matrix as a NeL texture matrix (the V axis flipped to NeL's UV origin).
NLMISC::CMatrix uvMatrixToNel(const CUVMatrix &m);

struct SMaterialDesc;
/// What the mesh build puts into a set of texture coordinates, as a NeL texture matrix on the plain coordinates of
/// the map channel (V from the top, no placement, no crop): the placement of the entry where \a placed (a material
/// that does not export its texture matrix), then its crop where \a cropped. For the sample of a material on an
/// object that has the plain coordinates: with this matrix a stage shows there what it shows on the meshes.
NLMISC::CMatrix meshSideMatrix(const SMaterialDesc &entry, bool cropped, bool placed);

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
	/// The stages of this material whose map has the map channel of an earlier stage and another placement or
	/// crop than it, with a text that names the slot and its placement. On a node whose UV routing gives such a
	/// stage the UV set of the earlier one (every material of the node routes it so), the mesh stores that set
	/// once, placed as the earlier stage: the later map's own placement reaches nothing, and the export says so
	/// with this text. Empty for a material that exports its texture matrix (each stage has its matrix then).
	std::vector<uint8> RoutedPlacementStages;
	std::vector<std::string> RoutedPlacementNotes;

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
	/// What the build says for information only: the export gives what the reference exporter plugin gives, and
	/// nothing differs from the file in a way the artist could put right (a setting of a placement that both leave
	/// out). An editor shows a note without marking the material; the exporters print it as a note.
	std::vector<std::string> Notes;
};

/// The values a build with CheckValues refuses, one message per problem (parameter, value, why,
/// remedy). Empty when the parameter set builds.
void checkBuildValues(const CMaterialParams &params, const CBuildOptions &options, std::vector<std::string> &errors);

/// The placement of a slot as a text for a message: "offset 0 0, tiling 2 2, angles 0 0 3.14159".
std::string placementText(const CTextureSlot &slot);
/// The name of a slot's map for a message: "texture slot 2 'Map #2' (noiseb.png)"; slotNumber 0 is the Diffuse map
/// of a Standard material ("the Diffuse map 'Map #48' (ship.png)").
std::string slotLabel(uint slotNumber, const CTextureSlot &slot);

/// What the facts of the file about a slot's map (CTextureSlotFacts) mean for a stage that takes texture
/// coordinates from the mesh: a line per fact in the report, each with the slot, the map and what is exported
/// instead. A setting the export leaves out as the reference exporter plugin leaves it out (UnreadPlacement) is a
/// note (CBuildReport::Notes); every other fact is a warning: the export differs from what the file says (an
/// animated coordinate baked at frame 0, a controller that is not read, a setting the plugin honours, a setting of
/// which that is not known). exportsMatrix: the material exports its texture matrix (the placement is that matrix,
/// not the texture coordinates). buildMaterial calls it for each such stage, the Standard material path of the exporters for the
/// Diffuse map. Who holds the map (CTextureSlotFacts::MapHolder) changes nothing: the placement is exported as the
/// file has it.
void placementFactsOfSlot(const CTextureSlot &slot, const std::string &label, bool exportsMatrix, CBuildReport *report);

/// What becomes of the placement of texture slot `slot` (0-based) in the export of a material with these
/// parameters, by the rules of buildMaterial: for the texts of an editor.
struct CPlacementFate
{
	/// The slot gives a stage with texture coordinates of the mesh: it is on, holds a bitmap, is within the stages
	/// of the shader and its coordinates are not generated. False: the placement is of no stage, nothing below is set.
	bool Used;
	/// The material exports its texture matrix: the placement is the matrix of the stage.
	bool InTextureMatrix;
	/// -1, or the earlier slot (0-based) with the same map channel whose UV set the stage reads within this
	/// material, where this slot's placement or crop is not that slot's and the material does not export its
	/// texture matrix: on a node whose other materials route the stage the same way, this placement reaches nothing.
	sint ReadsSlot;

	CPlacementFate()
	    : Used(false)
	    , InTextureMatrix(false)
	    , ReadsSlot(-1)
	{
	}
};
CPlacementFate placementFate(const CMaterialParams &params, uint slot);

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
