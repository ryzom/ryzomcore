/**
 * \file max_material_edit.h
 * \brief Typed in-place edits of existing material objects of a parsed .max scene: NeL material
 * parameters by script name, texture slot references, bitmap texmap paths, texture placements,
 * On/Off controllers.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Every edit changes only the bytes it is about and keeps the layout the files store (corpus
 * census of the graphics repository, pipeline_max_corpus_test --mtl-census). No edit creates or
 * deletes a scene object; the ones that would need to are refused with a message that says so.
 * Valid between a parse of the scene and the next clean (CMaxDocument re-parses after a save:
 * look objects up again, do not keep typed views across a save).
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef PIPELINE_MAX_EXPORT_COMMON_MAX_MATERIAL_EDIT_H
#define PIPELINE_MAX_EXPORT_COMMON_MAX_MATERIAL_EDIT_H

#include <nel/misc/types_nl.h>
#include <nel/misc/class_id.h>

#include <string>
#include <utility>
#include <vector>

namespace PIPELINE {
namespace MAX {
class CSceneClass;
class CConfig;
struct SScriptClassDef;
namespace BUILTIN {
class CReferenceMaker;
class CParamBlock;
class CParamBlock2;
}
}
}

namespace PMAXMTL {

extern const NLMISC::CClassId CLASSID_NEL_MATERIAL; // the NeL Material script, superclass 0xc00
extern const NLMISC::CClassId CLASSID_NEL_MULTI_BITMAP; // the NeL Multi Bitmap script, superclass 0xc10
extern const NLMISC::CClassId CLASSID_BITMAP_TEX; // (0x240, 0), superclass 0xc10
extern const NLMISC::CClassId CLASSID_UVGEN; // StdUVGen "Placement" (0x100, 0), superclass 0xc20
extern const NLMISC::CClassId CLASSID_STDMAT2; // the Standard material (0x2, 0), superclass 0xc00
extern const NLMISC::CClassId CLASSID_BLINN; // its Blinn shader (0x38, 0)
extern const NLMISC::CClassId CLASSID_MULTI_MTL; // Multi/Sub-Object (0x200, 0), superclass 0xc00
extern const uint32 CLASSID_A_ON_OFF; // part A of the On/Off controller class id
const uint32 SCLASS_MATERIAL = 0x00000c00;
const uint32 SCLASS_TEXMAP = 0x00000c10;
const uint32 SCLASS_UVGEN = 0x00000c20;
const uint32 SCLASS_PBLOCK2 = 0x00000082;

bool isNelMaterial(const PIPELINE::MAX::CSceneClass *sc);
/// The Standard material a NeL material extends (its reference 0), NULL when absent
PIPELINE::MAX::CSceneClass *nelMaterialDelegate(PIPELINE::MAX::BUILTIN::CReferenceMaker *nelMaterial);
/// The script version and block count of a scripted object (its 0x0010 chunk)
bool scriptVersion(const PIPELINE::MAX::CSceneClass *sc, uint32 &version, uint32 &blockCount);

// ---------------------------------------------------------------------------------------------
// Blocks of scripted objects

/// The blocks of a scripted object against its stored definition: each block at its reference
/// index, with its header, its block id, its declared parameter count, and records whose ids are
/// in the block and whose types are those of the definition's keywords. False with why otherwise.
bool checkScriptedBlocks(PIPELINE::MAX::BUILTIN::CReferenceMaker *obj, const PIPELINE::MAX::SScriptClassDef &def, std::string &why);
/// The ParamBlock2 references of an object that hold a declared count or a record, in reference
/// order: the blocks the exporters read by position.
std::vector<PIPELINE::MAX::BUILTIN::CParamBlock2 *> positionalBlocks(PIPELINE::MAX::BUILTIN::CReferenceMaker *obj);
/// The first count blocks of the stored definition are the first count positional blocks of the
/// object (the order a reader by position sees them in); false with why naming the first that is not.
bool checkPositionalBlocks(PIPELINE::MAX::BUILTIN::CReferenceMaker *obj, const PIPELINE::MAX::SScriptClassDef &def, uint count, std::string &why);

/// A parameter where a reader expects it: the index of its block in the definition and its id.
struct SExpectedParam
{
	std::string Name;
	uint Block;
	uint16 Id;
};
/// The stored definition puts every parameter where the reader expects it; false with why at the
/// first that it does not.
bool checkDefinitionIds(const PIPELINE::MAX::SScriptClassDef &def, const std::vector<SExpectedParam> &expected, std::string &why);

// ---------------------------------------------------------------------------------------------
// Scripted plugin parameters by name

/// The definition of the NeL Material script the file was saved with (Config stream). Every
/// file with a NeL material in the graphics repository stores it.
bool nelMaterialDefinition(const PIPELINE::MAX::CConfig &config, PIPELINE::MAX::SScriptClassDef &out, std::string &err);
/// The definition of the NeL Multi Bitmap script the file was saved with.
bool nelMultiBitmapDefinition(const PIPELINE::MAX::CConfig &config, PIPELINE::MAX::SScriptClassDef &out, std::string &err);

/// Resolve a script parameter name on a scripted object: the ParamBlock2 that holds it (the
/// object's reference at the block's reference index, checked against the stored block id) and
/// the parameter id. False with err set when the name is unknown or the block is missing.
bool findScriptParam(PIPELINE::MAX::BUILTIN::CReferenceMaker *obj, const PIPELINE::MAX::SScriptClassDef &def, const std::string &name,
    PIPELINE::MAX::BUILTIN::CParamBlock2 *&pb2, uint16 &id, std::string &err);

// ---------------------------------------------------------------------------------------------
// NeL material texture slots

/// The texmap in tTexture_<slot + 1> (slot 0..7), NULL when empty or on error (err set).
PIPELINE::MAX::BUILTIN::CReferenceMaker *nelTexture(PIPELINE::MAX::BUILTIN::CReferenceMaker *nelMaterial, const PIPELINE::MAX::SScriptClassDef &def, uint slot, std::string &err);
/// Point tTexture_<slot + 1> at an existing texmap of the same scene, or clear it (texmap
/// NULL). Only the reference slot of the textures block changes: the record stays (all eight
/// are stored, empty or not), the reference chunk is rebuilt in the form it was read (0x2035
/// pairs or the 0x2034 array). The enable flag and the Standard delegate are not touched.
bool setNelTexture(PIPELINE::MAX::BUILTIN::CReferenceMaker *nelMaterial, const PIPELINE::MAX::SScriptClassDef &def, uint slot,
    PIPELINE::MAX::BUILTIN::CReferenceMaker *texmap, std::string &err);
/// Whether setNelTexture can write the slot (the record is a texmap reference and the block stores
/// a reference chunk): the block and the reference slot of the record.
bool nelTextureReference(PIPELINE::MAX::BUILTIN::CReferenceMaker *nelMaterial, const PIPELINE::MAX::SScriptClassDef &def, uint slot,
    PIPELINE::MAX::BUILTIN::CParamBlock2 *&block, sint &refSlot, std::string &err);

// ---------------------------------------------------------------------------------------------
// The objects of a texmap, as the exporter's extraction finds them

enum TTexmapKind
{
	TexmapBitmap,
	TexmapMultiBitmap,
	TexmapOther
};

struct STexmapParts
{
	PIPELINE::MAX::CSceneClass *Texmap;
	TTexmapKind Kind;
	/// The bitmap texmap with the path, the crop and the placement: the texmap itself, or the first
	/// reference of a NeL Multi Bitmap that is a bitmap texmap
	PIPELINE::MAX::CSceneClass *Bitmap;
	/// The bitmap's first ParamBlock2 with content (bmtex_params)
	PIPELINE::MAX::BUILTIN::CParamBlock2 *BitmapParams;
	/// The bitmap's first reference of the placement superclass
	PIPELINE::MAX::CSceneClass *Placement;
	/// A NeL Multi Bitmap's first ParamBlock2 whose parameter 0 is a string: its file names
	PIPELINE::MAX::BUILTIN::CParamBlock2 *MultiParams;
	STexmapParts()
	    : Texmap(nullptr)
	    , Kind(TexmapOther)
	    , Bitmap(nullptr)
	    , BitmapParams(nullptr)
	    , Placement(nullptr)
	    , MultiParams(nullptr)
	{
	}
};

STexmapParts texmapParts(PIPELINE::MAX::CSceneClass *texmap);
/// Every object an edit of the texmap's values writes (beside the texmap itself), each with the
/// one object that holds it: the bitmap of a NeL Multi Bitmap, its block of file names, the
/// bitmap's parameter block, the placement, the placement's parameter block and its controllers.
void texmapEditedObjects(const STexmapParts &parts, std::vector<std::pair<PIPELINE::MAX::CSceneClass *, PIPELINE::MAX::CSceneClass *>> &objectAndOwner);

// ---------------------------------------------------------------------------------------------
// Bitmap texmap path

enum TBitmapPathLayout
{
	/// The path is stored in the bitmap texmap's PBBitmap container (parameter 13): children
	/// 0x1201 (bitmap info, 70 bytes, holds no file name), 0x1230 (the path, UTF-16, no
	/// terminator), 0x1240 (device name) and rarely 0x1220. Readable and writable.
	BitmapPathInline,
	/// The container holds an asset reference (0x1260 child) and the path lives in a separate
	/// asset stream (files of the 2010 file format): not decoded, not writable.
	BitmapPathAsset,
	/// The texmap has no stored path (no container, or no 0x1230 child): adding one is a
	/// structural edit.
	BitmapPathNone,
	/// Anything else: not writable.
	BitmapPathUnknown
};

/// The layout of a bitmap texmap's path; why explains anything but BitmapPathInline.
TBitmapPathLayout bitmapPathLayout(PIPELINE::MAX::CSceneClass *bitmapTex, std::string &why);
/// The path (UTF-8) of a BitmapPathInline texmap; false with err set otherwise.
bool getBitmapPath(PIPELINE::MAX::CSceneClass *bitmapTex, std::string &utf8Path, std::string &err);
/// Rewrite the path of a BitmapPathInline texmap. The legacy file name parameter 16 is
/// rewritten too when it held the same path (as the file stored them together); when it held
/// another value or is null it is left as it was. A non-ASCII path cannot go into parameter 16
/// (8-bit text of an unrecorded code page): such a path is refused when parameter 16 would need
/// it. Refused for any other layout.
bool setBitmapPath(PIPELINE::MAX::CSceneClass *bitmapTex, const std::string &utf8Path, std::string &err);
/// The PBBitmap path child (0x1230) bytes, for undo; NULL when not inline.
const std::vector<uint8> *bitmapPathBytes(PIPELINE::MAX::CSceneClass *bitmapTex);
/// The legacy file name parameter (16) of a bitmap texmap as stored (8-bit bytes); false when the
/// texmap stores none as a constant string.
bool getBitmapLegacyFileName(PIPELINE::MAX::CSceneClass *bitmapTex, std::string &bytes);
/// The exporter reads the path where setBitmapPath writes it: child 1 of the first 0x0003
/// container of the bitmap's first ParamBlock2 that has one is the 0x1230 child of its PBBitmap.
bool bitmapPathReadWhereWritten(PIPELINE::MAX::CSceneClass *bitmapTex, std::string &why);
/// Whether setBitmapPath takes the path (the layout, valid UTF-8 without NUL, the legacy file name
/// rule); false with why.
bool checkBitmapPath(PIPELINE::MAX::CSceneClass *bitmapTex, const std::string &utf8Path, std::string &why);

/**
 * \brief CBitmapCrop
 * The crop of a bitmap texmap in its bmtex_params block: parameters 0 to 3 (U, V, width, height,
 * floats) and 6 (apply, a boolean or an integer). Inline constants only.
 */
