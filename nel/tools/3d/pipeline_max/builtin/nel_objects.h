/**
 * \file nel_objects.h
 * \brief The objects of the NeL scripted plugins: PACS primitives, the particle system and the flare
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#ifndef PIPELINE_NEL_OBJECTS_H
#define PIPELINE_NEL_OBJECTS_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>

// NeL includes

// Project includes
#include "geom_object.h"
#include "param_block.h"
#include "param_block_2.h"
#include "scripted_plugin.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

/**
 * \brief CNelScriptedObject
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * What the geometry objects of the NeL scripted plugins have in common: a scripted plugin that
 * extends a primitive (plugin_max/scripts/startup/nel_pacs_box.ms, nel_pacs_cylinder.ms, nel_ps.ms,
 * nel_flare.ms). Storage (census of the graphics repository: 530 PACS boxes, 341 PACS cylinders,
 * 3316 particle systems, 192 flares, each matching the definition its file stores):
 * - chunk 0x0010 = { u32 script version, u32 block count } (CScriptedPlugin::scriptVersion);
 * - reference 0 = the delegate, the primitive the script extends (Box, Cylinder, Sphere), whose
 *   sizes are in its own parameter block of the older kind (CParamBlock, its reference 0);
 * - reference 1 = the one ParamBlock2 of the script; the id of a parameter is its place in the
 *   declaration of the script (none of these scripts gives ids of its own).
 *
 * The raw chunks stay authoritative (an overlay, as CNelMaterial): nothing is claimed, an object
 * that is not edited is written as it was read. The values are written through the typed
 * parameter blocks, which change the bytes of that value only.
 */
class CNelScriptedObject : public CGeomObject
{
public:
	CNelScriptedObject(CScene *scene);
	virtual ~CNelScriptedObject() NL_OVERRIDE;

	// inherited
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	//! \name Read (valid between parse and clean/disown)
	//@{
	inline bool hasScriptVersion() const { return m_HasVersion; }
	inline uint32 scriptVersion() const { return m_ScriptVersion; }
	inline uint32 blockCount() const { return m_BlockCount; }
	/// Reference 0: the primitive the script extends; NULL when the object has none
	CReferenceMaker *delegate() const;
	/// The parameter block of the delegate (the first reference of it that is one), NULL when none
	CParamBlock *delegateParamBlock() const;
	/// The ParamBlock2 of the script (the first reference of the object that is one), NULL when none
	CParamBlock2 *paramBlock() const;
	/// A float of the delegate's parameter block by its index (a size); false when it is absent or
	/// driven by a controller
	bool delegateFloat(sint32 index, float &value) const;
	/// Whether setDelegateFloat can write it; why otherwise (no delegate block, a value a controller
	/// drives, a record of a form the block does not write)
	bool canSetDelegateFloat(sint32 index, std::string &why) const;
	bool setDelegateFloat(sint32 index, float value, std::string &why);
	//@}

private:
	bool m_HasVersion;
	uint32 m_ScriptVersion;
	uint32 m_BlockCount;

}; /* class CNelScriptedObject */

/**
 * \brief CNelPacsPrimitive
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * A PACS primitive: the PACS Box (0x7f374277, 0x5d3971df) and the PACS Cylinder (0x62a56810,
 * 0x4b3d601c). Twelve parameters, the same for both, by their place in the script:
 * 0 Reaction (1 do nothing, 2 slide, 3 reflexion, 4 stop: the export writes (Reaction - 1) << 4),
 * 1 EnterTrigger, 2 ExitTrigger, 3 OverlapTrigger, 4 CollisionMask, 5 OcclusionMask, 6 Obstacle,
 * 7 Absorbtion, 8..11 UserData0..3. The size is the delegate's: a box 0 length, 1 width, 2 height;
 * a cylinder 0 radius, 1 height. Position and rotation are the node's.
 */
class CNelPacsPrimitive : public CNelScriptedObject
{
public:
	enum TParam
	{
		ParamReaction = 0,
		ParamEnterTrigger = 1,
		ParamExitTrigger = 2,
		ParamOverlapTrigger = 3,
		ParamCollisionMask = 4,
		ParamOcclusionMask = 5,
		ParamObstacle = 6,
		ParamAbsorbtion = 7,
		ParamUserData0 = 8,
		ParamCount = 12
	};

	struct SValues
	{
		sint32 Reaction;
		bool EnterTrigger;
		bool ExitTrigger;
		bool OverlapTrigger;
		sint32 CollisionMask;
		sint32 OcclusionMask;
		bool Obstacle;
		float Absorbtion;
		sint32 UserData[4];
		/// The defaults of the script
		SValues();
		bool operator==(const SValues &o) const;
	};

	CNelPacsPrimitive(CScene *scene);
	virtual ~CNelPacsPrimitive() NL_OVERRIDE;

	/// A box (length, width, height), else a cylinder (radius, height)
	virtual bool isBox() const = 0;

	/// The twelve parameters; false with why when the block or one of them is missing or is no stored constant.
	/// With \a atFileTime, as an export reads them: an Absorbtion ratio a controller drives is its value at the time of
	/// the file (CParamBlock2::getFloatAtFileTime)
	bool values(SValues &out, std::string &why, bool atFileTime = false) const;
	/// Whether every parameter is a constant the block writes; why otherwise
	bool canSetValues(std::string &why) const;
	/// Writes the parameters that differ from the stored ones. False with why, and nothing written, when
	/// canSetValues refuses or a value is outside what the script takes (Reaction 1..4, the masks and
	/// user data 0..65535, Absorbtion 0..1)
	bool setValues(const SValues &values, std::string &why);

