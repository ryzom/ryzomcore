/**
 * \file material_params.h
 * \brief The script-level state of one NeL material: every parameter of the NeL Material script
 * (blocks nlbp, main, textures, slot1..slot4) as plain typed data, the eight texture slots with
 * their texmaps, and the animation tracks of the texture matrix coordinates.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Values are stored as the .max file stores them: percent parameters as fractions (0..1),
 * colours as floats (0..1), drop-down parameters as the 1-based item index. The metadata of every
 * parameter (name, block, type, default, range, labels, version) is in material_catalogue.h; the
 * parameter ids (TParamId) are declared here so that the parameter set can carry notes by id.
 * Value semantics: copyable and comparable, the editor stores these in undo commands.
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

#ifndef NLMTL_MATERIAL_PARAMS_H
#define NLMTL_MATERIAL_PARAMS_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

namespace NLMTL {

/// Script version of the current NeL Material script (nel_material.ms).
const uint32 ScriptVersionCurrent = 15;
/// The previous version, kept as nel_material.ms.v14; the whole .max corpus is v14.
const uint32 ScriptVersion14 = 14;

/// Texture slots of the textures block (bEnableSlot_N, bTexGen_N, tTexture_N).
const uint NumTextureSlots = 8;
/// Combiner stages (blocks slot1..slot4); also the number of stages of a NeL material.
const uint NumStages = 4;
/// File names of a Nel Multi Bitmap texmap (bitmap1FileName..bitmap8FileName).
const uint NumMultiBitmapFiles = 8;
/// Faces of a cube map.
const uint NumCubeFaces = 6;

/// iShaderType values, as stored (1-based drop-down index).
enum TShaderType
{
	ShaderNormal = 1,
	ShaderBump = 2,
	ShaderUserColor = 3,
	ShaderLightMap = 4,
	ShaderSpecular = 5,
	ShaderWater = 6,
	ShaderPerPixelLighting = 7,
	ShaderPerPixelLightingNoSpec = 8
};

/// Catalogue id of every parameter of the NeL Material script, in the declaration order of the
/// current script. The values are only used in memory (files use the names): new parameters are
/// added in declaration order.
enum TParamId
{
	// nlbp
	P_bTwoSided,
	P_cAmbient,
	P_cDiffuse,
	P_pOpacity,
	P_cSpecular,
	P_pSpecularLevel,
	P_pGlossiness,
	P_cSelfIllumColor,
	P_pSelfIllumAmount,
	P_bUseSelfIllumColor,
	// main
	P_bLightMap,
	P_bUnlighted,
	P_bStainedGlassWindow,
	P_bAlphaTest,
	P_bForceZWrite,
	P_bForceNoZWrite,
	P_bWater,
	P_bWaterUseSceneEnvMapAbove,
	P_bWaterUseSceneEnvMapUnder,
	P_fBumpUScale,
	P_fBumpVScale,
	P_fBumpUSpeed,
	P_fBumpVSpeed,
	P_fDisplaceMapUScale,
	P_fDisplaceMapVScale,
	P_fDisplaceMapUSpeed,
	P_fDisplaceMapVSpeed,
	P_fWaterHeightFactor,
	P_iWaterPoolID,
	P_bCalcWaterLightmap,
	P_bEnableWaterSplash,
	P_bWaterRealtimeReflection,
	P_bWaterEnvMapCalcReflectivity,
	P_fWaterFresnelBias,
	P_fWaterFresnelScale,
	P_fWaterFresnelPower,
	P_bColorVertex,
	P_bAlphaVertex,
	P_iAlphaVertexChannel,
	P_bAlphaBlend,
	P_iBlendSrcFunc,
	P_iBlendDestFunc,
	P_iShader,
	P_fZBias,
	P_iLightMapChannel,
	P_iShaderType,
	P_bUserColor,
	P_bSpecular,
	P_bNormalShader,
	P_bPerPixelLightingShader,
	P_cUserColor,
	P_bExportTextureMatrix,
	// textures
	P_bEnableSlot_1,
	P_bTexGen_1 = P_bEnableSlot_1 + NumTextureSlots,
	P_tTexture_1 = P_bTexGen_1 + NumTextureSlots,
	// slot1..slot4: NumStageParams parameters per stage, in TStageField order
	P_cConstant_1 = P_tTexture_1 + NumTextureSlots,
	ParamCount = P_cConstant_1 + NumStages * 19
};

/// Parameters per combiner stage block (TStageField count, checked in material_params.cpp).
const uint NumStageParams = 19;

/// Parameters of one combiner stage (block slotN), in declaration order.
enum TStageField
{
	StageConstant,
	StageRgbOperation,
	StageRgbBlendSource,
	StageRgbArg0,
	StageRgbArg1,
	StageRgbArg2,
	StageRgbArg0Operand,
	StageRgbArg1Operand,
	StageRgbArg2Operand,
	StageAlphaOperation,
	StageAlphaBlendSource,
	StageAlphaArg0,
	StageAlphaArg1,
	StageAlphaArg2,
	StageAlphaArg0Operand,
	StageAlphaArg1Operand,
	StageAlphaArg2Operand,
	StageTextureShader,
	StageConstantAlpha,
	NumStageFields
};

/// bEnableSlot_N, bTexGen_N, tTexture_N of slot index 0..7, and the parameter of a stage 0..3.
inline TParamId enableSlotParam(uint slot) { return (TParamId)(P_bEnableSlot_1 + slot); }
inline TParamId texGenParam(uint slot) { return (TParamId)(P_bTexGen_1 + slot); }
inline TParamId textureParam(uint slot) { return (TParamId)(P_tTexture_1 + slot); }
inline TParamId stageParam(uint stage, TStageField field) { return (TParamId)(P_cConstant_1 + stage * NumStageFields + field); }

/// An RGB colour as the file stores it (floats, 0..1 for authored colours).
struct CColorF
{
	float R, G, B;

	CColorF()
	    : R(0.f)
	    , G(0.f)
	    , B(0.f)
	{
	}
	CColorF(float r, float g, float b)
	    : R(r)
	    , G(g)
	    , B(b)
	{
	}
	bool operator==(const CColorF &o) const { return R == o.R && G == o.G && B == o.B; }
	bool operator!=(const CColorF &o) const { return !(*this == o); }
};

/// One key of a float track: time in ticks (4800 per second) and value.
struct CTrackKey
{
	sint32 Time;
	float Value;

	CTrackKey()
	    : Time(0)
	    , Value(0.f)
	{
	}
	CTrackKey(sint32 time, float value)
	    : Time(time)
	    , Value(value)
	{
	}
	bool operator==(const CTrackKey &o) const { return Time == o.Time && Value == o.Value; }
};

/// Animation of one float parameter. Linear tracks are editable; the keys of other controller
/// kinds are kept as information (values at the key times, tangents not represented).
struct CParamTrack
{
	enum TInterpolation
	{
		Linear,
		Bezier,
		Other
	};

	TInterpolation Interpolation;
	std::vector<CTrackKey> Keys;
	/// Time range of the controller in ticks, when the file stores one.
	bool HasRange;
	sint32 RangeBegin, RangeEnd;
	/// Class of the controller when Interpolation is Other.
	std::string ControllerClass;
	/// The keys kept here do not give the value of the coordinate at the time of its file, which the slot holds: the file
	/// was saved at another time than tick 0, or the value at tick 0 is on the curve between two keys or on a repeat
	/// of them (trackValueAtFileTime gives none then)
	bool AtTime;

	CParamTrack()
	    : Interpolation(Linear)
	    , HasRange(false)
	    , RangeBegin(0)
	    , RangeEnd(0)
	    , AtTime(false)
	{
	}
	bool empty() const { return Keys.empty() && Interpolation == Linear && !HasRange && ControllerClass.empty() && !AtTime; }
	bool operator==(const CParamTrack &o) const;
	bool operator!=(const CParamTrack &o) const { return !(*this == o); }
};

/// What sits in a texture slot.
enum TTexMapKind
{
	TexMapNone,
	TexMapBitmap,
	TexMapMultiBitmap,
	/// A cube map from six bitmap files (the reference exporter's Reflect/Refract and Composite
	/// cube maps). The .max reader of the headless exporter reads the Reflect/Refract; it does not
	/// decode the Composite yet.
	TexMapCube,
	/// A texmap class the exporter does not build (no texture, see ClassName).
	TexMapUnsupported,
	NumTexMapKinds
};

/// The texture matrix coordinates that can be animated per stage (runtime track names UTrans,
/// VTrans, UScale, VScale, WRot).
enum TTexMatCoord
{
	TexMatUOffset,
	TexMatVOffset,
	TexMatUTiling,
	TexMatVTiling,
	TexMatWAngle,
	NumTexMatCoords
};

/// Who holds, in a .max file, the map a texture slot's placement is read from.
enum TMapHolder
{
	/// Not read from a .max file, or not looked at.
	MapHolderNotKnown,
	/// A Standard material holds it too: the Standard material under the NeL Material has, in its map list, the same
	/// map (the script gives it the map of texture slot 1 as its Diffuse map) or a map of its own with the same
	/// placement object; or the map is the Diffuse map of a Standard material that is under no NeL Material.
	MapHolderStandardToo,
	/// The texture slot of the NeL Material alone: the maps of the Standard material under it have other placement
	/// objects (a copy with the same values is another object), or it has no map. The shapes of the original
	/// exports are without the placement of such a map (see readUVGen of the .max exporters); the export
	/// writes it as the file has it, like any other.
	MapHolderSlotAlone
};

/// What a .max file says of the map of a texture slot and of its placement beside the parameters: facts for the
/// messages of the export and of the editor, and for the counts of a scan of the corpus. They are no
/// parameters: CTextureSlot::operator== does not compare them, and no writer writes them.
struct CTextureSlotFacts
{
	TMapHolder MapHolder;
	/// With MapHolderStandardToo: every map slot of the Standard material that holds the map, or its placement, is
	/// switched off. (Whether the reference exporter plugin has the placement of such a map is not measured.)
	bool StandardMapOff;
	/// The settings of the placement beside its coordinates that the export leaves out as the reference exporter
	/// plugin does (a mirror, an Environ map with its mapping and axes, a Texture map on another mapping than its
	/// map channel): the map is exported on its map channel with its coordinates alone, by both. Named for a
	/// message ("U mirror, Environ mapping (screen)"), a note of the build, not a warning (CBuildReport::Notes);
	/// empty when there is none.
	std::string UnreadPlacement;
	/// Those the reference exporter plugin puts into the texture coordinates and this export does not (real-world
	/// scale, other UVW axes than UV on a Texture map); empty when there is none, as for every map of the corpus.
	std::string UnreadUnlikeReference;
	/// Those of which it is not measured what the reference exporter plugin makes (noise, show map on back off,
	/// bit 29 of the flags); empty when there is none.
	std::string UnreadNotKnown;
	/// The coordinates a controller drives whose value at the time of the file was read into the slot, named for a
	/// message ("U angle (Bezier Float, 0.25 at frame 0)"); empty when there is none. These are the coordinates the slot
	/// has no track for (the U and V angle), those whose controller has no key (its value is the one it stores), and in a
	/// file saved at another time than tick 0 every one (CParamTrack::AtTime): in a file saved at tick 0 a coordinate
	/// with keys keeps its stored value in the slot, its keys are the track of the slot, and the build takes its value at
	/// frame 0 from them (NLMTL::placementAtFileTime).
	std::string AnimatedRead;
	/// The coordinates a controller drives that the reader does not evaluate (the slot keeps their default), named
	/// for a message ("U angle (TCB Float)"); empty when there is none.
	std::string AnimatedNotRead;

	CTextureSlotFacts()
	    : MapHolder(MapHolderNotKnown)
	    , StandardMapOff(false)
	{
	}
};

/// One of the eight texture slots: the textures block flags and the texmap in the slot.
struct CTextureSlot
{
	// textures block
	bool Enabled; ///< bEnableSlot_N
	bool TexGen; ///< bTexGen_N

	// texmap
	TTexMapKind Kind;
	std::string ClassName; ///< class of an unsupported texmap (class id and display name)
	std::string Name; ///< texmap name
	std::string File; ///< bitmap file as authored; for a multi bitmap the preview file (not exported)
	std::string MultiFiles[NumMultiBitmapFiles]; ///< multi bitmap files as authored, empty when unset
	std::string CubeFiles[NumCubeFaces]; ///< cube faces in NL3D::CTextureCube::TFace order

	// placement (Coordinates rollout of the texmap)
	float UOffset, VOffset;
	float UTiling, VTiling;
	float UAngle, VAngle, WAngle; ///< radians
	bool WrapU, WrapV;
	sint32 MapChannel;

	// crop of the bitmap (applied to the exported UVs when CropApply)
	bool CropApply;
	float CropU, CropV, CropW, CropH;

	/// Animation of the texture matrix coordinates.
	CParamTrack Tracks[NumTexMatCoords];

	/// What the .max file says of the map beside these parameters (not compared, see CTextureSlotFacts).
	CTextureSlotFacts Facts;

	CTextureSlot();
	/// Clear the texmap (kind none, placement and crop at their defaults, no tracks, no facts); the
	/// textures block flags stay.
	void resetTexMap();
	bool operator==(const CTextureSlot &o) const;
	bool operator!=(const CTextureSlot &o) const { return !(*this == o); }
};

/// A map slot of a Standard material that no texture slot of the script mirrors (the Opacity map). The
/// export's Standard path reads of it only that there is a map, enabled; a material that is no NeL Material
/// (Kind MaterialOther) says here what its slot holds. A NeL Material has no such slot: the state stays
/// empty.
struct CStandardMap
{
	bool Present; ///< the slot holds a map
	bool Enabled; ///< the enable of the slot, as stored (a slot may be enabled without a map)
	std::string ClassName; ///< the class of the map, as the file names it
	std::string Name; ///< the name of the map

	CStandardMap();
	bool operator==(const CStandardMap &o) const;
	bool operator!=(const CStandardMap &o) const { return !(*this == o); }
};

/// Parameters of one combiner stage (block slotN); drop-down values as stored (1-based).
struct CStageParams
{
	CColorF cConstant;
	sint32 iRgbOperation;
	sint32 iRgbBlendSource;
	sint32 iRgbArg0;
	sint32 iRgbArg1;
	sint32 iRgbArg2;
	sint32 iRgbArg0Operand;
	sint32 iRgbArg1Operand;
	sint32 iRgbArg2Operand;
	sint32 iAlphaOperation;
	sint32 iAlphaBlendSource;
	sint32 iAlphaArg0;
	sint32 iAlphaArg1;
	sint32 iAlphaArg2;
	sint32 iAlphaArg0Operand;
	sint32 iAlphaArg1Operand;
	sint32 iAlphaArg2Operand;
	sint32 iTextureShader;
	sint32 iConstantAlpha;

	CStageParams();
	bool operator==(const CStageParams &o) const;
	bool operator!=(const CStageParams &o) const { return !(*this == o); }
};

/// How a parameter that a note marks is held in the file (CParamNote::Kind): what a reader of the
/// notes tests, whatever their text says.
enum TParamNoteKind
{
	/// Driven by a controller whose value at the time of the file is read: that value is used.
	NoteControllerRead,
	/// Driven by a controller that is not read: the exporter uses its fallback value.
	NoteControllerNotRead,
	/// Not stored in the file: the exporter uses its fallback value.
	NoteNotStored,
	/// Another remark.
	NoteOther
};

/// A read-only remark about one parameter, set when the parameter was read from a file: the
/// parameter is controller-backed (animated) or not stored, and the value shown is the one the
/// exporter uses.
struct CParamNote
{
	TParamId Param;
	std::string Text;
	TParamNoteKind Kind;

	CParamNote()
	    : Param(P_bTwoSided)
	    , Kind(NoteOther)
	{
	}
	CParamNote(TParamId param, const std::string &text, TParamNoteKind kind = NoteOther)
	    : Param(param)
	    , Text(text)
	    , Kind(kind)
	{
	}
	bool operator==(const CParamNote &o) const { return Param == o.Param && Text == o.Text && Kind == o.Kind; }
};

/// What kind of material the parameter set describes.
enum TMaterialKind
{
	/// A NeL Material: every field below is meaningful.
	MaterialNel,
	/// A material of another class (the exporter's Standard material path), or a NeL Material whose
	/// values are not read; the fields are not used, the material is shown read-only.
	MaterialOther
};

/**
 * The script-level state of one NeL material. A default constructed set holds the catalogue
 * defaults (the script's declared defaults, and for the nlbp block, which declares none, the
 * initial values of the script's controls). A new material as the script creates it is
 * NLMTL::newMaterialParams() (material_logic.h).
 */