class CBitmapCrop
{
public:
	enum TValue
	{
		CropU = 0,
		CropV = 1,
		CropW = 2,
		CropH = 3
	};
	explicit CBitmapCrop(PIPELINE::MAX::BUILTIN::CParamBlock2 *bitmapParams);
	bool canSetValue(TValue v, std::string &why) const;
	bool setValue(TValue v, float value, std::string &err);
	bool canSetApply(std::string &why) const;
	bool setApply(bool apply, std::string &err);

private:
	PIPELINE::MAX::BUILTIN::CParamBlock2 *m_Block;
};

// ---------------------------------------------------------------------------------------------
// NeL Multi Bitmap file names

/// File name k (0..7) of a NeL Multi Bitmap: bitmap<k+1>FileName by name through the stored
/// definition, which must be parameter k of the block the exporter reads (parts.MultiParams), as a
/// constant string. Only 7-bit ASCII is written (the strings are 8-bit text of a code page the file
/// does not record); canSetMultiBitmapFile says why a name cannot be written.
bool canSetMultiBitmapFile(const STexmapParts &parts, const PIPELINE::MAX::SScriptClassDef &def, uint k, const std::string &utf8, std::string &why);
bool setMultiBitmapFile(const STexmapParts &parts, const PIPELINE::MAX::SScriptClassDef &def, uint k, const std::string &utf8, std::string &err);

