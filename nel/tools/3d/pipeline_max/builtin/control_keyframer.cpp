/**
 * \file control_keyframer.cpp
 * \brief CControlKeyFramer
 * \date 2026-07-06
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Claude Opus 5.5
 * Typed classes for the builtin keyframe animation controllers.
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
#include "control_keyframer.h"

// STL includes
#include <cstring>

// NeL includes
#include <nel/misc/common.h>
#include <nel/misc/debug.h> // nlctassert
#include <nel/misc/ucstring.h>

// Project includes

using namespace std;

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

// The typed accessors reinterpret the raw chunk bytes; the record layouts must be packed.
nlctassert(sizeof(CStorageLinPoint3Key) == 20);
nlctassert(sizeof(CStorageLinRotKey) == 24);
nlctassert(sizeof(CStorageLinScaleKey) == 36);
nlctassert(sizeof(CStorageBezFloatKey) == 28);
nlctassert(sizeof(CStorageBezPoint3Key) == 80);
nlctassert(sizeof(CStorageBezScaleKey) == 148);
nlctassert(sizeof(CStorageTCBPoint3Key) == 64);
nlctassert(sizeof(CStorageTCBRotKey) == 92);
nlctassert(sizeof(CStorageTCBScaleKey) == 112);

// Common controller chunk ids (shared across all keyframe controller classes; the default
// value and key table ids are per-class and passed in by the concrete constructors).
// 0x2500: the interval the stored value holds over (storedInterval)
#define PMB_CTRL_UNKNOWN2500_CHUNK_ID 0x2500
#define PMB_CTRL_UNKNOWN3002_CHUNK_ID 0x3002
#define PMB_CTRL_RANGE_CHUNK_ID 0x3003
#define PMB_CTRL_UNKNOWN3005_CHUNK_ID 0x3005
#define PMB_CTRL_UNKNOWN2532_CHUNK_ID 0x2532
#define PMB_CTRL_UNKNOWN2533_CHUNK_ID 0x2533
#define PMB_CTRL_UNKNOWN2534_CHUNK_ID 0x2534
// Leading empty marker on Bezier Point3 / Color controllers (before the default value).
// Must be known so the claim loop reaches the 0x2526 key table.
#define PMB_CTRL_POINT3_MARKER_CHUNK_ID 0x8499

EValueAtTime::EValueAtTime(const std::string &controller, const NLMISC::CClassId &classId, sint32 ticks, const std::string &timeText, const std::string &why,
    bool given)
    : Controller(controller)
    , ClassId(classId)
    , Ticks(ticks)
    , TimeText(timeText)
    , Why(why)
    , Given(given)
{
	_Reason = text();
}

std::string EValueAtTime::text() const
{
	std::string owner;
	if (!Parameter.empty() && !Material.empty())
		owner = "the parameter '" + Parameter + "' of the material '" + Material + "': ";
	else if (!Parameter.empty())
		owner = "the parameter '" + Parameter + "': ";
	else if (!Material.empty())
		owner = "the material '" + Material + "': ";
	const std::string what = owner
	    + (Given ? NLMISC::toString("its %s controller (0x%08x, 0x%08x) has no value at %s, the given frame, that the tools read: %s. Read the "
	                                "file at frame 0, or at the frame it was saved at, where the tools read every controller",
	                   Controller.c_str(), ClassId.a(), ClassId.b(), TimeText.c_str(), Why.c_str())
	             : NLMISC::toString("its %s controller (0x%08x, 0x%08x) has no value at %s that the tools read: %s. Save the file with the time "
	                                "slider at frame 0, where the tools read every controller",
	                   Controller.c_str(), ClassId.a(), ClassId.b(), TimeText.c_str(), Why.c_str()));
	return Node.empty() ? what : "node '" + Node + "': " + what;
}

void EValueAtTime::setNode(const std::string &node)
{
	if (!Node.empty()) return;
	Node = node;
	_Reason = text();
}

void EValueAtTime::setMaterial(const std::string &material)
{
	if (!Material.empty()) return;
	Material = material;
	_Reason = text();
}

void EValueAtTime::qualifyParameter(const std::string &part)
{
	Parameter = Parameter.empty() ? part : Parameter + " of " + part;
	_Reason = text();
}

CControlKeyFramerBase::CControlKeyFramerBase(CScene *scene, uint16 defaultChunkId, uint16 keyChunkId, uint keySize)
    : CReferenceTarget(scene)
    , m_DefaultChunkId(defaultChunkId)
    , m_KeyChunkId(keyChunkId)
    , m_KeySize(keySize)
    , m_KeyTable(nullptr)
    , m_Default(nullptr)
    , m_Range(nullptr)
    , m_Interval(nullptr)
{

}

CControlKeyFramerBase::~CControlKeyFramerBase()
{
	if (!m_ChunksOwnsPointers)
	{
		for (TStorageObjectContainer::iterator it = m_Claimed.begin(), end = m_Claimed.end(); it != end; ++it)
			delete it->second;
		m_Claimed.clear();
	}
}

bool CControlKeyFramerBase::isKnownChunkId(uint16 id) const
{
	switch (id)
	{
	case PMB_CTRL_UNKNOWN2500_CHUNK_ID:
	case PMB_CTRL_UNKNOWN3002_CHUNK_ID:
	case PMB_CTRL_RANGE_CHUNK_ID:
	case PMB_CTRL_UNKNOWN3005_CHUNK_ID:
	case PMB_CTRL_UNKNOWN2532_CHUNK_ID:
	case PMB_CTRL_UNKNOWN2533_CHUNK_ID:
	case PMB_CTRL_UNKNOWN2534_CHUNK_ID:
	case PMB_CTRL_POINT3_MARKER_CHUNK_ID: // 0x8499 — Point3/Color leading marker
		return true;
	}
	if (id == m_DefaultChunkId) return true;
	if (id == m_KeyChunkId) return true;
	return false;
}

void CControlKeyFramerBase::parse(uint16 version, uint filter)
{
	CReferenceTarget::parse(version);
	if (!m_ChunksOwnsPointers)
	{
		// Claim known chunks off the head of the orphan list, in file order, stopping at the
		// first unrecognized id. getChunk on the head never triggers the out-of-order warning,
		// and anything after an unknown id simply stays orphaned (verbatim pass-through).
		for (;;)
		{
			uint16 id = peekChunk();
			if (id == 0x0000) break;
			if (!isKnownChunkId(id)) break;
			IStorageObject *so = getChunk(id);
			if (!so) break;
			m_Claimed.push_back(TStorageObjectWithId(id, so));
			if (id == m_KeyChunkId) m_KeyTable = dynamic_cast<CStorageRaw *>(so);
			else if (id == m_DefaultChunkId) m_Default = dynamic_cast<CStorageRaw *>(so);
			else if (id == PMB_CTRL_RANGE_CHUNK_ID) m_Range = dynamic_cast<CStorageRaw *>(so);
			else if (id == PMB_CTRL_UNKNOWN2500_CHUNK_ID) m_Interval = dynamic_cast<CStorageRaw *>(so);
		}
	}
}

void CControlKeyFramerBase::clean()
{
	CReferenceTarget::clean();
}

void CControlKeyFramerBase::build(uint16 version, uint filter)
{
	CReferenceTarget::build(version);
	for (TStorageObjectContainer::iterator it = m_Claimed.begin(), end = m_Claimed.end(); it != end; ++it)
		putChunk(it->first, it->second);
}

void CControlKeyFramerBase::disown()
{
	m_Claimed.clear();
	m_KeyTable = nullptr;
	m_Default = nullptr;
	m_Range = nullptr;
	m_Interval = nullptr;
	CReferenceTarget::disown();
}

void CControlKeyFramerBase::init()
{
	CReferenceTarget::init();
}

void CControlKeyFramerBase::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CReferenceTarget::toStringLocal(ostream, pad);
	uint nb = keyCount();
	if (nb)
	{
		ostream << "\n" << pad << "Keys: " << nb;
	}
	else if (m_KeyTable)
	{
		ostream << "\n" << pad << "Keys: UNALIGNED " << m_KeyTable->Value.size() << " bytes / " << m_KeySize;
	}
	sint32 rs, re;
	if (range(rs, re))
	{
		ostream << "\n" << pad << "Range: " << rs << " to " << re << " ticks";
	}
}

uint CControlKeyFramerBase::keyCount() const
{
	if (!m_KeyTable) return 0;
	if (m_KeySize == 0) return 0;
	if (m_KeyTable->Value.size() % m_KeySize) return 0;
	return (uint)(m_KeyTable->Value.size() / m_KeySize);
}

const void *CControlKeyFramerBase::keyData() const
{
	if (!keyCount()) return nullptr;
	return nlVectorData(m_KeyTable->Value);
}

const uint8 *CControlKeyFramerBase::defaultValue(uint &sizeOut) const
{
	if (!m_Default) { sizeOut = 0; return nullptr; }
	sizeOut = (uint)m_Default->Value.size();
	return nlVectorData(m_Default->Value);
}

bool CControlKeyFramerBase::range(sint32 &start, sint32 &end) const
{
	if (!m_Range) return false;
	if (m_Range->Value.size() != 8) return false;
	memcpy(&start, nlVectorData(m_Range->Value), 4);
	memcpy(&end, nlVectorData(m_Range->Value) + 4, 4);
	return true;
}

bool CControlKeyFramerBase::setRange(sint32 start, sint32 end)
{
	std::string why;
	if (!layoutVersionKnown(why)) return false;
	if (!m_Range || m_Range->Value.size() != 8) return false;
	memcpy(nlVectorData(m_Range->Value), &start, 4);
	memcpy(nlVectorData(m_Range->Value) + 4, &end, 4);
	return true;
}

bool CControlKeyFramerBase::setDefaultFloat(float value)
{
	std::string why;
	if (!layoutVersionKnown(why)) return false;
	if (!m_Default || m_Default->Value.size() != 4) return false;
	memcpy(nlVectorData(m_Default->Value), &value, 4);
	return true;
}

bool CControlKeyFramerBase::writeKeyTable(const void *keys, uint count)
{
	std::string why;
	if (!layoutVersionKnown(why)) return false;
	if (!m_KeyTable) return false;
	m_KeyTable->Value.resize((size_t)count * m_KeySize);
	if (count) memcpy(nlVectorData(m_KeyTable->Value), keys, (size_t)count * m_KeySize);
	return true;
}

bool CControlKeyFramerBase::keysWritableAtFileTime(std::string &why) const
{
	sint32 ticks = 0;
	std::string noTime;
	const bool known = fileTime(ticks, noTime);
	if (known && ticks == 0) return true;
	why = "the file was saved at " + (known ? timeText(ticks) : std::string("a time it does not store"))
	    + ", and stores the value of the controller there, which an edit of its keys would leave as it was: its keys are edited in a file saved "
	      "with the time slider at frame 0";
	uint32 frame = 0;
	if (givenFrame(frame))
		why += " (the file is read here at frame " + NLMISC::toString(frame)
		    + ", but the tools read it again at the frame it was saved at, where they take that stored value)";
	return false;
}

bool CControlKeyFramerBase::keyTableWritable(std::string &why) const
{
	if (!keysWritableAtFileTime(why)) return false;
	if (!m_KeyTable)
	{
		why = "the controller has no key table chunk";
		return false;
	}
	if (m_KeySize == 0 || m_KeyTable->Value.size() % m_KeySize != 0)
	{
		why = "the key table of the controller is " + NLMISC::toString((uint32)m_KeyTable->Value.size()) + " bytes, not a whole number of keys: its layout is not known";
		return false;
	}
	return true;
}

bool CControlKeyFramerBase::rangeWritable(std::string &why) const
{
	if (!m_Range || m_Range->Value.size() == 8) return true;
	why = "the range chunk of the controller is " + NLMISC::toString((uint32)m_Range->Value.size()) + " bytes, not the 8 of a start and an end, which a key edit writes";
	return false;
}

IStorageObject *CControlKeyFramerBase::createChunkById(uint16 id, bool container)
{
	// All leaf chunks on these controllers default to CStorageRaw already; containers
	// (0x2532/33/34) stay generic containers. Nothing to specialize.
	return CReferenceTarget::createChunkById(id, container);
}

// ---------------------------------------------------------------------------------------------
// Value at a time

bool CControlKeyFramerBase::keyless() const
{
	return !m_KeyTable || m_KeyTable->Value.empty();
}

bool CControlKeyFramerBase::storedInterval(sint32 &start, sint32 &end) const
{
	if (!m_Interval || m_Interval->Value.size() != 8) return false;
	memcpy(&start, nlVectorData(m_Interval->Value), 4);
	memcpy(&end, nlVectorData(m_Interval->Value) + 4, 4);
	return true;
}

CControlKeyFramerBase::TValueSource CControlKeyFramerBase::valueSourceAt(sint32 ticks, uint &key) const
{
	key = 0;
	// A scene read at tick 0, at tick 0: as the tools have always read it (CScene::readTime: a file saved at tick 0, or
	// a file read at frame 0 it was given)
	sint32 readTicks = 0;
	std::string why;
	const bool readKnown = readTime(readTicks, why);
	if (ticks == 0 && readKnown && readTicks == 0) return ValueBracketAt0;
	// One value at every time
	if (keyless()) return ValueStored;
	// The program's own evaluation, where it holds
	sint32 start, end;
	const bool hasInterval = storedInterval(start, end);
	if (hasInterval && start <= ticks && ticks <= end) return ValueStored;
	// On a key of the classes whose keys hold the value the program evaluates there
	const uint n = keyCount();
	if (n && (dynamic_cast<const CControlPosBezier *>(this) || dynamic_cast<const CControlScaleBezier *>(this) || dynamic_cast<const CControlRotTCB *>(this)))
	{
		const uint8 *data = (const uint8 *)keyData();
		for (uint k = 0; k < n; ++k)
		{
			sint32 time;
			memcpy(&time, data + (size_t)k * m_KeySize, 4);
			if (time == ticks)
			{
				key = k;
				return ValueKey;
			}
		}
	}
	// Nothing proven gives it
	if (n)
	{
		sint32 first, last;
		const uint8 *data = (const uint8 *)keyData();
		memcpy(&first, data, 4);
		memcpy(&last, data + (size_t)(n - 1) * m_KeySize, 4);
		why = NLMISC::toString("it has %u keys, from %s to %s, between or past which the value is interpolated by rules the tools do not reproduce, ", n,
		    timeText(first).c_str(), timeText(last).c_str());
	}
	else
	{
		why = NLMISC::toString("its key table is of %u bytes, whose keys the tools do not read, ", m_KeyTable ? (uint32)m_KeyTable->Value.size() : 0);
	}
	if (hasInterval && start <= end)
		why += "and the value the file stores of it holds from " + timeText(start) + " to " + timeText(end);
	else
		why += "and the file stores no value of it that holds at any time";
	uint32 frame = 0;
	throw EValueAtTime(ucstring(classDesc()->displayName()).toUtf8(), classDesc()->classId(), ticks, timeText(ticks), why,
	    givenFrame(frame) && readKnown && readTicks == ticks);
}

bool CControlKeyFramerBase::timeOfFile(sint32 &ticks) const
{
	std::string why;
	if (readTime(ticks, why)) return true;
	if (keyless()) return false;
	throw EValueAtTime(ucstring(classDesc()->displayName()).toUtf8(), classDesc()->classId(), 0, "the time of its file", why);
}

bool CControlKeyFramerBase::floatValueAt(sint32 ticks, float &out) const
{
	uint key;
	switch (valueSourceAt(ticks, key))
	{
	case ValueBracketAt0: return floatBracketAt0(out);
	case ValueStored: return floatStoredValue(out);
	default: return false; // (no float controller is read at a key)
	}
}

bool CControlKeyFramerBase::posValueAt(sint32 ticks, float out[3]) const
{
	uint key;
	switch (valueSourceAt(ticks, key))
	{
	case ValueBracketAt0: return posBracketAt0(out);
	case ValueStored: return posStoredValue(out);
	default: {
		const CControlPosBezier *c = dynamic_cast<const CControlPosBezier *>(this);
		if (!c) return false;
		memcpy(out, c->keys()[key].Val, 12);
		return true;
	}
	}
}

bool CControlKeyFramerBase::rotValueAt(sint32 ticks, float out[4]) const
{
	uint key;
	switch (valueSourceAt(ticks, key))
	{
	case ValueBracketAt0: return rotBracketAt0(out);
	case ValueStored: return rotStoredValue(out);
	default: {
		const CControlRotTCB *c = dynamic_cast<const CControlRotTCB *>(this);
		if (!c) return false;
		memcpy(out, c->keys()[key].AbsQuat, 16);
		return true;
	}
	}
}

bool CControlKeyFramerBase::scaleValueAt(sint32 ticks, float out[7]) const
{
	uint key;
	switch (valueSourceAt(ticks, key))
	{
	case ValueBracketAt0: return scaleBracketAt0(out);
	case ValueStored: return scaleStoredValue(out);
	default: {
		const CControlScaleBezier *c = dynamic_cast<const CControlScaleBezier *>(this);
		if (!c) return false;
		memcpy(out, c->keys()[key].S, 12);
		memcpy(out + 3, c->keys()[key].Q, 16);
		return true;
	}
	}
}

bool CControlKeyFramerBase::floatValue(float &out) const
{
	sint32 ticks;
	return timeOfFile(ticks) ? floatValueAt(ticks, out) : floatStoredValue(out);
}

bool CControlKeyFramerBase::posValue(float out[3]) const
{
	sint32 ticks;
	return timeOfFile(ticks) ? posValueAt(ticks, out) : posStoredValue(out);
}

bool CControlKeyFramerBase::rotValue(float out[4]) const
{
	sint32 ticks;
	return timeOfFile(ticks) ? rotValueAt(ticks, out) : rotStoredValue(out);
}

bool CControlKeyFramerBase::scaleValue(float out[7]) const
{
	sint32 ticks;
	return timeOfFile(ticks) ? scaleValueAt(ticks, out) : scaleStoredValue(out);
}

// ---------------------------------------------------------------------------------------------
// The key table bracketed at tick 0

// Index of the key bracketing tick 0; sets lerpNext + lerpFactor when 0 falls strictly between
// two keys (used only by the Linear controllers, which interpolate).
template <typename TKey>
static uint kfKeyIndexAt0(const TKey *keys, uint numKeys, bool &lerpNext, float &lerpFactor)
{
	lerpNext = false;
	lerpFactor = 0.0f;
	if (keys[0].Time >= 0) return 0;
	if (keys[numKeys - 1].Time <= 0) return numKeys - 1;
	for (uint i = 0; i + 1 < numKeys; ++i)
	{
		if (keys[i].Time <= 0 && keys[i + 1].Time >= 0)
		{
			if (keys[i + 1].Time == 0) return i + 1;
			if (keys[i].Time == 0) return i;
			lerpNext = true;
			lerpFactor = (0.0f - (float)keys[i].Time) / ((float)keys[i + 1].Time - (float)keys[i].Time);
			return i;
		}
	}
	return 0;
}

bool CControlKeyFramerBase::floatBracketAt0(float &out) const
{
	if (keyCount())
	{
		bool l; float f;
		if (const CControlFloatLinear *c = dynamic_cast<const CControlFloatLinear *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			out = c->keys()[i].Val;
			if (l) out += f * (c->keys()[i + 1].Val - c->keys()[i].Val);
			return true;
		}
		if (const CControlFloatBezier *c = dynamic_cast<const CControlFloatBezier *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			out = c->keys()[i].Val;
			return true;
		}
	}
	return floatStoredValue(out);
}

bool CControlKeyFramerBase::floatStoredValue(float &out) const
{
	uint sz = 0;
	const uint8 *d = defaultValue(sz);
	if (d && sz >= 4) { memcpy(&out, d, 4); return true; }
	return false;
}

bool CControlKeyFramerBase::posBracketAt0(float out[3]) const
{
	if (keyCount())
	{
		bool l; float f;
		if (const CControlPosLinear *c = dynamic_cast<const CControlPosLinear *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			const CStorageLinPoint3Key *k = c->keys();
			out[0] = k[i].Val[0]; out[1] = k[i].Val[1]; out[2] = k[i].Val[2];
			if (l)
			{
				out[0] += f * (k[i + 1].Val[0] - k[i].Val[0]);
				out[1] += f * (k[i + 1].Val[1] - k[i].Val[1]);
				out[2] += f * (k[i + 1].Val[2] - k[i].Val[2]);
			}
			return true;
		}
		if (const CControlPosBezier *c = dynamic_cast<const CControlPosBezier *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			out[0] = c->keys()[i].Val[0]; out[1] = c->keys()[i].Val[1]; out[2] = c->keys()[i].Val[2];
			return true;
		}
		if (const CControlPosTCB *c = dynamic_cast<const CControlPosTCB *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			out[0] = c->keys()[i].Val[0]; out[1] = c->keys()[i].Val[1]; out[2] = c->keys()[i].Val[2];
			return true;
		}
	}
	return posStoredValue(out);
}

bool CControlKeyFramerBase::posStoredValue(float out[3]) const
{
	uint sz = 0;
	const uint8 *d = defaultValue(sz);
	if (d && sz >= 12) { memcpy(out, d, 12); return true; }
	return false;
}

bool CControlKeyFramerBase::rotBracketAt0(float out[4]) const
{
	if (keyCount())
	{
		bool l; float f;
		if (const CControlRotLinear *c = dynamic_cast<const CControlRotLinear *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			memcpy(out, c->keys()[i].Quat, 16);
			return true;
		}
		if (const CControlRotTCB *c = dynamic_cast<const CControlRotTCB *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			memcpy(out, c->keys()[i].AbsQuat, 16);
			return true;
		}
	}
	return rotStoredValue(out);
}

bool CControlKeyFramerBase::rotStoredValue(float out[4]) const
{
	uint sz = 0;
	const uint8 *d = defaultValue(sz);
	if (d && sz >= 16) { memcpy(out, d, 16); return true; }
	return false;
}

bool CControlKeyFramerBase::scaleBracketAt0(float out[7]) const
{
	if (keyCount())
	{
		bool l; float f;
		if (const CControlScaleLinear *c = dynamic_cast<const CControlScaleLinear *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			memcpy(out, c->keys()[i].S, 12); memcpy(out + 3, c->keys()[i].Q, 16);
			return true;
		}
		if (const CControlScaleBezier *c = dynamic_cast<const CControlScaleBezier *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			memcpy(out, c->keys()[i].S, 12); memcpy(out + 3, c->keys()[i].Q, 16);
			return true;
		}
		if (const CControlScaleTCB *c = dynamic_cast<const CControlScaleTCB *>(this))
		{
			uint i = kfKeyIndexAt0(c->keys(), keyCount(), l, f);
			memcpy(out, c->keys()[i].S, 12); memcpy(out + 3, c->keys()[i].Q, 16);
			return true;
		}
	}
	return scaleStoredValue(out);
}

bool CControlKeyFramerBase::scaleStoredValue(float out[7]) const
{
	// identity default
	out[0] = out[1] = out[2] = 1.0f;
	out[3] = out[4] = out[5] = 0.0f;
	out[6] = 1.0f;
	uint sz = 0;
	const uint8 *d = defaultValue(sz);
	if (d && sz >= 28) { memcpy(out, d, 12); memcpy(out + 3, d + 12, 16); return true; }
	if (d && sz >= 12) { memcpy(out, d, 12); return true; }
	return false;
}

////////////////////////////////////////////////////////////////////////
// Concrete classes
////////////////////////////////////////////////////////////////////////

// Default-value chunk ids per controller value type
#define PMB_CTRL_DEFAULT_FLOAT_CHUNK_ID 0x2501
// Point3 / Color controllers store their 12-byte default under 0x2501 (same id as the
// float default, but 12 bytes = RGB triple) — observed on every light-color Bezier Point3
// in stuff/animated_light/fyros_city_animated_lights.max.
#define PMB_CTRL_DEFAULT_POINT3_CHUNK_ID 0x2501
#define PMB_CTRL_DEFAULT_POS_CHUNK_ID 0x2503
#define PMB_CTRL_DEFAULT_ROT_CHUNK_ID 0x2504
#define PMB_CTRL_DEFAULT_SCALE_CHUNK_ID 0x2505

// Key-table chunk ids
#define PMB_CTRL_KEYS_LIN_FLOAT_CHUNK_ID 0x2511
#define PMB_CTRL_KEYS_LIN_POS_CHUNK_ID 0x2513
#define PMB_CTRL_KEYS_LIN_ROT_CHUNK_ID 0x2514
#define PMB_CTRL_KEYS_LIN_SCALE_CHUNK_ID 0x2515
#define PMB_CTRL_KEYS_BEZ_FLOAT_CHUNK_ID 0x2525
#define PMB_CTRL_KEYS_BEZ_POS_CHUNK_ID 0x2526
#define PMB_CTRL_KEYS_BEZ_SCALE_CHUNK_ID 0x2528
#define PMB_CTRL_KEYS_TCB_POS_CHUNK_ID 0x2521
#define PMB_CTRL_KEYS_TCB_ROT_CHUNK_ID 0x2522
#define PMB_CTRL_KEYS_TCB_SCALE_CHUNK_ID 0x2523

// Superclass ids
#define PMB_SCLASS_CONTROL_FLOAT 0x00009003
#define PMB_SCLASS_CONTROL_POINT3 0x00009005
#define PMB_SCLASS_CONTROL_COLOR 0x00009009
#define PMB_SCLASS_CONTROL_POS 0x0000900b
#define PMB_SCLASS_CONTROL_ROT 0x0000900c
#define PMB_SCLASS_CONTROL_SCALE 0x0000900d

#define PMB_DEFINE_CONTROL_KEYFRAMER(className, displayName, internalName, classIdA, sclassId, defaultChunk, keyChunk, keyType) \
	className::className(CScene *scene) : CControlKeyFramerBase(scene, defaultChunk, keyChunk, sizeof(keyType)) { } \
	className::~className() { } \
	const ucstring className::DisplayName = ucstring(displayName); \
	const char *className::InternalName = internalName; \
	const NLMISC::CClassId className::ClassId = NLMISC::CClassId(classIdA, 0x00000000); \
	const TSClassId className::SuperClassId = sclassId; \
	const className##ClassDesc className##Desc(&DllPluginDescBuiltin); \
	bool className::inherits(const NLMISC::CClassId classId) const \
	{ \
		if (classId == classDesc()->classId()) return true; \
		return CControlKeyFramerBase::inherits(classId); \
	} \
	const ISceneClassDesc *className::classDesc() const { return &className##Desc; }

PMB_DEFINE_CONTROL_KEYFRAMER(CControlPosLinear, "Linear Position", "ControlPosLinear", 0x00002002, PMB_SCLASS_CONTROL_POS, PMB_CTRL_DEFAULT_POS_CHUNK_ID, PMB_CTRL_KEYS_LIN_POS_CHUNK_ID, CStorageLinPoint3Key)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlRotLinear, "Linear Rotation", "ControlRotLinear", 0x00002003, PMB_SCLASS_CONTROL_ROT, PMB_CTRL_DEFAULT_ROT_CHUNK_ID, PMB_CTRL_KEYS_LIN_ROT_CHUNK_ID, CStorageLinRotKey)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlScaleLinear, "Linear Scale", "ControlScaleLinear", 0x00002004, PMB_SCLASS_CONTROL_SCALE, PMB_CTRL_DEFAULT_SCALE_CHUNK_ID, PMB_CTRL_KEYS_LIN_SCALE_CHUNK_ID, CStorageLinScaleKey)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlFloatLinear, "Linear Float", "ControlFloatLinear", 0x00002001, PMB_SCLASS_CONTROL_FLOAT, PMB_CTRL_DEFAULT_FLOAT_CHUNK_ID, PMB_CTRL_KEYS_LIN_FLOAT_CHUNK_ID, CStorageLinFloatKey)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlFloatBezier, "Bezier Float", "ControlFloatBezier", 0x00002007, PMB_SCLASS_CONTROL_FLOAT, PMB_CTRL_DEFAULT_FLOAT_CHUNK_ID, PMB_CTRL_KEYS_BEZ_FLOAT_CHUNK_ID, CStorageBezFloatKey)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlPosBezier, "Bezier Position", "ControlPosBezier", 0x00002008, PMB_SCLASS_CONTROL_POS, PMB_CTRL_DEFAULT_POS_CHUNK_ID, PMB_CTRL_KEYS_BEZ_POS_CHUNK_ID, CStorageBezPoint3Key)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlPoint3Bezier, "Bezier Point3", "ControlPoint3Bezier", 0x0000200a, PMB_SCLASS_CONTROL_POINT3, PMB_CTRL_DEFAULT_POINT3_CHUNK_ID, PMB_CTRL_KEYS_BEZ_POS_CHUNK_ID, CStorageBezPoint3Key)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlColorBezier, "Bezier Color", "ControlColorBezier", 0x00002011, PMB_SCLASS_CONTROL_COLOR, PMB_CTRL_DEFAULT_POINT3_CHUNK_ID, PMB_CTRL_KEYS_BEZ_POS_CHUNK_ID, CStorageBezPoint3Key)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlScaleBezier, "Bezier Scale", "ControlScaleBezier", 0x00002010, PMB_SCLASS_CONTROL_SCALE, PMB_CTRL_DEFAULT_SCALE_CHUNK_ID, PMB_CTRL_KEYS_BEZ_SCALE_CHUNK_ID, CStorageBezScaleKey)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlPosTCB, "TCB Position", "ControlPosTCB", 0x00442312, PMB_SCLASS_CONTROL_POS, PMB_CTRL_DEFAULT_POS_CHUNK_ID, PMB_CTRL_KEYS_TCB_POS_CHUNK_ID, CStorageTCBPoint3Key)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlRotTCB, "TCB Rotation", "ControlRotTCB", 0x00442313, PMB_SCLASS_CONTROL_ROT, PMB_CTRL_DEFAULT_ROT_CHUNK_ID, PMB_CTRL_KEYS_TCB_ROT_CHUNK_ID, CStorageTCBRotKey)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlScaleTCB, "TCB Scale", "ControlScaleTCB", 0x00442315, PMB_SCLASS_CONTROL_SCALE, PMB_CTRL_DEFAULT_SCALE_CHUNK_ID, PMB_CTRL_KEYS_TCB_SCALE_CHUNK_ID, CStorageTCBScaleKey)
PMB_DEFINE_CONTROL_KEYFRAMER(CControlPoint3TCB, "TCB Point3", "ControlPoint3TCB", 0x00442314, PMB_SCLASS_CONTROL_POINT3, PMB_CTRL_DEFAULT_POINT3_CHUNK_ID, PMB_CTRL_KEYS_TCB_POS_CHUNK_ID, CStorageTCBPoint3Key)

#undef PMB_DEFINE_CONTROL_KEYFRAMER

////////////////////////////////////////////////////////////////////////
// Key edits
////////////////////////////////////////////////////////////////////////

bool CControlFloatLinear::setKeys(const std::vector<CStorageLinFloatKey> &keys, std::string &err)
{
	if (!layoutVersionKnown(err)) return false;
	if (!keyTable())
	{
		err = "the controller has no key table chunk";
		return false;
	}
	if (keys.empty())
	{
		err = "a Linear Float controller keeps at least one key (making the parameter constant is a structural edit)";
		return false;
	}
	if (!keysWritableAtFileTime(err)) return false;
	if (keyTable()->Value.size() % sizeof(CStorageLinFloatKey) != 0)
	{
		err = "the key table of the controller is " + NLMISC::toString((uint32)keyTable()->Value.size()) + " bytes, not a whole number of keys: its layout is not known";
		return false;
	}
	for (size_t i = 1; i < keys.size(); ++i)
	{
		if (keys[i].Time <= keys[i - 1].Time)
		{
			err = "key times must be strictly increasing";
			return false;
		}
	}
	if (!rangeWritable(err)) return false;
	sint32 rs, re;
	const bool hasRange = range(rs, re);
	writeKeyTable(&keys[0], (uint)keys.size());
	if (hasRange) setRange(keys[0].Time, keys[keys.size() - 1].Time);
	return true;
}

bool CControlFloatLinear::setKeys(const std::vector<sint32> &times, const std::vector<float> &values, std::string &err)
{
	if (times.size() != values.size())
	{
		err = "as many key times as key values are needed";
		return false;
	}
	const uint old = keyCount();
	if (!old)
	{
		err = "the controller has no stored key to take the key flags from";
		return false;
	}
	std::vector<CStorageLinFloatKey> keys(times.size());
	for (size_t i = 0; i < times.size(); ++i)
	{
		keys[i].Time = times[i];
		// The low four flag bits are the key selection state (0xf on keys stored selected, 0
		// otherwise): an added key is not selected.
		keys[i].Flags = i < old ? this->keys()[i].Flags : (this->keys()[old - 1].Flags & ~(uint32)0xf);
		keys[i].Val = values[i];
	}
	return setKeys(keys, err);
}

bool CControlFloatBezier::setKeyValue(uint index, float value, std::string &err)
{
	if (!layoutVersionKnown(err) || !keyTableWritable(err)) return false;
	if (index >= keyCount())
	{
		err = "no key " + NLMISC::toString(index);
		return false;
	}
	CStorageBezFloatKey *k = (CStorageBezFloatKey *)nlVectorData(keyTable()->Value);
	k[index].Val = value;
	return true;
}

bool CControlFloatBezier::setKeyTime(uint index, sint32 time, std::string &err)
{
	if (!layoutVersionKnown(err) || !keyTableWritable(err) || !rangeWritable(err)) return false;
	const uint n = keyCount();
	if (index >= n)
	{
		err = "no key " + NLMISC::toString(index);
		return false;
	}
	CStorageBezFloatKey *k = (CStorageBezFloatKey *)nlVectorData(keyTable()->Value);
	if ((index > 0 && time <= k[index - 1].Time) || (index + 1 < n && time >= k[index + 1].Time))
	{
		err = "a key time must stay between the times of its neighbours";
		return false;
	}
	sint32 rs, re;
	const bool hasRange = range(rs, re);
	k[index].Time = time;
	if (hasRange) setRange(k[0].Time, k[n - 1].Time);
	return true;
}

////////////////////////////////////////////////////////////////////////
// The value of a float controller at tick 0
////////////////////////////////////////////////////////////////////////

namespace {

// The key holding the value at tick 0 of a keyed float controller: before the first key the first,
// after the last the last, else the key at tick 0. False when tick 0 lies between two keys.
bool keyAt0(const std::vector<sint32> &times, uint &key)
{
	const uint n = (uint)times.size();
	if (times[0] >= 0) key = 0;
	else if (times[n - 1] <= 0) key = n - 1;
	else
	{
		for (uint k = 0; k < n; ++k)
		{
			if (times[k] == 0)
			{
				key = k;
				return true;
			}
		}
		return false;
	}
	return true;
}

// The shared rule of canSetValueAt0: a controller without keys has a 4-byte value of its own; with
// keys, tick 0 is on a key, before the first or after the last.
bool canSetFloatAt0(const CControlKeyFramerBase &kf, const std::vector<sint32> &times, std::string &why)
{
	const std::string name = ucstring(kf.classDesc()->displayName()).toUtf8();
	if (kf.keyCount() == 0)
	{
		uint size = 0;
		kf.defaultValue(size);
		if (size == 4) return true;
		why = "its " + name + " controller has neither keys nor a value of its own";
		return false;
	}
	if (!kf.keysWritableAtFileTime(why)) return false;
	uint key;
	if (!keyAt0(times, key))
	{
		why = "frame 0 lies between two keys of its " + name + " controller, where its value is interpolated: put a key at frame 0 in 3ds Max";
		return false;
	}
	return true;
}

} /* anonymous namespace */

