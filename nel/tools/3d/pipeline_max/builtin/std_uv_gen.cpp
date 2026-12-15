/**
 * \file std_uv_gen.cpp
 * \brief CStdUVGen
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

#include <nel/misc/types_nl.h>
#include "std_uv_gen.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

// Project includes
#include "param_block.h"
#include "control_keyframer.h"

using namespace std;

#define PMB_UVGEN_FLAGS_CHUNK_ID 0x9002
#define PMB_UVGEN_CHANNEL_CHUNK_ID 0x900b

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

CStdUVGen::CStdUVGen(CScene *scene)
    : CReferenceTarget(scene)
    , m_Flags(nullptr)
    , m_Channel(nullptr)
{
}

CStdUVGen::~CStdUVGen()
{
}

const ucstring CStdUVGen::DisplayName = ucstring("Placement");
const char *CStdUVGen::InternalName = "StdUVGen";
const NLMISC::CClassId CStdUVGen::ClassId = NLMISC::CClassId(0x00000100, 0x00000000);
const TSClassId CStdUVGen::SuperClassId = 0x00000c20;
const CStdUVGenClassDesc StdUVGenClassDesc(&DllPluginDescBuiltin);

void CStdUVGen::parse(uint16 version, uint filter)
{
	CReferenceTarget::parse(version);
	if (!m_ChunksOwnsPointers)
	{
		uint32 v;
		m_Flags = findOrphanRaw(PMB_UVGEN_FLAGS_CHUNK_ID);
		if (m_Flags && !m_Flags->getU32(v)) m_Flags = nullptr;
		m_Channel = findOrphanRaw(PMB_UVGEN_CHANNEL_CHUNK_ID);
		if (m_Channel && !m_Channel->getU32(v)) m_Channel = nullptr;
	}
}

void CStdUVGen::clean()
{
	CReferenceTarget::clean();
}

void CStdUVGen::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim (and as edited in place)
	CReferenceTarget::build(version);
}

void CStdUVGen::disown()
{
	m_Flags = nullptr;
	m_Channel = nullptr;
	CReferenceTarget::disown();
}

void CStdUVGen::init()
{
	CReferenceTarget::init();
}

bool CStdUVGen::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CReferenceTarget::inherits(classId);
}

const ISceneClassDesc *CStdUVGen::classDesc() const
{
	return &StdUVGenClassDesc;
}

CParamBlock *CStdUVGen::paramBlock() const
{
	return nbReferences() > 0 ? dynamic_cast<CParamBlock *>(getReference(0)) : nullptr;
}

bool CStdUVGen::valid() const
{
	return m_Flags && m_Channel && paramBlock();
}

bool CStdUVGen::flags(uint32 &out) const
{
	return m_Flags && m_Flags->getU32(out);
}

bool CStdUVGen::wrapU() const
{
	uint32 f;
	return flags(f) && (f & 0x1) != 0;
}

bool CStdUVGen::wrapV() const
{
	uint32 f;
	return flags(f) && (f & 0x2) != 0;
}

bool CStdUVGen::canSetWrap(std::string &why) const
{
	if (!layoutVersionKnown(why)) return false;
	if (m_Flags) return true;
	why = "the placement stores no flags chunk (0x9002)";
	return false;
}

bool CStdUVGen::setWrap(bool u, bool v, std::string &err)
{
	uint32 f;
	if (!canSetWrap(err) || !flags(f)) return false;
	f = (f & ~(uint32)0x3) | (u ? 0x1 : 0) | (v ? 0x2 : 0);
	m_Flags->setU32(f);
	return true;
}

bool CStdUVGen::mapChannel(sint32 &out) const
{
	uint32 v;
	if (!m_Channel || !m_Channel->getU32(v)) return false;
	out = (sint32)v;
	return true;
}

bool CStdUVGen::canSetMapChannel(sint32 channel, std::string &why) const
{
	if (!layoutVersionKnown(why)) return false;
	if (!m_Channel)
	{
		why = "the placement stores no map channel chunk (0x900b)";
		return false;
	}
	if (channel < 0 || channel > 99)
	{
		why = "map channels are 0 to 99";
		return false;
	}
	return true;
}

bool CStdUVGen::setMapChannel(sint32 channel, std::string &err)
{
	if (!canSetMapChannel(channel, err)) return false;
	m_Channel->setU32((uint32)channel);
	return true;
}

bool CStdUVGen::mirrorU() const
{
	uint32 f;
	return flags(f) && (f & 0x4) != 0;
}

bool CStdUVGen::mirrorV() const
{
	uint32 f;
	return flags(f) && (f & 0x8) != 0;
}

bool CStdUVGen::storedSetting(uint16 chunkId, uint32 &out) const
{
	if (chunkId != 0x9003 && chunkId != 0x9005 && chunkId != 0x9006 && chunkId != 0x9009) return false;
	CStorageRaw *raw = findOrphanRaw(chunkId);
	return raw && raw->getU32(out);
}

uint32 CStdUVGen::usualSetting(uint16 chunkId)
{
	return chunkId == 0x9009 ? 4 : 0;
}

bool CStdUVGen::setting(TSetting s, std::string &text) const
{
	uint32 f = 0, v = 0;
	const bool hasFlags = flags(f);
	switch (s)
	{
	case SettingMirrorU:
		text = "U mirror";
		return hasFlags && (f & 0x4) != 0;
	case SettingMirrorV:
		text = "V mirror";
		return hasFlags && (f & 0x8) != 0;
	case SettingNoise:
		// (noise animated with noise off changes nothing on the map)
		text = (f & 0x20) != 0 ? "noise, animated" : "noise";
		return hasFlags && (f & 0x10) != 0;
	case SettingRealWorldScale:
		text = "real-world scale";
		return hasFlags && (f & 0x08000000) != 0;
	case SettingAxes:
		if (!storedSetting(0x9003, v) || v == 0) return false;
		if (v == 1) text = "UVW axes VW";
		else if (v == 2) text = "UVW axes WU";
		else text = NLMISC::toString("UVW axes %u", v);
		return true;
	case SettingEnviron: {
		if (!storedSetting(0x9005, v) || v == 0) return false;
		static const char *const mappings[5] = { "", "spherical", "cylindrical", "shrink-wrap", "screen" };
		uint32 mapping = 0;
		if (v != 1)
			text = NLMISC::toString("mapping kind %u", v);
		else if (storedSetting(0x9009, mapping) && mapping >= 1 && mapping <= 4)
			text = std::string("Environ mapping (") + mappings[mapping] + ")";
		else
			text = "Environ mapping";
		return true;
	}
	case SettingTextureMapping: {
		if (!storedSetting(0x9006, v) || v == 0) return false;
		static const char *const mappings[4] = { "", "planar from object XYZ", "vertex colour channel", "planar from world XYZ" };
		text = v <= 3 ? std::string("Texture mapping ") + mappings[v] : NLMISC::toString("Texture mapping %u", v);
		return true;
	}
	case SettingShowOnBackOff:
		text = "show map on back off";
		return findOrphanRaw(0x9008) != nullptr;
	case SettingFlagBit29:
		text = "flags bit 29";
		return hasFlags && (f & 0x20000000) != 0;
	default:
		break;
	}
	return false;
}

bool CStdUVGen::isAnimated(TCoord c) const
{
	CParamBlock *pb = paramBlock();
	const CParamBlock::SParam *p = pb ? pb->findParam((sint32)c) : nullptr;
	return p && p->Animated;
}

CReferenceMaker *CStdUVGen::controller(TCoord c) const
{
	CParamBlock *pb = paramBlock();
	return pb ? pb->controllerForParam((sint32)c) : nullptr;
}

bool CStdUVGen::value(TCoord c, float &out) const
{
	CParamBlock *pb = paramBlock();
	return pb && pb->getFloat((sint32)c, out);
}

bool CStdUVGen::canSetValue(TCoord c, std::string &why) const
{
	float v;
	if (!paramBlock())
	{
		why = "the placement has no parameter block";
		return false;
	}
	if (isAnimated(c))
	{
		why = "the value is animated: edit the keys of its controller";
		return false;
	}
	if (!value(c, v))
	{
		why = "the placement does not store the value as a constant float (adding it is a structural edit)";
		return false;
	}
	return paramBlock()->canWrite((sint32)c, why);
}

bool CStdUVGen::setValue(TCoord c, float v, std::string &err)
{
	if (!canSetValue(c, err)) return false;
	if (!paramBlock()->setFloat((sint32)c, v))
	{
		err = "the value is not stored as a float";
		return false;
	}
	return true;
}

CStdUVGen::TCoord CStdUVGen::animatableCoord(uint i)
{
	static const TCoord coords[5] = { UOffset, VOffset, UTiling, VTiling, WAngle };
	return coords[i < 5 ? i : 0];
}

bool CStdUVGen::canSetKeys(TCoord c, const std::vector<sint32> &times, bool hasRange, sint32 rangeBegin, sint32 rangeEnd, std::string &why) const
{
	if (!layoutVersionKnown(why)) return false;
	CReferenceMaker *ctrl = controller(c);
	CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(ctrl);
	if (!ctrl)
	{
		why = "the coordinate is a constant: making it animated is a structural edit";
		return false;
	}
	if (!lin || lin->keyCount() == 0)
	{
		why = "a " + ucstring(ctrl->classDesc()->displayName()).toUtf8() + " controller drives it; only the keys of Linear Float controllers are written";
		return false;
	}
	if (!lin->keysWritableAtFileTime(why)) return false;
	if (times.empty())
	{
		why = "a track without keys makes the coordinate constant, which is a structural edit";
		return false;
	}
	for (size_t k = 1; k < times.size(); ++k)
	{
		if (times[k] <= times[k - 1])
		{
			why = "the key times are not strictly increasing";
			return false;
		}
	}
	sint32 rs, re;
	const bool stored = lin->range(rs, re);
	if (hasRange != stored || (stored && (rangeBegin != times.front() || rangeEnd != times.back())))
	{
		why = "the controller's range is written as the span of its keys, from " + NLMISC::toString(times.front()) + " to " + NLMISC::toString(times.back());
		return false;
	}
	return true;
}

bool CStdUVGen::setKeys(TCoord c, const std::vector<sint32> &times, const std::vector<float> &values, std::string &err)
{
	if (!layoutVersionKnown(err)) return false;
	CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(controller(c));
	if (!lin)
	{
		err = "the coordinate is not driven by a Linear Float controller";
		return false;
	}
	return lin->setKeys(times, values, err);
}

void CStdUVGen::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CReferenceTarget::toStringLocal(ostream, pad);
	uint32 f = 0;
	sint32 ch = 0;
	if (flags(f) && mapChannel(ch))
		ostream << "\n"
		        << pad << "StdUVGen: flags 0x" << std::hex << f << std::dec << ", channel " << ch;
}

IStorageObject *CStdUVGen::createChunkById(uint16 id, bool container)
{
	return CReferenceTarget::createChunkById(id, container);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