// ---------------------------------------------------------------------------------------------
// Texture placement (StdUVGen)

/**
 * \brief CUVGenPlacement
 * Typed access to an existing texture placement object: the flags dword 0x9002 (bit 0 U wrap,
 * bit 1 V wrap, other bits kept), the map channel 0x900b, and the old-style ParamBlock values on
 * its reference 0 (0 U offset, 1 V offset, 2 U tiling, 3 V tiling, 4 U angle, 5 V angle, 6 W
 * angle; angles in radians). An animated value is a controller (Linear or Bezier Float in the
 * corpus) and is not written here.
 */
class CUVGenPlacement
{
public:
	enum TCoord
	{
		UOffset = 0,
		VOffset = 1,
		UTiling = 2,
		VTiling = 3,
		UAngle = 4,
		VAngle = 5,
		WAngle = 6
	};

	explicit CUVGenPlacement(PIPELINE::MAX::CSceneClass *uvgen);
	/// The placement of a bitmap texmap (its reference 0), or of a NeL Multi Bitmap's delegate
	/// bitmap texmap. NULL when there is none.
	static PIPELINE::MAX::CSceneClass *ofTexmap(PIPELINE::MAX::CSceneClass *texmap);

	/// True when the object is a placement with both chunks and its parameter block
	bool valid() const;
	inline PIPELINE::MAX::CSceneClass *object() const { return m_Object; }