class CMaterialParams
{
public:
	TMaterialKind Kind;
	/// Script version of the material (the version its parameter ids were read with).
	uint32 Version;
	std::string Name;

	// nlbp
	bool bTwoSided;
	CColorF cAmbient;
	CColorF cDiffuse;
	float pOpacity;
	CColorF cSpecular;
	float pSpecularLevel;
	float pGlossiness;
	CColorF cSelfIllumColor;
	float pSelfIllumAmount;
	bool bUseSelfIllumColor;

	// main
	bool bLightMap;
	bool bUnlighted;
	bool bStainedGlassWindow;
	bool bAlphaTest;
	bool bForceZWrite;
	bool bForceNoZWrite;
	bool bWater;
	bool bWaterUseSceneEnvMapAbove;
	bool bWaterUseSceneEnvMapUnder;
	float fBumpUScale;
	float fBumpVScale;
	float fBumpUSpeed;
	float fBumpVSpeed;
	float fDisplaceMapUScale;
	float fDisplaceMapVScale;
	float fDisplaceMapUSpeed;
	float fDisplaceMapVSpeed;
	float fWaterHeightFactor;
	sint32 iWaterPoolID;
	bool bCalcWaterLightmap;
	bool bEnableWaterSplash;
	bool bWaterRealtimeReflection;
	bool bWaterEnvMapCalcReflectivity;
	float fWaterFresnelBias;
	float fWaterFresnelScale;
	float fWaterFresnelPower;
	bool bColorVertex;
	bool bAlphaVertex;
	sint32 iAlphaVertexChannel;
	bool bAlphaBlend;
	sint32 iBlendSrcFunc;
	sint32 iBlendDestFunc;
	sint32 iShader;
	float fZBias;
	sint32 iLightMapChannel;
	sint32 iShaderType;
	bool bUserColor;
	bool bSpecular;
	bool bNormalShader;
	bool bPerPixelLightingShader;
	CColorF cUserColor;
	bool bExportTextureMatrix;

	// textures
	CTextureSlot Slots[NumTextureSlots];

	// slot1..slot4
	CStageParams Stages[NumStages];

	/// The Opacity map slot of a material that is no NeL Material (see CStandardMap); no parameter of
	/// the script, so not in the catalogue: its enable is the key CParamKey(StandardOpacityMapEnabled).
	CStandardMap OpacityMap;

	/// Remarks about parameters read from a file (see CParamNote).
	std::vector<CParamNote> Notes;

	CMaterialParams();

	bool operator==(const CMaterialParams &o) const;
	bool operator!=(const CMaterialParams &o) const { return !(*this == o); }

	/// False when a note says the parameter is not a stored constant.
	bool isConstant(TParamId param) const;
	void addNote(TParamId param, const std::string &text, TParamNoteKind kind = NoteOther) { Notes.push_back(CParamNote(param, text, kind)); }
};

} /* namespace NLMTL */

#endif /* NLMTL_MATERIAL_PARAMS_H */

/* end of file */
