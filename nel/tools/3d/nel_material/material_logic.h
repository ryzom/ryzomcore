/**
 * \file material_logic.h
 * \brief The behaviour of the NeL Material script as pure functions: the shader type and the flags
 * derived from it, which controls are enabled for the current values (the script's updateUI
 * rules), the alpha presets, the "Setup Texture Slots" presets and the parameters of a new
 * material.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Where the script has a defect, the functions do what the exporter depends on and not what the
 * script's user interface did; each such place says what the script did. The decisions are the
 * table of design section 3.1 of the NeL Material Editor.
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

#ifndef NLMTL_MATERIAL_LOGIC_H
#define NLMTL_MATERIAL_LOGIC_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

#include "material_params.h"
#include "material_catalogue.h"

namespace NLMTL {

// ---------------------------------------------------------------------------------------------
// Shader type

/// The flags the script derives from iShaderType (NelParams.updateUI). The exporter tests bWater
/// (water shape) and bLightMap (lightmap calculation); only the script's user interface refreshed
/// them, so every writer must set them together with iShaderType.
struct CDerivedFlags
{
	bool bLightMap;
	bool bWater;
	bool bUserColor;
	bool bSpecular;
	bool bNormalShader;
	bool bPerPixelLightingShader;

	CDerivedFlags()
	    : bLightMap(false)
	    , bWater(false)
	    , bUserColor(false)
	    , bSpecular(false)
	    , bNormalShader(false)
	    , bPerPixelLightingShader(false)
	{
	}
	bool operator==(const CDerivedFlags &o) const;
};

CDerivedFlags derivedFlags(sint32 shaderType);

/// The assignments that set iShaderType and every derived flag (only those that change). A derived
/// flag that the parameters note as not a stored constant keeps its value (the exporter's reading
/// of it); the .max writer sets its controller from the shader type.
std::vector<CParamChange> shaderTypeChanges(const CMaterialParams &params, sint32 shaderType);
void applyShaderType(CMaterialParams &params, sint32 shaderType);

/// Number of texture stages the material builder exports for a shader type: 1 for UserColor and
/// LightMap, 2 for Specular, 4 otherwise (a Water material as a sub-material builds as Normal;
/// the water shape reads slots 1 to 7 on its own).
uint materialStageCount(sint32 shaderType);

// ---------------------------------------------------------------------------------------------
// Presets. Each returns the assignments it makes that change a value; apply them as one edit.

/// The three buttons of the Alpha group.
enum TAlphaPreset
{
	AlphaPresetBlend, ///< "Setup Blend": Source Alpha, Inverse Source Alpha
	AlphaPresetAdditive, ///< "Setup Additive": One, One
	AlphaPresetAlphaAdditive ///< "Setup Alpha Additive": Source Alpha, One
};

std::vector<CParamChange> alphaPresetChanges(const CMaterialParams &params, TAlphaPreset preset);
void applyAlphaPreset(CMaterialParams &params, TAlphaPreset preset);

/// "Setup Texture Slots" presets: the values of the Setup Stage drop-down (iShader).
enum TStagePreset
{
	StagePresetSingleTexture = 1,
	StagePresetAddTwoTextures,
	StagePresetMulTwoTextures,
	StagePresetBlendTwoTextures,
	StagePresetBlendMask,
	StagePresetMixTwoTextures
};

/// The script's loadShader: disables every texture slot, then sets the fields of slots 1 and 2
/// the preset lists; every other field keeps its value. Returns no change for an unknown preset
/// beyond the slot disables, as the script does.
std::vector<CParamChange> stagePresetChanges(const CMaterialParams &params, sint32 preset);
void applyStagePreset(CMaterialParams &params, sint32 preset);

// ---------------------------------------------------------------------------------------------
// New material

/// A NeL material as the script creates it, in the current script version: the catalogue
/// defaults (the nlbp values are the initial values of the script's controls: ambient 63, diffuse
/// 127, specular 255, glossiness 10 %, opacity 100 %), the Normal shader with its derived flags,
/// and the "Single Texture" preset (on create).
CMaterialParams newMaterialParams(const std::string &name);

/// The parameters of the NeL Material that Convert to NeL Material makes over a Standard material, from the
/// parameters such a material is edited with (its ten basic values; its Diffuse map in texture slot 1 and its
/// Specular map in texture slot 2, each with the enable of its map slot; its Opacity map) and its opacity type
/// as the Standard material stores it (0 filter, 1 subtractive, 2 additive). The rules are those the NeL
/// Material script brings an older material up with (its "on create" and updateToVersion4):
/// - the ten values are kept, with their notes;
/// - texture slot 1 is the Diffuse map with the enable of its map slot. (The script takes that enable too, and
///   where it goes on to its preset of a single texture the preset switches the slot on again: the enable is kept
///   here, so that a map that is switched off stays off in the export.) A material without a Diffuse map has the
///   first slot of a new material;
/// - a Specular map that is there and switched on makes the shader Specular, with the map as texture slot 2,
///   switched on; else the shader is Normal and the material has no second texture;
/// - Alpha Blend is on when the opacity is below 100 % or the material has an Opacity map (switched on or not),
///   and the blend functions follow the opacity type (0: source alpha and inverse source alpha; 2: one and one;
///   another type keeps those of a new material);
/// - every other parameter is a new material's (newMaterialParams), and the material has no Opacity map slot.
/// \a scriptVersion is the script version of the material the file gets.
CMaterialParams standardToNelParams(const CMaterialParams &standard, sint32 opacityType, uint32 scriptVersion);

// ---------------------------------------------------------------------------------------------
// Enable state

struct CEnableState
{
	/// The control of the parameter accepts edits (false for parameters without a control). For a
	/// tTexture_N parameter: its map button.
	bool Enabled[ParamCount];
	/// The control of the parameter is shown (the self illumination colour or amount; parameters
	/// without a control are not).
	bool Visible[ParamCount];
	/// "Setup Blend", "Setup Additive" and "Setup Alpha Additive".
	bool AlphaPresets;
	/// "Setup Texture Slots" (the drop-down is the control of iShader).
	bool StagePresets;
	/// The "Vertex Program" drop-down of the Extended group (no parameter; it only offers
	/// "Disable", the vertex program is a node property).
	bool VertexProgram;
	/// Caption of the enable check box of each texture slot.
	std::string SlotCaption[NumTextureSlots];

	CEnableState();
};

/// Which controls are enabled for the current values. The flags derived from the shader type are
/// computed from iShaderType here, not read from the parameter set.
CEnableState enableState(const CMaterialParams &params);

/// Caption of the enable check box of a texture slot (0..7) under a shader type.
std::string slotCaption(sint32 shaderType, uint slot);

} /* namespace NLMTL */

#endif /* NLMTL_MATERIAL_LOGIC_H */

/* end of file */
