/**
 * \file control_on_off.cpp
 * \brief COnOffController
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
#include "control_on_off.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

// Project includes
#include "control_keyframer.h"

using namespace std;

#define PMB_ONOFF_KEY_TIME_CHUNK_ID 0x0100
#define PMB_ONOFF_KEY_FLAGS_CHUNK_ID 0x0110
#define PMB_ONOFF_COUNT_CHUNK_ID 0x0130
#define PMB_ONOFF_STATE_CHUNK_ID 0x0140

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

COnOffController::COnOffController(CScene *scene)
    : CReferenceTarget(scene)
    , m_Valid(false)
    , m_CountPos(0)
    , m_Count(nullptr)
    , m_State(nullptr)
{
}

COnOffController::~COnOffController()
{
}

const ucstring COnOffController::DisplayName = ucstring("On/Off");
const char *COnOffController::InternalName = "OnOffController";
const NLMISC::CClassId COnOffController::ClassId = NLMISC::CClassId(0x984b8d27, 0x938f3e43);
const TSClassId COnOffController::SuperClassId = 0x00009003;
const COnOffControllerClassDesc OnOffControllerClassDesc(&DllPluginDescBuiltin);

void COnOffController::parse(uint16 version, uint filter)
{
	CReferenceTarget::parse(version);
	if (!m_ChunksOwnsPointers)
		decodeLayout();
}

void COnOffController::clean()
{
	CReferenceTarget::clean();
}

void COnOffController::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim (and as edited in place)
	CReferenceTarget::build(version);
}

void COnOffController::disown()
{
	m_Valid = false;
	m_LayoutError.clear();
	m_CountPos = 0;
	m_Count = nullptr;
	m_State = nullptr;
	m_Times.clear();
	m_Flags.clear();
	CReferenceTarget::disown();
}

void COnOffController::init()
{
	CReferenceTarget::init();
}

bool COnOffController::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CReferenceTarget::inherits(classId);
}

const ISceneClassDesc *COnOffController::classDesc() const
{
	return &OnOffControllerClassDesc;
}

void COnOffController::decodeLayout()
{
	m_Valid = false;
	m_LayoutError.clear();
	m_CountPos = 0;
	m_Count = nullptr;
	m_State = nullptr;
	m_Times.clear();
	m_Flags.clear();
	const TStorageObjectContainer &orphans = orphanedChunks();
	TStorageObjectConstIt it = orphans.begin();
	uint pos = 0;
	for (; it != orphans.end() && it->first != PMB_ONOFF_COUNT_CHUNK_ID; ++it)
		++pos;
	uint32 n = 0;
	CStorageRaw *count = it != orphans.end() ? dynamic_cast<CStorageRaw *>(it->second) : nullptr;
	if (!count || !count->getU32(n))
	{
		m_LayoutError = "the On/Off controller stores no key count (a 4-byte 0x0130 chunk)";
		return;
	}
	++it;
	std::vector<CStorageRaw *> times, flags;
	for (uint32 k = 0; k < n; ++k)
	{
		uint32 v;
		CStorageRaw *t = it != orphans.end() && it->first == PMB_ONOFF_KEY_TIME_CHUNK_ID ? dynamic_cast<CStorageRaw *>(it->second) : nullptr;
		if (t) ++it;
		CStorageRaw *f = t && it != orphans.end() && it->first == PMB_ONOFF_KEY_FLAGS_CHUNK_ID ? dynamic_cast<CStorageRaw *>(it->second) : nullptr;
		if (f) ++it;
		if (!t || !f || !t->getU32(v) || !f->getU32(v))
		{
			m_LayoutError = "key " + NLMISC::toString(k) + " of the " + NLMISC::toString(n) + " keys of the On/Off controller is not a 4-byte time (0x0100) and a 4-byte flags chunk (0x0110)";
			return;
		}
		times.push_back(t);
		flags.push_back(f);
	}
	uint32 v;
	CStorageRaw *state = it != orphans.end() && it->first == PMB_ONOFF_STATE_CHUNK_ID ? dynamic_cast<CStorageRaw *>(it->second) : nullptr;
	if (!state || !state->getU32(v))
	{
		m_LayoutError = "the keys of the On/Off controller are not followed by its initial state (a 4-byte 0x0140 chunk)";
		return;
	}
	m_CountPos = pos;
	m_Count = count;
	m_State = state;
	m_Times.swap(times);
	m_Flags.swap(flags);
	m_Valid = true;
}

bool COnOffController::initialState() const
{
	uint32 v = 0;
	return m_Valid && m_State->getU32(v) && v != 0;
}

std::vector<sint32> COnOffController::toggleTimes() const
{
	std::vector<sint32> res;
	for (size_t k = 0; k < m_Times.size(); ++k)
	{
		uint32 v = 0;
		m_Times[k]->getU32(v);
		res.push_back((sint32)v);
	}
	return res;
}

std::vector<uint32> COnOffController::keyFlags() const
{
	std::vector<uint32> res;
	for (size_t k = 0; k < m_Flags.size(); ++k)
	{
		uint32 v = 0;
		m_Flags[k]->getU32(v);
		res.push_back(v);
	}
	return res;
}

bool COnOffController::stateAt(sint32 tick, bool &state) const
{
	if (!m_Valid) return false;
	state = initialState();
	const std::vector<sint32> t = toggleTimes();
	for (size_t i = 0; i < t.size(); ++i)
		if (t[i] <= tick) state = !state;
	return true;
}

bool COnOffController::stateAt(sint32 tick) const
{
	bool state = false;
	return stateAt(tick, state) && state;
}

bool COnOffController::stateAtFileTime(bool &state) const
{
	if (!m_Valid) return false;
	sint32 ticks = 0;
	std::string why;
	const bool known = readTime(ticks, why);
	if (m_Times.empty() || (known && ticks == 0)) return stateAt(0, state);
	if (known)
		why = NLMISC::toString("it toggles at %u keys, and the tools read the state of an On/Off controller with keys at frame 0 only", (uint)m_Times.size());
	uint32 frame = 0;
	throw EValueAtTime(ucstring(classDesc()->displayName()).toUtf8(), classDesc()->classId(), ticks, known ? timeText(ticks) : std::string("the time of its file"), why,
	    known && givenFrame(frame));
}

bool COnOffController::keysWritableAtFileTime(bool keysAfter, std::string &why) const
{
	if (m_Times.empty() && !keysAfter) return true;
	sint32 ticks = 0;
	std::string noTime;
	const bool known = fileTime(ticks, noTime);
	if (known && ticks == 0) return true;
	why = "the file was saved at " + (known ? timeText(ticks) : std::string("a time it does not store"))
	    + ", and the state of an On/Off controller with keys is read at frame 0 only: its keys and its state are edited in a file saved with the "
	      "time slider at frame 0";
	uint32 frame = 0;
	if (givenFrame(frame))
		why += " (the file is read here at frame " + NLMISC::toString(frame) + ", but the tools read it again at the frame it was saved at, where they refuse that state)";
	return false;
}

bool COnOffController::setInitialState(bool state, std::string &err)
{
	if (!layoutVersionKnown(err) || !keysWritableAtFileTime(false, err)) return false;
	if (!m_Valid)
	{
		err = m_LayoutError;
		return false;
	}
	m_State->setU32(state ? 1 : 0);
	return true;
}

bool COnOffController::setStateAt0(bool state, std::string &err)
{
	if (!layoutVersionKnown(err) || !keysWritableAtFileTime(false, err)) return false;
	if (!m_Valid)
	{
		err = m_LayoutError;
		return false;
	}
	if (stateAt(0) == state) return true;
	return setInitialState(!initialState(), err);
}

bool COnOffController::setToggleTimes(const std::vector<sint32> &times, std::string &err)
{
	if (!layoutVersionKnown(err) || !keysWritableAtFileTime(!times.empty(), err)) return false;
	if (!m_Valid)
	{
		err = m_LayoutError;
		return false;
	}
	const std::vector<uint32> stored = keyFlags();
	std::vector<uint32> flags(times.size(), 0);
	for (size_t k = 0; k < times.size() && k < stored.size(); ++k)
		flags[k] = stored[k];
	return setToggleKeys(times, flags, err);
}

bool COnOffController::setToggleKeys(const std::vector<sint32> &times, const std::vector<uint32> &flags, std::string &err)
{
	if (!layoutVersionKnown(err) || !keysWritableAtFileTime(!times.empty(), err)) return false;
	if (!m_Valid)
	{
		err = m_LayoutError;
		return false;
	}
	if (times.size() != flags.size())
	{
		err = "as many key flags as toggle times are needed";
		return false;
	}
	for (size_t i = 1; i < times.size(); ++i)
	{
		if (times[i] <= times[i - 1])
		{
			err = "toggle times must be strictly increasing";
			return false;
		}
	}
	if (times.size() == m_Times.size())
	{
		for (size_t k = 0; k < times.size(); ++k)
		{
			m_Times[k]->setU32((uint32)times[k]);
			m_Flags[k]->setU32(flags[k]);
		}
		return true;
	}
	// Another key count: the key chunks are replaced between the count and the state
	TStorageObjectContainer chunks;
	for (size_t k = 0; k < times.size(); ++k)
	{
		CStorageRaw *t = new CStorageRaw();
		t->setU32((uint32)times[k]);
		CStorageRaw *f = new CStorageRaw();
		f->setU32(flags[k]);
		chunks.push_back(TStorageObjectWithId(PMB_ONOFF_KEY_TIME_CHUNK_ID, t));
		chunks.push_back(TStorageObjectWithId(PMB_ONOFF_KEY_FLAGS_CHUNK_ID, f));
	}
	if (!spliceOrphans(m_CountPos + 1, (uint)m_Times.size() * 2, chunks))
	{
		for (TStorageObjectIterator it = chunks.begin(); it != chunks.end(); ++it)
			delete it->second;
		err = "the keys of the On/Off controller could not be replaced (not parsed)";
		return false;
	}
	m_Count->setU32((uint32)times.size());
	decodeLayout();
	if (!m_Valid)
	{
		err = "after the keys were replaced: " + m_LayoutError;
		return false;
	}
	return true;
}

void COnOffController::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CReferenceTarget::toStringLocal(ostream, pad);
	if (m_Valid)
		ostream << "\n"
		        << pad << "OnOff: initial " << (initialState() ? 1 : 0) << ", " << m_Times.size() << " keys";
	else
		ostream << "\n"
		        << pad << "OnOff: " << m_LayoutError;
}

IStorageObject *COnOffController::createChunkById(uint16 id, bool container)
{
	return CReferenceTarget::createChunkById(id, container);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
