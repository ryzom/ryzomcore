/**
 * \file material_catalogue.h
 * \brief The one table that describes every parameter of the NeL Material script, and the fields
 * of a texmap in a texture slot; typed generic access to a CMaterialParams by catalogue id.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The rows follow nel_material.ms (script version 15): internal name, block, type, default,
 * range, label, rollout, drop-down items and the script version that added the parameter. The
 * positional parameter ids of a .max file are derived from the rows (declaration order within the
 * block, restricted to the parameters the file's script version has). The UI, the backends, the
 * JSON codec and the tests iterate this table; nothing else lists the parameters.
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

#ifndef NLMTL_MATERIAL_CATALOGUE_H
#define NLMTL_MATERIAL_CATALOGUE_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

#include "material_params.h"

namespace NLMTL {

// ---------------------------------------------------------------------------------------------
// Values

/// A small variant holding one parameter or texmap field value.
class CParamValue
{
public:
	enum TType
	{
		TypeNone,
		TypeBool,
		TypeInt,
		TypeFloat,
		TypeColor,
		TypeString
	};

	CParamValue()
	    : m_Type(TypeNone)
	    , m_Bool(false)
	    , m_Int(0)
	    , m_Float(0.f)
	{
	}
	static CParamValue fromBool(bool b);
	static CParamValue fromInt(sint32 i);
	static CParamValue fromFloat(float f);
	static CParamValue fromColor(const CColorF &c);
	static CParamValue fromString(const std::string &s);

	TType type() const { return m_Type; }
	bool asBool() const { return m_Bool; }
	sint32 asInt() const { return m_Int; }
	float asFloat() const { return m_Float; }
	const CColorF &asColor() const { return m_Color; }
	const std::string &asString() const { return m_String; }

	bool operator==(const CParamValue &o) const;
	bool operator!=(const CParamValue &o) const { return !(*this == o); }

	/// Readable form for messages ("true", "3", "0.5", "ff00ff", "\"file.tga\"").
	std::string toString() const;

private:
	TType m_Type;
	bool m_Bool;
	sint32 m_Int;
	float m_Float;
	CColorF m_Color;
	std::string m_String;
};

// ---------------------------------------------------------------------------------------------
// Script parameters

/// Parameter blocks of the NeL material, in reference order: the value is the index of the block
/// among the material's ParamBlock2 references (script version 12 and later).
enum TBlock
{
	BlockNlbp,
	BlockMain,
	BlockTextures,
	BlockSlot1,
	BlockSlot2,
	BlockSlot3,
	BlockSlot4,
	NumBlocks
};

/// Script parameter types (#boolean, #integer, #float, #percent, #color, #texturemap).
enum TParamType
{
	ParamBool,
	ParamInt,
	ParamFloat,
	/// Stored as a fraction (0..1), shown in percent (the range and default are fractions too).
	ParamPercent,
	ParamColor,
	/// A texmap reference: no scalar value, the content is the slot's texmap fields.
	ParamTexMap
};

/// Rollouts of the NeL Material script, in their order.
enum TRollout
{
	RolloutBasic, ///< "NeL Basic Parameters"
	RolloutMaterial, ///< "NeL Material"
	RolloutTextures, ///< "NeL Textures"
	RolloutSlot1, ///< "NeL Slot 1"
	RolloutSlot2,
	RolloutSlot3,
	RolloutSlot4,
	NumRollouts
};

enum TParamFlag
{
	/// Recomputed from iShaderType by the script; no control (see applyShaderType).
	FlagDerived = 0x01,
	/// The script declares no default; the catalogue default is the initial value of the control
	/// (nlbp) or false.
	FlagNoDeclaredDefault = 0x02,
	/// Not read by any exporter (iShader is the Setup Stage drop-down memory, bCalcWaterLightmap is
	/// exported nowhere).
	FlagNotExported = 0x04,
	/// The value is the 1-based index into Items.
	FlagDropDown = 0x08,
	/// A float parameter whose control is an integer spinner (fWaterHeightFactor).
	FlagIntegerSpinner = 0x10
};

struct CParamAccess;

/// One row of the parameter catalogue.
struct CParamInfo
{
	TParamId Id;
	/// Internal name in the script, also the key in the sidecar's nel_material_script object.
	std::string Name;
	TBlock Block;
	TParamType Type;
	/// The script's declared default (see FlagNoDeclaredDefault).
	CParamValue Default;
	/// Control range (spinners), in stored units; Step is the spinner scale.
	bool HasRange;
	float RangeMin, RangeMax, Step;
	/// Text of the control: its caption, or the text of the label control in front of it.
	std::string Label;
	/// Text that heads the row of the control when Label alone does not name it ("BumpMap Scale"
	/// for the "U" spinner), else "".
	std::string RowLabel;
	TRollout Rollout;
	/// Caption of the group box the control sits in, "" when none.
	std::string Group;
	/// Name of the script control bound to the parameter, "" when none.
	std::string Control;
	/// Tooltip shown on the control ("" when none).
	std::string Tooltip;
	/// Drop-down items (value v selects Items[v - 1]).
	std::vector<std::string> Items;
	/// Script version that added the parameter.
	uint32 Since;
	uint32 Flags;
	/// The value the headless exporter uses when the parameter is not a stored constant
	/// (controller-backed or absent): the material builder always read the parameters with these
	/// fallbacks, which differ from the script defaults in places.
	CParamValue ExportFallback;
	/// Texture slot (0..7) or combiner stage (0..3) the parameter belongs to, -1 for neither.
	sint Slot;

	const CParamAccess *Access;

	bool isDropDown() const { return (Flags & FlagDropDown) != 0; }
};

/// All parameter rows; index = TParamId.
const std::vector<CParamInfo> &paramCatalogue();
/// The row of a parameter. An id that names none (ParamCount: the Param of a key of another kind, which was
/// taken apart without asking its kind first) answers a row named "Unknown parameter". A row has a type, and this
/// one has that of a switch; it is in no block and no rollout and has no value to read or write (getParam gives
/// none, setParam refuses it). The log gets a warning, once per id.
const CParamInfo &paramInfo(TParamId id);
/// Look up a parameter by its internal name (exact case).
bool findParam(const std::string &name, TParamId &out);

/// Title of a rollout as the script shows it.
const char *rolloutTitle(TRollout rollout);
/// Name of a block as the script declares it ("nlbp", "main", "textures", "slot1".."slot4").
const char *blockName(TBlock block);
/// Name of a parameter type as the script writes it ("boolean", "integer", "float", "percent",
/// "color", "texturemap").
const char *paramTypeName(TParamType type);
/// Value type of a parameter of the given script type (TypeNone for texmaps).
CParamValue::TType valueTypeOf(TParamType type);

/// True for the script versions whose parameter ids this library knows (14 and 15).
bool hasParamTable(uint32 scriptVersion);
/// Positional id of a parameter in its block for a script version with a parameter table: the
/// index of the parameter among the parameters of its block that the version has, in declaration
/// order. -1 when the version does not have the parameter or has no table.
sint scriptParamId(TParamId id, uint32 scriptVersion);
/// Number of parameters of a block in a script version with a table (0 without a table).
uint scriptBlockParamCount(TBlock block, uint32 scriptVersion);

/// Typed generic access. getParam returns TypeNone for texmap parameters (use the texmap fields) and for an id
/// that names no parameter.
CParamValue getParam(const CMaterialParams &params, TParamId id);
/// Sets a parameter. The value type must match the parameter's (an Int is accepted for a Bool);
/// on a mismatch, or an id that names no parameter, nothing changes and err says why.
bool setParam(CMaterialParams &params, TParamId id, const CParamValue &value, std::string *err = nullptr);

// ---------------------------------------------------------------------------------------------
// Texmap fields (the content of a texture slot, tTexture_N)

enum TTexField
{
	TexFieldKind, ///< Int, TTexMapKind (Keywords for the JSON form)
	TexFieldClassName,
	TexFieldName,
	TexFieldFile,
	TexFieldMultiFile1, ///< ..TexFieldMultiFile8
	TexFieldCubeFile1 = TexFieldMultiFile1 + NumMultiBitmapFiles, ///< ..6, CTextureCube::TFace order
	TexFieldUOffset = TexFieldCubeFile1 + NumCubeFaces,
	TexFieldVOffset,
	TexFieldUTiling,
	TexFieldVTiling,
	TexFieldUAngle,
	TexFieldVAngle,
	TexFieldWAngle,
	TexFieldWrapU,
	TexFieldWrapV,
	TexFieldMapChannel,
	TexFieldCropApply,
	TexFieldCropU,
	TexFieldCropV,
	TexFieldCropW,
	TexFieldCropH,
	NumTexFields
};

struct CTexFieldAccess;

struct CTexFieldInfo
{
	TTexField Id;
	/// Key in the sidecar (lower camel case).
	std::string Name;
	CParamValue::TType Type;
	CParamValue Default;
	bool HasRange;
	float RangeMin, RangeMax, Step;
	std::string Label;
	/// TexFieldKind: the keyword of each TTexMapKind value.
	std::vector<std::string> Keywords;
	/// The animatable texture matrix coordinate of the field, -1 when none.
	sint TrackCoord;
	/// Read from files only (the class of an unsupported texmap).
	bool ReadOnly;

	const CTexFieldAccess *Access;
};

const std::vector<CTexFieldInfo> &texFieldCatalogue();
const CTexFieldInfo &texFieldInfo(TTexField id);
bool findTexField(const std::string &name, TTexField &out);
/// The field holding the value of an animatable coordinate.
TTexField texMatCoordField(TTexMatCoord coord);

CParamValue getTexField(const CTextureSlot &slot, TTexField id);
bool setTexField(CTextureSlot &slot, TTexField id, const CParamValue &value, std::string *err = nullptr);

// ---------------------------------------------------------------------------------------------
// Values of a material that is no NeL Material which no parameter of the script holds. They are
// not in the catalogue of parameters: nothing that goes through the parameters of the script
// (the blocks of a .max file, the JSON form, the build) meets them.

enum TStandardField
{
	StandardOpacityMapEnabled, ///< Bool: the enable of the Opacity map slot (CMaterialParams::OpacityMap)
	NumStandardFields
};

struct CStandardFieldInfo
{
	TStandardField Id;
	/// Name of the key ("standard.<field>").
	std::string Name;
	CParamValue::TType Type;
	std::string Label;
};

/// The row of a value. An id that names none answers a row named "Unknown value" whose value has no type, with a
/// warning in the log (as paramInfo).
const CStandardFieldInfo &standardFieldInfo(TStandardField id);
bool findStandardField(const std::string &name, TStandardField &out);
CParamValue getStandardField(const CMaterialParams &params, TStandardField id);
bool setStandardField(CMaterialParams &params, TStandardField id, const CParamValue &value, std::string *err = nullptr);

// ---------------------------------------------------------------------------------------------
// Addressing for edit commands: a parameter, a field of the texmap of a tTexture_N parameter, or a
// value of a material that is no NeL Material (TStandardField).

struct CParamKey
{
	/// ParamCount (no parameter of the script) for a key of a TStandardField.
	TParamId Param;
	/// NumTexFields for a script parameter; a field when Param is a tTexture_N parameter.
	TTexField Field;
	/// NumStandardFields for a key of the catalogue.
	TStandardField Standard;

	CParamKey()
	    : Param(P_bTwoSided)
	    , Field(NumTexFields)
	    , Standard(NumStandardFields)
	{
	}
	explicit CParamKey(TParamId param)
	    : Param(param)
	    , Field(NumTexFields)
	    , Standard(NumStandardFields)
	{
	}
	CParamKey(TParamId param, TTexField field)
	    : Param(param)
	    , Field(field)
	    , Standard(NumStandardFields)
	{
	}
	explicit CParamKey(TStandardField standard)
	    : Param(ParamCount)
	    , Field(NumTexFields)
	    , Standard(standard)
	{
	}
	bool isTexField() const { return Field != NumTexFields; }
	bool isStandardField() const { return Standard != NumStandardFields; }
	/// A parameter of the script itself (neither a texmap field nor a TStandardField): Param names a row of the
	/// catalogue.
	bool isParam() const { return Field == NumTexFields && Standard == NumStandardFields; }
	bool operator==(const CParamKey &o) const { return Param == o.Param && Field == o.Field && Standard == o.Standard; }
	bool operator!=(const CParamKey &o) const { return !(*this == o); }
	bool operator<(const CParamKey &o) const
	{
		if (Param != o.Param) return Param < o.Param;
		if (Field != o.Field) return Field < o.Field;
		return Standard < o.Standard;
	}
};

CParamValue getValue(const CMaterialParams &params, const CParamKey &key);
bool setValue(CMaterialParams &params, const CParamKey &key, const CParamValue &value, std::string *err = nullptr);
/// The name of a key: the parameter's, "<texmap parameter>.<field>", or "standard.<field>".
std::string paramKeyName(const CParamKey &key);
/// The key of such a name; false when there is none.
bool findParamKey(const std::string &name, CParamKey &out);
/// The type of the value of a key.
CParamValue::TType paramKeyValueType(const CParamKey &key);

/// One assignment of a preset or a shader change (see material_logic.h).
struct CParamChange
{
	CParamKey Key;
	CParamValue Value;

	CParamChange() { }
	CParamChange(const CParamKey &key, const CParamValue &value)
	    : Key(key)
	    , Value(value)
	{
	}
	bool operator==(const CParamChange &o) const { return Key == o.Key && Value == o.Value; }
};

/// Apply assignments in order (each must type-check, see setValue). False on the first failure.
bool applyChanges(CMaterialParams &params, const std::vector<CParamChange> &changes, std::string *err = nullptr);

// ---------------------------------------------------------------------------------------------
// Defaults (used by the constructors in material_params.cpp)

void applyCatalogueDefaults(CMaterialParams &params);
void applyTexMapDefaults(CTextureSlot &slot);
void applyStageDefaults(CStageParams &stage);

} /* namespace NLMTL */

#endif /* NLMTL_MATERIAL_CATALOGUE_H */

/* end of file */