bool CControlFloatLinear::canSetValueAt0(std::string &why) const
{
	std::vector<sint32> times;
	for (uint k = 0; k < keyCount(); ++k)
		times.push_back(keys()[k].Time);
	if (!canSetFloatAt0(*this, times, why)) return false;
	// Its keys are written as a whole, which sets the range to their span
	sint32 rs, re;
	if (!times.empty() && range(rs, re) && (rs != times.front() || re != times.back()))
	{
		why = "the range of its Linear Float controller (" + NLMISC::toString(rs) + " to " + NLMISC::toString(re) + ") is not the span of its keys, which writing a key would set";
		return false;
	}
	return true;
}

bool CControlFloatLinear::setValueAt0(float value, std::string &err)
{
	if (!layoutVersionKnown(err) || !canSetValueAt0(err)) return false;
	if (keyCount() == 0)
	{
		if (setDefaultFloat(value)) return true;
		err = "the controller's own value cannot be written";
		return false;
	}
	std::vector<sint32> times;
	std::vector<float> values;
	for (uint k = 0; k < keyCount(); ++k)
	{
		times.push_back(keys()[k].Time);
		values.push_back(keys()[k].Val);
	}
	uint key = 0;
	keyAt0(times, key);
	values[key] = value;
	return setKeys(times, values, err);
}

bool CControlFloatBezier::canSetValueAt0(std::string &why) const
{
	std::vector<sint32> times;
	for (uint k = 0; k < keyCount(); ++k)
		times.push_back(keys()[k].Time);
	return canSetFloatAt0(*this, times, why);
}

bool CControlFloatBezier::setValueAt0(float value, std::string &err)
{
	if (!layoutVersionKnown(err) || !canSetValueAt0(err)) return false;
	if (keyCount() == 0)
	{
		if (setDefaultFloat(value)) return true;
		err = "the controller's own value cannot be written";
		return false;
	}
	std::vector<sint32> times;
	for (uint k = 0; k < keyCount(); ++k)
		times.push_back(keys()[k].Time);
	uint key = 0;
	keyAt0(times, key);
	return setKeyValue(key, value, err);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
