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
extern const uint32 CLASSID_A_ON_OFF; // part A of the On/Off controller class id
const uint32 SCLASS_MATERIAL = 0x00000c00;
const uint32 SCLASS_TEXMAP = 0x00000c10;
const uint32 SCLASS_UVGEN = 0x00000c20;

bool isNelMaterial(const PIPELINE::MAX::CSceneClass *sc);
/// The script version and block count of a scripted object (its 0x0010 chunk)
bool scriptVersion(const PIPELINE::MAX::CSceneClass *sc, uint32 &version, uint32 &blockCount);

// ---------------------------------------------------------------------------------------------
// Scripted plugin parameters by name

/// The definition of the NeL Material script the file was saved with (Config stream). Every
/// file with a NeL material in the graphics repository stores it.
bool nelMaterialDefinition(const PIPELINE::MAX::CConfig &config, PIPELINE::MAX::SScriptClassDef &out, std::string &err);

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
	bool setMapChannel(sint32 channel, std::string &err);

	bool isAnimated(TCoord c) const;
	/// The controller of an animated value, NULL for a constant one
	PIPELINE::MAX::BUILTIN::CReferenceMaker *controller(TCoord c) const;
	/// A constant value; false for an animated or absent one
	bool value(TCoord c, float &out) const;
	bool setValue(TCoord c, float v, std::string &err);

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
	/// Replace the toggle times (strictly increasing). Existing keys keep their flags; added
	/// keys get flags 0, the value of unselected keys.
	bool setToggleTimes(const std::vector<sint32> &times, std::string &err);

private:
	PIPELINE::MAX::CSceneClass *m_Object;
};

} /* namespace PMAXMTL */

#endif /* PIPELINE_MAX_EXPORT_COMMON_MAX_MATERIAL_EDIT_H */

/* end of file */