	bool flags(uint32 &out) const;
	bool wrapU() const;
	bool wrapV() const;
	bool setWrap(bool u, bool v, std::string &err);
	bool mapChannel(sint32 &out) const;
	/// Whether the map channel chunk is stored and takes channel (0 to 99)
	bool canSetMapChannel(sint32 channel, std::string &why) const;
	bool setMapChannel(sint32 channel, std::string &err);

	bool isAnimated(TCoord c) const;
	/// The controller of an animated value, NULL for a constant one
	PIPELINE::MAX::BUILTIN::CReferenceMaker *controller(TCoord c) const;
	/// A constant value; false for an animated or absent one
	bool value(TCoord c, float &out) const;
	bool setValue(TCoord c, float v, std::string &err);
	/// Whether setValue takes a value for the coordinate (stored as a constant float)
	bool canSetValue(TCoord c, std::string &why) const;

	/// The coordinates the texture matrix animation uses, in its order: U offset, V offset, U
	/// tiling, V tiling, W angle (i = 0..4).
	static TCoord animatableCoord(uint i);
	/// Whether the keys of an animated coordinate can be replaced: a Linear Float controller with
	/// keys drives it, the new keys (at least one) are in strictly increasing time, and the range is
	/// given as it will be written (the span of the keys, or none when the controller stores none).
	bool canSetKeys(TCoord c, const std::vector<sint32> &times, bool hasRange, sint32 rangeBegin, sint32 rangeEnd, std::string &why) const;
	bool setKeys(TCoord c, const std::vector<sint32> &times, const std::vector<float> &values, std::string &err);

private:
	PIPELINE::MAX::CSceneClass *m_Object;
	PIPELINE::MAX::BUILTIN::CParamBlock *m_Block;
};

// ---------------------------------------------------------------------------------------------
// On/Off controller (boolean flags)

/**
 * \brief COnOffController
 * The On/Off controller that animates boolean parameters (the derived flags and
 * bExportTextureMatrix of NeL materials). Chunks: 0x0130 = key count, then per key 0x0100 =
 * toggle time (ticks) and 0x0110 = key flags, then 0x0140 = the state before the first key. The
 * value toggles at each key. Most of them have no key: the parameter is then the constant
 * initial state.
 */
class COnOffController
{
public:
	explicit COnOffController(PIPELINE::MAX::CSceneClass *ctrl);
	/// True when the object is an On/Off controller with the layout above
	bool valid() const;

	bool initialState() const;
	std::vector<sint32> toggleTimes() const;
	/// The state at a time: the initial state toggled by every key at or before it
	bool stateAt(sint32 tick) const;

	bool setInitialState(bool state, std::string &err);
	/// Make the state at tick 0 the given one: the state before the first toggle flips when it
	/// differs; the toggle times stay (the states between later toggles flip with it).
	bool setStateAt0(bool state, std::string &err);
	/// Replace the toggle times (strictly increasing). Existing keys keep their flags; added
	/// keys get flags 0, the value of unselected keys.
	bool setToggleTimes(const std::vector<sint32> &times, std::string &err);

private:
	PIPELINE::MAX::CSceneClass *m_Object;
};

// ---------------------------------------------------------------------------------------------
// Float controllers (Linear Float, Bezier Float) at tick 0

