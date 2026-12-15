/**
 * \file nel_objects.cpp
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

#include <nel/misc/types_nl.h>
#include "nel_objects.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "../scene.h"
#include "storage/app_data.h"

using namespace std;

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CNelScriptedObject::CNelScriptedObject(CScene *scene)
    : CGeomObject(scene)
    , m_HasVersion(false)
    , m_ScriptVersion(0)
    , m_BlockCount(0)
{
}

CNelScriptedObject::~CNelScriptedObject()
{
}

void CNelScriptedObject::parse(uint16 version, uint filter)
{
	CGeomObject::parse(version);
	if (!m_ChunksOwnsPointers)
		m_HasVersion = CScriptedPlugin::scriptVersion(this, m_ScriptVersion, m_BlockCount);
}

void CNelScriptedObject::disown()
{
	m_HasVersion = false;
	m_ScriptVersion = 0;
	m_BlockCount = 0;
	CGeomObject::disown();
}

CReferenceMaker *CNelScriptedObject::delegate() const
{
	return nbReferences() > 0 ? getReference(0) : nullptr;
}

CParamBlock *CNelScriptedObject::delegateParamBlock() const
{
	CReferenceMaker *d = delegate();
	if (!d) return nullptr;
	for (uint i = 0; i < d->nbReferences(); ++i)
	{
		CParamBlock *pb = dynamic_cast<CParamBlock *>(d->getReference(i));
		if (pb) return pb;
	}
	return nullptr;
}

CParamBlock2 *CNelScriptedObject::paramBlock() const
{
	for (uint i = 0; i < nbReferences(); ++i)
	{
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(getReference(i));
		if (pb2) return pb2;
	}
	return nullptr;
}

bool CNelScriptedObject::delegateFloat(sint32 index, float &value) const
{
	CParamBlock *pb = delegateParamBlock();
	if (!pb) return false;
	const CParamBlock::SParam *p = pb->findParam(index);
	if (!p || p->Animated || !p->HasConstant) return false;
	return pb->getFloat(index, value);
}

bool CNelScriptedObject::canSetDelegateFloat(sint32 index, std::string &why) const
{
	CParamBlock *pb = delegateParamBlock();
	if (!pb)
	{
		why = "the object has no primitive with a parameter block under it";
		return false;
	}
	const CParamBlock::SParam *p = pb->findParam(index);
	if (!p)
	{
		why = NLMISC::toString("the primitive stores no parameter %d", index);
		return false;
	}
	if (p->Animated || !p->HasConstant)
	{
		why = NLMISC::toString("parameter %d of the primitive is driven by an animation controller", index);
		return false;
	}
	return pb->canWrite(index, why);
}

bool CNelScriptedObject::setDelegateFloat(sint32 index, float value, std::string &why)
{
	if (!canSetDelegateFloat(index, why)) return false;
	if (!delegateParamBlock()->setFloat(index, value))
	{
		why = NLMISC::toString("parameter %d of the primitive is not a float", index);
		return false;
	}
	return true;
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CNelPacsPrimitive::SValues::SValues()
    : Reaction(1)
    , EnterTrigger(false)
    , ExitTrigger(false)
    , OverlapTrigger(false)
    , CollisionMask(0)
    , OcclusionMask(1)
    , Obstacle(true)
    , Absorbtion(1.0f)
{
	UserData[0] = UserData[1] = UserData[2] = UserData[3] = 0;
}

bool CNelPacsPrimitive::SValues::operator==(const SValues &o) const
{
	return Reaction == o.Reaction && EnterTrigger == o.EnterTrigger && ExitTrigger == o.ExitTrigger && OverlapTrigger == o.OverlapTrigger
	    && CollisionMask == o.CollisionMask && OcclusionMask == o.OcclusionMask && Obstacle == o.Obstacle && Absorbtion == o.Absorbtion
	    && UserData[0] == o.UserData[0] && UserData[1] == o.UserData[1] && UserData[2] == o.UserData[2] && UserData[3] == o.UserData[3];
}

CNelPacsPrimitive::CNelPacsPrimitive(CScene *scene)
    : CNelScriptedObject(scene)
{
}

CNelPacsPrimitive::~CNelPacsPrimitive()
{
}

bool CNelPacsPrimitive::values(SValues &out, std::string &why, bool atFileTime) const
{
	CParamBlock2 *pb2 = paramBlock();
	if (!pb2)
	{
		why = "the PACS primitive has no parameter block";
		return false;
	}
	SValues v;
	bool ok = true;
	ok = pb2->getInt(ParamReaction, v.Reaction) && ok;
	ok = pb2->getBool(ParamEnterTrigger, v.EnterTrigger) && ok;
	ok = pb2->getBool(ParamExitTrigger, v.ExitTrigger) && ok;
	ok = pb2->getBool(ParamOverlapTrigger, v.OverlapTrigger) && ok;
	ok = pb2->getInt(ParamCollisionMask, v.CollisionMask) && ok;
	ok = pb2->getInt(ParamOcclusionMask, v.OcclusionMask) && ok;
	ok = pb2->getBool(ParamObstacle, v.Obstacle) && ok;
	ok = (atFileTime ? pb2->getFloatAtFileTime(ParamAbsorbtion, v.Absorbtion) : pb2->getFloat(ParamAbsorbtion, v.Absorbtion)) && ok;
	for (uint i = 0; i < 4; ++i)
		ok = pb2->getInt((uint16)(ParamUserData0 + i), v.UserData[i]) && ok;
	if (!ok)
	{
		why = "one of the twelve parameters of the PACS primitive is missing from its parameter block, or is not stored as a value (a controller drives it)";
		return false;
	}
	out = v;
	return true;
}

bool CNelPacsPrimitive::canSetValues(std::string &why) const
{
	CParamBlock2 *pb2 = paramBlock();
	if (!pb2)
	{
		why = "the PACS primitive has no parameter block";
		return false;
	}
	for (uint16 id = 0; id < (uint16)ParamCount; ++id)
		if (!pb2->canWrite(id, why)) return false;
	return true;
}

bool CNelPacsPrimitive::setValues(const SValues &values, std::string &why)
{
	if (values.Reaction < 1 || values.Reaction > 4)
	{
		why = NLMISC::toString("the collision reaction %d is not one of 1 (do nothing), 2 (slide), 3 (reflexion), 4 (stop)", values.Reaction);
		return false;
	}
	if (values.CollisionMask < 0 || values.CollisionMask > 65535 || values.OcclusionMask < 0 || values.OcclusionMask > 65535)
	{
		why = "a collision or occlusion mask is outside 0..65535";
		return false;
	}
	for (uint i = 0; i < 4; ++i)
	{
		if (values.UserData[i] < 0 || values.UserData[i] > 65535)
		{
			why = NLMISC::toString("user data %u is outside 0..65535", i);
			return false;
		}
	}
	if (!(values.Absorbtion >= 0.0f && values.Absorbtion <= 1.0f))
	{
		why = "the absorbtion ratio is outside 0..1";
		return false;
	}
	SValues stored;
	if (!this->values(stored, why)) return false;
	if (!canSetValues(why)) return false;
	CParamBlock2 *pb2 = paramBlock();
	bool ok = true;
	if (values.Reaction != stored.Reaction) ok = pb2->setInt(ParamReaction, values.Reaction) && ok;
	if (values.EnterTrigger != stored.EnterTrigger) ok = pb2->setBool(ParamEnterTrigger, values.EnterTrigger) && ok;
	if (values.ExitTrigger != stored.ExitTrigger) ok = pb2->setBool(ParamExitTrigger, values.ExitTrigger) && ok;
	if (values.OverlapTrigger != stored.OverlapTrigger) ok = pb2->setBool(ParamOverlapTrigger, values.OverlapTrigger) && ok;
	if (values.CollisionMask != stored.CollisionMask) ok = pb2->setInt(ParamCollisionMask, values.CollisionMask) && ok;
	if (values.OcclusionMask != stored.OcclusionMask) ok = pb2->setInt(ParamOcclusionMask, values.OcclusionMask) && ok;
	if (values.Obstacle != stored.Obstacle) ok = pb2->setBool(ParamObstacle, values.Obstacle) && ok;
	if (values.Absorbtion != stored.Absorbtion) ok = pb2->setFloat(ParamAbsorbtion, values.Absorbtion) && ok;
	for (uint i = 0; i < 4; ++i)
		if (values.UserData[i] != stored.UserData[i]) ok = pb2->setInt((uint16)(ParamUserData0 + i), values.UserData[i]) && ok;
	if (!ok)
	{
		why = "a parameter of the PACS primitive is not of the type its script declares";
		return false;
	}
	return true;
}

bool CNelPacsPrimitive::size(float out[3], std::string &why) const
{
	const uint count = isBox() ? 3 : 2;
	float s[3] = { 0.0f, 0.0f, 0.0f };
	for (uint i = 0; i < count; ++i)
	{
		if (!delegateFloat((sint32)i, s[i]))
		{
			why = NLMISC::toString("size %u of the primitive is missing or driven by an animation controller", i);
			return false;
		}
	}
	out[0] = s[0];
	out[1] = s[1];
	out[2] = s[2];
	return true;
}

bool CNelPacsPrimitive::sizeAtFileTime(float out[3], std::string &why, bool *animated) const
{
	if (animated) *animated = false;
	CParamBlock *pb = delegateParamBlock();
	if (!pb)
	{
		why = "the object has no primitive with a parameter block under it";
		return false;
	}
	const uint count = isBox() ? 3 : 2;
	float s[3] = { 0.0f, 0.0f, 0.0f };
	for (uint i = 0; i < count; ++i)
	{
		if (!pb->getFloatAtFileTime((sint32)i, s[i]))
		{
			why = NLMISC::toString("size %u of the primitive is missing, or driven by a controller that gives no value", i);
			return false;
		}
		const CParamBlock::SParam *p = pb->findParam((sint32)i);
		if (animated && p && p->Animated) *animated = true;
	}
	out[0] = s[0];
	out[1] = s[1];
	out[2] = s[2];
	return true;
}

bool CNelPacsPrimitive::canSetSize(std::string &why) const
{
	const uint count = isBox() ? 3 : 2;
	for (uint i = 0; i < count; ++i)
		if (!canSetDelegateFloat((sint32)i, why)) return false;
	return true;
}

bool CNelPacsPrimitive::setSize(const float size[3], std::string &why)
{
	const uint count = isBox() ? 3 : 2;
	float stored[3];
	if (!this->size(stored, why)) return false;
	for (uint i = 0; i < count; ++i)
	{
		if (!(size[i] > 0.0f))
		{
			why = NLMISC::toString("size %u is not above 0", i);
			return false;
		}
	}
	if (!canSetSize(why)) return false;
	for (uint i = 0; i < count; ++i)
		if (size[i] != stored[i] && !setDelegateFloat((sint32)i, size[i], why)) return false;
	return true;
}

////////////////////////////////////////////////////////////////////////

CNelPacsBox::CNelPacsBox(CScene *scene)
    : CNelPacsPrimitive(scene)
{
}

CNelPacsBox::~CNelPacsBox()
{
}

const ucstring CNelPacsBox::DisplayName = ucstring("PACS Box");
const char *CNelPacsBox::InternalName = "NelPacsBox";
const NLMISC::CClassId CNelPacsBox::ClassId = NLMISC::CClassId(0x7f374277, 0x5d3971df);
const TSClassId CNelPacsBox::SuperClassId = 0x00000010;
const CNelPacsBoxClassDesc NelPacsBoxClassDesc(&DllPluginDescScript);

bool CNelPacsBox::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CNelPacsPrimitive::inherits(classId);
}

const ISceneClassDesc *CNelPacsBox::classDesc() const
{
	return &NelPacsBoxClassDesc;
}

////////////////////////////////////////////////////////////////////////

CNelPacsCylinder::CNelPacsCylinder(CScene *scene)
    : CNelPacsPrimitive(scene)
{
}

CNelPacsCylinder::~CNelPacsCylinder()
{
}

const ucstring CNelPacsCylinder::DisplayName = ucstring("PACS Cyl");
const char *CNelPacsCylinder::InternalName = "NelPacsCylinder";
const NLMISC::CClassId CNelPacsCylinder::ClassId = NLMISC::CClassId(0x62a56810, 0x4b3d601c);
const TSClassId CNelPacsCylinder::SuperClassId = 0x00000010;
const CNelPacsCylinderClassDesc NelPacsCylinderClassDesc(&DllPluginDescScript);

bool CNelPacsCylinder::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CNelPacsPrimitive::inherits(classId);
}

const ISceneClassDesc *CNelPacsCylinder::classDesc() const
{
	return &NelPacsCylinderClassDesc;
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CNelParticleSystem::CNelParticleSystem(CScene *scene)
    : CNelScriptedObject(scene)
{
}

CNelParticleSystem::~CNelParticleSystem()
{
}

const ucstring CNelParticleSystem::DisplayName = ucstring("Particle Sys");
const char *CNelParticleSystem::InternalName = "NelParticleSystem";
const NLMISC::CClassId CNelParticleSystem::ClassId = NLMISC::CClassId(0x58ce2893, 0xbd2b7500);
const TSClassId CNelParticleSystem::SuperClassId = 0x00000010;
const CNelParticleSystemClassDesc NelParticleSystemClassDesc(&DllPluginDescScript);

bool CNelParticleSystem::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CNelScriptedObject::inherits(classId);
}

const ISceneClassDesc *CNelParticleSystem::classDesc() const
{
	return &NelParticleSystemClassDesc;
}

bool CNelParticleSystem::fileName(std::string &utf8) const
{
	CParamBlock2 *pb2 = paramBlock();
	return pb2 && pb2->getText(ParamFileName, utf8);
}

bool CNelParticleSystem::canSetFileName(std::string &why) const
{
	CParamBlock2 *pb2 = paramBlock();
	if (!pb2)
	{
		why = "the particle system has no parameter block";
		return false;
	}
	if (!pb2->canWrite(ParamFileName, why)) return false;
	STORAGE::CAppData *ad = existingAppData();
	if (ad) return ad->scriptStringWritable(InstanceShapeEntry, why);
	return layoutVersionKnown(why);
}

bool CNelParticleSystem::setFileName(const std::string &name, std::string &why, uint *replaced)
{
	if (replaced) *replaced = 0;
	if (!canSetFileName(why)) return false;
	if (name.find('\0') != std::string::npos)
	{
		why = "the file name holds a NUL character";
		return false;
	}
	if (!paramBlock()->setString(ParamFileName, name, why, replaced)) return false;
	// the script keeps the same text as entry 1970 of the object: the instance shape of the node
	if (!appData()->setScriptText(InstanceShapeEntry, name))
	{
		why = "the application data entry 1970 of the particle system was not written";
		return false;
	}
	return true;
}

bool CNelParticleSystem::userParam(uint index, float &value) const
{
	CParamBlock2 *pb2 = paramBlock();
	if (!pb2 || index > 3) return false;
	const CParamBlock2::SParam *p = pb2->findParam((uint16)(ParamUser0 + index));
	if (!p || !p->HasConstant) return false;
	return pb2->getFloat((uint16)(ParamUser0 + index), value);
}

bool CNelParticleSystem::canSetUserParam(uint index, std::string &why) const
{
	CParamBlock2 *pb2 = paramBlock();
	if (!pb2 || index > 3)
	{
		why = "the particle system has no such user parameter";
		return false;
	}
	const CParamBlock2::SParam *p = pb2->findParam((uint16)(ParamUser0 + index));
	if (p && !p->HasConstant)
	{
		why = NLMISC::toString("user parameter %u is driven by an animation controller", index + 1);
		return false;
	}
	return pb2->canWrite((uint16)(ParamUser0 + index), why);
}

bool CNelParticleSystem::setUserParam(uint index, float value, std::string &why)
{
	if (!(value >= 0.0f && value <= 1.0f))
	{
		why = "a user parameter is outside 0..1";
		return false;
	}
	if (!canSetUserParam(index, why)) return false;
	if (!paramBlock()->setFloat((uint16)(ParamUser0 + index), value))
	{
		why = "the user parameter is not a float";
		return false;
	}
	return true;
}

bool CNelParticleSystem::trigger(bool &value) const
{
	CParamBlock2 *pb2 = paramBlock();
	if (!pb2) return false;
	const CParamBlock2::SParam *p = pb2->findParam(ParamTrigger);
	if (!p || !p->HasConstant) return false;
	return pb2->getBool(ParamTrigger, value);
}

bool CNelParticleSystem::canSetTrigger(std::string &why) const
{
	CParamBlock2 *pb2 = paramBlock();
	if (!pb2)
	{
		why = "the particle system has no parameter block";
		return false;
	}
	const CParamBlock2::SParam *p = pb2->findParam(ParamTrigger);
	if (p && !p->HasConstant)
	{
		why = "the trigger is driven by an animation controller";
		return false;
	}
	return pb2->canWrite(ParamTrigger, why);
}

bool CNelParticleSystem::setTrigger(bool value, std::string &why)
{
	if (!canSetTrigger(why)) return false;
	if (!paramBlock()->setBool(ParamTrigger, value))
	{
		why = "the trigger is not a boolean";
		return false;
	}
	return true;
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CNelFlare::CNelFlare(CScene *scene)
    : CNelScriptedObject(scene)
{
}

CNelFlare::~CNelFlare()
{
}

const ucstring CNelFlare::DisplayName = ucstring("Nel flare");
const char *CNelFlare::InternalName = "NelFlare";
const NLMISC::CClassId CNelFlare::ClassId = NLMISC::CClassId(0x4e913532, 0x3c2f2307);
const TSClassId CNelFlare::SuperClassId = 0x00000010;
const CNelFlareClassDesc NelFlareClassDesc(&DllPluginDescScript);

bool CNelFlare::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CNelScriptedObject::inherits(classId);
}

const ISceneClassDesc *CNelFlare::classDesc() const
{
	return &NelFlareClassDesc;
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