	/// The size: a box length, width, height; a cylinder radius, height (the third is not used). False with why for a
	/// size an animation controller drives: an edit has one value to show and to write
	bool size(float out[3], std::string &why) const;
	/// The size as an export reads it, at the time of the file, the time the export tools read the node's matrix at, as
	/// the export plugin reads both at the time of the time slider: the stored value, or for a size a controller drives
	/// its value there (CParamBlock::getFloatAtFileTime; in a file saved at tick 0, a Bezier track gives the value of
	/// its key at or before tick 0, not the curve between two keys). \a animated, when given, receives whether a
	/// controller drives a size
	bool sizeAtFileTime(float out[3], std::string &why, bool *animated = NULL) const;
	bool canSetSize(std::string &why) const;
	/// Writes the sizes that differ. False with why for a size that is not positive
	bool setSize(const float size[3], std::string &why);

}; /* class CNelPacsPrimitive */

class CNelPacsBox : public CNelPacsPrimitive
{
public:
	CNelPacsBox(CScene *scene);
	virtual ~CNelPacsBox() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;
	virtual bool isBox() const NL_OVERRIDE { return true; }

}; /* class CNelPacsBox */

class CNelPacsCylinder : public CNelPacsPrimitive
{
public:
	CNelPacsCylinder(CScene *scene);
	virtual ~CNelPacsCylinder() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;
	virtual bool isBox() const NL_OVERRIDE { return false; }

}; /* class CNelPacsCylinder */

/**
 * \brief CNelParticleSystem
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * The particle system object ((0x58ce2893, 0xbd2b7500) as every file stores it; the script writes
 * 0xbd2b74ef, which the script language rounds). Parameters by their place: 0 ps_file_name (a
 * string), 1..4 PSParam0..3 (floats that may be animated), 5 PSTrigger (may be animated). The
 * script also keeps the file name as the script application data entry 1970 of the object
 * (NEL3D_APPDATA_INSTANCE_SHAPE): 3139 of the 3316 objects of the graphics repository have it.
 */
class CNelParticleSystem : public CNelScriptedObject
{
public:
	enum TParam
	{
		ParamFileName = 0,
		ParamUser0 = 1,
		ParamTrigger = 5
	};
	/// The sub-id of the application data entry that repeats the file name
	static const uint32 InstanceShapeEntry = 1970;

	CNelParticleSystem(CScene *scene);
	virtual ~CNelParticleSystem() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;

	/// The file of the parameter, as UTF-8 (the file stores it as 8-bit characters, read as
	/// Windows-1252); false when the block or the parameter is missing
	bool fileName(std::string &utf8) const;
	/// Whether setFileName can write: the parameter is a constant string, and the object's entry 1970
	/// is absent or in the form the library writes; why otherwise
	bool canSetFileName(std::string &why) const;
	/// Writes the file into the parameter and into entry 1970 of the object, as the script does, in
	/// the form the file stores text (Windows-1252); \a replaced, when given, receives the number of
	/// characters that form cannot hold, which were written as the replacement character (fileName
	/// gives the name as stored)
	bool setFileName(const std::string &utf8, std::string &why, uint *replaced = NULL);
	/// User parameter 0..3; false when it is missing or animated
	bool userParam(uint index, float &value) const;
	bool canSetUserParam(uint index, std::string &why) const;
	bool setUserParam(uint index, float value, std::string &why);
	/// The trigger; false when it is missing or animated
	bool trigger(bool &value) const;
	bool canSetTrigger(std::string &why) const;
	bool setTrigger(bool value, std::string &why);

}; /* class CNelParticleSystem */

/**
 * \brief CNelFlare
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * The flare object (0x4e913532, 0x3c2f2307). Its parameters, by their place in the script, are
 * read and written through paramBlock() with the ids below (a file saved with an older script
 * stores fewer: a missing record reads as absent).
 */
class CNelFlare : public CNelScriptedObject
{
public:
	enum TParam
	{
		ParamTexFileName0 = 0, // ..9: strings
		ParamFlareUsed0 = 10, // ..19: bools
		ParamSize0 = 20, // ..29: floats
		ParamPos0 = 30, // ..39: floats
		ParamColor = 40,
		ParamPersistence = 41,
		ParamSpacing = 42,
		ParamAttenuationRange = 43,
		ParamAttenuable = 44,
		ParamFirstFlareKeepSize = 45,
		ParamHasDazzle = 46,
		ParamDazzleColor = 47,
		ParamDazzleAttenuationRange = 48,
		ParamMaxViewDist = 49,
		ParamMaxViewDistRatio = 50,
		ParamOcclusionTestMesh = 51,
		ParamOcclusionTestMeshInheritScaleRot = 52,
		ParamSizeDisappear = 53,
		ParamAngleDisappear = 54,
		ParamScaleWhenDisappear = 55,
		ParamLookAtMode = 56
	};

	CNelFlare(CScene *scene);
	virtual ~CNelFlare() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;

}; /* class CNelFlare */

typedef CSceneClassDesc<CNelPacsBox> CNelPacsBoxClassDesc;
extern const CNelPacsBoxClassDesc NelPacsBoxClassDesc;
typedef CSceneClassDesc<CNelPacsCylinder> CNelPacsCylinderClassDesc;
extern const CNelPacsCylinderClassDesc NelPacsCylinderClassDesc;
typedef CSceneClassDesc<CNelParticleSystem> CNelParticleSystemClassDesc;
extern const CNelParticleSystemClassDesc NelParticleSystemClassDesc;
typedef CSceneClassDesc<CNelFlare> CNelFlareClassDesc;
extern const CNelFlareClassDesc NelFlareClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_NEL_OBJECTS_H */

/* end of file */