/// Whether setFloatControllerAt0 can give the controller a value at tick 0: one without keys has a
/// 4-byte value of its own; with keys, tick 0 is on a key, before the first or after the last (that
/// key holds the value); between two keys the value is interpolated and cannot be set. A Linear
/// Float controller's keys are written as a whole, which sets its range to their span: a range
/// that is not their span is refused.
bool canSetFloatControllerAt0(PIPELINE::MAX::CSceneClass *controller, std::string &why);
bool setFloatControllerAt0(PIPELINE::MAX::CSceneClass *controller, float value, std::string &err);

// ---------------------------------------------------------------------------------------------
// Standard material (the delegate of a NeL material)

/**
 * \brief CStdMatDelegate
 * The values of a Standard material that the NeL Material script mirrors, and its diffuse map.
 * - Two-sided: the std2_shader block (block id 0), parameter 2; opacity: the std2_extended block
 *   (block id 1), parameter 1; both ParamBlock2 references of the material.
 * - The Blinn shader (reference 2, class (0x38, 0)), its block 0: ambient 0, diffuse 1, specular
 *   2, use self illumination colour 6, self illumination amount 7, self illumination colour 8,
 *   specular level 9, glossiness 10.
 * - The diffuse map (map 1): the Texmaps object (reference 1) holds map i at reference 2i + 1 and
 *   its amount controller at 2i; the std_maps block (block id 3) holds the map's storage index in
 *   element i of parameter 1 and its enable in element i of parameter 0; bit i of the Texmaps
 *   object's 0x5003 chunk is set when the map is set and enabled.
 * Values are written as inline constants only.
 */
class CStdMatDelegate
{
public:
	enum TValue
	{
		TwoSided,
		Opacity,
		Ambient,
		Diffuse,
		Specular,
		SpecularLevel,
		Glossiness,
		SelfIllumColor,
		SelfIllumAmount,
		UseSelfIllumColor,
		NumValues
	};

	explicit CStdMatDelegate(PIPELINE::MAX::CSceneClass *stdmat);
	/// A Standard material
	bool valid() const { return m_Material != nullptr; }
	PIPELINE::MAX::CSceneClass *material() const { return m_Material; }
	static const char *valueName(TValue v);

	/// Whether a value is stored as a constant of a kind a setter takes; why otherwise
	bool canSetValue(TValue v, std::string &why) const;
	bool setBool(TValue v, bool value, std::string &err);
	bool setFloat(TValue v, float value, std::string &err);
	bool setColor(TValue v, const float rgb[3], std::string &err);

	/// The objects the delegate's writes touch, each with the one object that holds it
	void writtenObjects(std::vector<std::pair<PIPELINE::MAX::CSceneClass *, PIPELINE::MAX::CSceneClass *>> &objectAndOwner) const;
	/// The objects whose uses of a texmap are the delegate's own maps (the Texmaps object and the
	/// std_maps block); NULL when absent
	PIPELINE::MAX::CSceneClass *texmapsObject() const;
	PIPELINE::MAX::BUILTIN::CParamBlock2 *mapsBlock() const { return m_MapsBlock; }

	/// Whether the diffuse map entry has the layout setDiffuseMap writes (and, to set a map, a
	/// Texmaps reference with its amount controller); why otherwise
	bool canSetDiffuseMap(bool setMap, std::string &why) const;
	/// Set (a texmap and its storage index) or clear (NULL, -1) the diffuse map: the reference, the
	/// map table element, the enable element and the mask bit together.
	bool setDiffuseMap(PIPELINE::MAX::CSceneClass *texmap, sint32 storageIndex, std::string &err);

private:
	PIPELINE::MAX::BUILTIN::CParamBlock2 *valueBlock(TValue v, uint16 &id) const;

	PIPELINE::MAX::CSceneClass *m_Material;
	PIPELINE::MAX::CSceneClass *m_Shader;
	PIPELINE::MAX::BUILTIN::CParamBlock2 *m_ShaderBlock;
	PIPELINE::MAX::BUILTIN::CParamBlock2 *m_ExtendedBlock;
	PIPELINE::MAX::BUILTIN::CParamBlock2 *m_MapsBlock;
	PIPELINE::MAX::BUILTIN::CParamBlock2 *m_BlinnBlock;
};

} /* namespace PMAXMTL */

#endif /* PIPELINE_MAX_EXPORT_COMMON_MAX_MATERIAL_EDIT_H */

/* end of file */
