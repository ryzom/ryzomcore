/**
 * \file control_keyframer.cpp
 * \brief CControlKeyFramer
 * \date 2026-07-06
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Claude Opus 5.5
 * \author Claude Opus 5.6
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
#include <cmath>
#include <cstddef>
#include <cstring>

// NeL includes
#include <nel/misc/common.h>
#include <nel/misc/debug.h> // nlctassert
#include <nel/misc/ucstring.h>

// Project includes
#include "key_interpolation.h"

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
// The custom tangents of a Bezier controller that are auto ones, a bit per key (chunk 0x2700: the count of keys, then the
// bits): of keys with one on either side, on the arriving, and on the leaving side
#define PMB_CTRL_AUTO_CHUNK_ID 0x2532
#define PMB_CTRL_AUTO_IN_CHUNK_ID 0x2533
#define PMB_CTRL_AUTO_OUT_CHUNK_ID 0x2534
#define PMB_CTRL_AUTO_BITS_CHUNK_ID 0x2700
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

// What the controller does out of the range of its keys: a container of the types before (0x3000) and after it (0x3001),
// before the default value; empty for the constant type. Must be known so the claim loop reaches the key table.
#define PMB_CTRL_OUT_OF_RANGE_CHUNK_ID 0x8499
#define PMB_CTRL_OUT_OF_RANGE_BEFORE_CHUNK_ID 0x3000
#define PMB_CTRL_OUT_OF_RANGE_AFTER_CHUNK_ID 0x3001

EValueAtTime::EValueAtTime(const std::string &controller, const NLMISC::CClassId &classId, const std::string &why)
    : Controller(controller)
    , ClassId(classId)
    , Ticks(0)
    , TimeKnown(false)
    , TimeText("the time of its file")
    , Why(why)
    , Given(false)
{
	_Reason = text();
}

EValueAtTime::EValueAtTime(const std::string &controller, const NLMISC::CClassId &classId, sint32 ticks, const std::string &timeText, const std::string &why,
    bool given)
    : Controller(controller)
    , ClassId(classId)
    , Ticks(ticks)
    , TimeKnown(true)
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
	    + NLMISC::toString("its %s controller (0x%08x, 0x%08x) has no value at %s%s that the tools read: ", Controller.c_str(), ClassId.a(), ClassId.b(),
	        TimeText.c_str(), Given ? ", the given frame," : "")
	    + Why
	    + (TimeKnown ? ". Put a key there, or save the file with the time slider there, which stores its value"
	                 : ". Read the file at frame 0, or save it again, which stores its time");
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
	case PMB_CTRL_AUTO_CHUNK_ID:
	case PMB_CTRL_AUTO_IN_CHUNK_ID:
	case PMB_CTRL_AUTO_OUT_CHUNK_ID:
	case PMB_CTRL_OUT_OF_RANGE_CHUNK_ID:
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

const CStorageContainer *CControlKeyFramerBase::claimedContainer(uint16 id) const
{
	for (TStorageObjectConstIt it = m_Claimed.begin(), end = m_Claimed.end(); it != end; ++it)
		if (it->first == id) return dynamic_cast<const CStorageContainer *>(it->second);
	return nullptr;
}

sint32 CControlKeyFramerBase::keyTime(uint key) const
{
	sint32 time;
	memcpy(&time, (const uint8 *)keyData() + (size_t)key * m_KeySize, 4);
	return time;
}

namespace {

// The dword at an index of the raw chunk of a container; false when it does not hold it
bool dwordOf(const CStorageContainer *container, uint16 id, uint index, uint32 &out)
{
	const CStorageRaw *raw = container ? dynamic_cast<const CStorageRaw *>(container->findStorageObject(id)) : nullptr;
	if (!raw || raw->Value.size() < ((size_t)index + 1) * 4) return false;
	memcpy(&out, nlVectorData(raw->Value) + (size_t)index * 4, 4);
	return true;
}

// Whether the bit of the key is set in a container of the auto tangents
bool autoBit(const CStorageContainer *container, uint key)
{
	uint32 bits;
	return dwordOf(container, PMB_CTRL_AUTO_BITS_CHUNK_ID, 1 + key / 32, bits) && ((bits >> (key % 32)) & 1) != 0;
}

// Where the fields of a key are in its record, for the controllers whose values are interpolated component by component
struct SKeyLayout
{
	uint16 KeyChunkId;
	enum TInterpolation
	{
		Linear,
		Bezier,
		TCB
	} Interpolation;
	uint Components;
	size_t Val;
	/// The axes of a scale (0: not a scale)
	size_t ScaleAxes;
	size_t InTan, OutTan;
	/// The lengths of a Bezier key, or the easing of a TCB key
	size_t InExtent, OutExtent;
};

const SKeyLayout s_KeyLayouts[] = {
	{ PMB_CTRL_KEYS_LIN_FLOAT_CHUNK_ID, SKeyLayout::Linear, 1, offsetof(CStorageLinFloatKey, Val), 0, 0, 0, 0, 0 },
	{ PMB_CTRL_KEYS_LIN_POS_CHUNK_ID, SKeyLayout::Linear, 3, offsetof(CStorageLinPoint3Key, Val), 0, 0, 0, 0, 0 },
	{ PMB_CTRL_KEYS_LIN_SCALE_CHUNK_ID, SKeyLayout::Linear, 3, offsetof(CStorageLinScaleKey, S), offsetof(CStorageLinScaleKey, Q), 0, 0, 0, 0 },
	{ PMB_CTRL_KEYS_BEZ_FLOAT_CHUNK_ID, SKeyLayout::Bezier, 1, offsetof(CStorageBezFloatKey, Val), 0, offsetof(CStorageBezFloatKey, InTan), offsetof(CStorageBezFloatKey, OutTan),
	    offsetof(CStorageBezFloatKey, InLen), offsetof(CStorageBezFloatKey, OutLen) },
	{ PMB_CTRL_KEYS_BEZ_POS_CHUNK_ID, SKeyLayout::Bezier, 3, offsetof(CStorageBezPoint3Key, Val), 0, offsetof(CStorageBezPoint3Key, InTan), offsetof(CStorageBezPoint3Key, OutTan),
	    offsetof(CStorageBezPoint3Key, InLen), offsetof(CStorageBezPoint3Key, OutLen) },
	{ PMB_CTRL_KEYS_BEZ_SCALE_CHUNK_ID, SKeyLayout::Bezier, 3, offsetof(CStorageBezScaleKey, S), offsetof(CStorageBezScaleKey, Q), offsetof(CStorageBezScaleKey, InTan),
	    offsetof(CStorageBezScaleKey, OutTan), offsetof(CStorageBezScaleKey, InLen), offsetof(CStorageBezScaleKey, OutLen) },
	{ PMB_CTRL_KEYS_TCB_POS_CHUNK_ID, SKeyLayout::TCB, 3, offsetof(CStorageTCBPoint3Key, Val), 0, offsetof(CStorageTCBPoint3Key, InTan), offsetof(CStorageTCBPoint3Key, OutTan),
	    offsetof(CStorageTCBPoint3Key, EaseIn), offsetof(CStorageTCBPoint3Key, EaseOut) },
	{ PMB_CTRL_KEYS_TCB_SCALE_CHUNK_ID, SKeyLayout::TCB, 3, offsetof(CStorageTCBScaleKey, S), offsetof(CStorageTCBScaleKey, Q), offsetof(CStorageTCBScaleKey, InTan),
	    offsetof(CStorageTCBScaleKey, OutTan), offsetof(CStorageTCBScaleKey, EaseIn), offsetof(CStorageTCBScaleKey, EaseOut) }
};

const SKeyLayout *keyLayout(uint16 keyChunkId)
{
	for (size_t i = 0; i < sizeof(s_KeyLayouts) / sizeof(s_KeyLayouts[0]); ++i)
		if (s_KeyLayouts[i].KeyChunkId == keyChunkId) return &s_KeyLayouts[i];
	return nullptr;
}

// How far the components of two rotations are apart that are the same but for rounding
const float s_SameRotation = 1e-5f;

inline float floatAt(const uint8 *key, size_t offset, uint component = 0)
{
	float v;
	memcpy(&v, key + offset + component * 4, 4);
	return v;
}

inline uint32 flagsOf(const uint8 *key)
{
	uint32 v;
	memcpy(&v, key + 4, 4);
	return v;
}

// Whether a side of a Bezier key is one the interpolation reproduces; why otherwise
bool bezierSideKnown(uint32 flags, const KEYINTERPOLATION::SSide &side, std::string &why)
{
	if (flags & KEYINTERPOLATION::KeyFlagConstantVelocity)
		why = "a key beside it is passed at a constant speed";
	else if (side.Type > KEYINTERPOLATION::TangentCustom)
		why = NLMISC::toString("a key beside it has the tangent type %u, which the tools do not know", side.Type);
	else if (side.Type == KEYINTERPOLATION::TangentCustom && (flags & KEYINTERPOLATION::KeyFlagFreeHandle))
		why = "the handles of a key beside it are set free of their times";
	else if (side.Type == KEYINTERPOLATION::TangentCustom && !side.Auto && !(fabsf(side.Length - 1.0f / 3.0f) < 1e-3f))
		why = NLMISC::toString("a custom handle of a key beside it is %g of the span long, not a third", side.Length);
	else
		return true;
	return false;
}

// The tangent of a side of a Bezier key: the one it stores, unless the type of the side has one the keys give and that is
// another, which the program then takes (the keys were edited since it was saved)
void currentTangent(const std::vector<KEYINTERPOLATION::SBezierKey> &keys, uint key, bool leaving, float &tangent)
{
	float own;
	if (KEYINTERPOLATION::bezierTangent(keys, key, leaving, own) && !(fabsf(own - tangent) <= 1e-6f * (fabsf(own) + fabsf(tangent)))) tangent = own;
}

} /* anonymous namespace */

uint32 CControlKeyFramerBase::outOfRangeType(bool before) const
{
	uint32 type;
	if (dwordOf(claimedContainer(PMB_CTRL_OUT_OF_RANGE_CHUNK_ID), before ? PMB_CTRL_OUT_OF_RANGE_BEFORE_CHUNK_ID : PMB_CTRL_OUT_OF_RANGE_AFTER_CHUNK_ID, 0, type))
		return type;
	return KEYINTERPOLATION::OutConstant;
}

bool CControlKeyFramerBase::keysValueInRange(sint32 ticks, float *out, std::string &why) const
{
	const uint n = keyCount();
	const uint8 *data = (const uint8 *)keyData();
	// The span the time is in: at a key the one that starts there, at the last key none
	uint i = 0;
	while (i + 1 < n && keyTime(i + 1) <= ticks)
		++i;
	// (of keys at the same time as the first, the first)
	if (ticks == keyTime(0)) i = 0;
	const bool atKey = i + 1 == n || ticks == keyTime(i);
	const uint8 *k0 = data + (size_t)i * m_KeySize;
	const uint8 *k1 = atKey && i + 1 == n ? k0 : k0 + m_KeySize;
	const float u = atKey ? 0.0f : (float)(((double)ticks - (double)keyTime(i)) / ((double)keyTime(i + 1) - (double)keyTime(i)));

	if (const CControlRotLinear *c = dynamic_cast<const CControlRotLinear *>(this))
	{
		if (atKey)
		{
			memcpy(out, c->keys()[i].Quat, 16);
			return true;
		}
		if (KEYINTERPOLATION::slerp(c->keys()[i].Quat, c->keys()[i + 1].Quat, u, out)) return true;
		why = "the rotations of the keys beside it are nearly opposite";
		return false;
	}
	if (const CControlRotTCB *c = dynamic_cast<const CControlRotTCB *>(this))
	{
		KEYINTERPOLATION::STCBRotations rotations;
		KEYINTERPOLATION::tcbRotations(c->keys(), n, rotations);
		for (int v = 0; v < 4; ++v)
		{
			if (!(fabsf(rotations.Keys[0].Rot[v] - c->keys()[0].AbsQuat[v]) <= s_SameRotation))
			{
				// (420 controllers of the graphics data with one key, most of them without an axis: the value the file stores
				// of them is that of the key and holds at every time, but for one that holds at frame 0)
				why = "its first key stores another rotation than its axis and angle give";
				return false;
			}
		}
		if (rotations.FarthestStored != 0.0f && (i == 0 || i + 2 >= n)
		    && (outOfRangeType(true) == KEYINTERPOLATION::OutLoop || outOfRangeType(false) == KEYINTERPOLATION::OutLoop))
		{
			// The inner rotations of the end keys go on over the end of the loop
			why = "it loops, its keys do not store the rotations of their axes and angles, and the tools do not make those of a loop";
			return false;
		}
		// The program evaluates the span at a key too, which does not always give the rotation of the key to the bit
		if (i + 1 < n && keyTime(i) < keyTime(i + 1) && KEYINTERPOLATION::tcbRotation(c->keys(), rotations, i, u, out)) return true;
		if (atKey)
		{
			memcpy(out, rotations.Keys[i].Rot, 16);
			return true;
		}
		why = fabsf(c->keys()[i + 1].Angle) > 6.3f ? "it turns by more than one full turn between the keys beside it"
		                                           : "the rotations of the keys beside it are nearly opposite";
		return false;
	}

	const SKeyLayout *layout = keyLayout(m_KeyChunkId);
	if (!layout)
	{
		why = "the tools do not know its keys";
		return false;
	}
	if (layout->ScaleAxes)
	{
		float q0[4], q1[4];
		memcpy(q0, k0 + layout->ScaleAxes, 16);
		memcpy(q1, k1 + layout->ScaleAxes, 16);
		if (atKey)
			memcpy(out + 3, q0, 16);
		else if (!KEYINTERPOLATION::slerp(q0, q1, u, out + 3))
		{
			why = "the axes of the scales of the keys beside it are nearly opposite";
			return false;
		}
	}
	if (atKey)
	{
		memcpy(out, k0 + layout->Val, layout->Components * 4);
		return true;
	}
	const float eased = layout->Interpolation == SKeyLayout::TCB ? KEYINTERPOLATION::ease(u, floatAt(k0, layout->OutExtent), floatAt(k1, layout->InExtent)) : u;
	std::vector<KEYINTERPOLATION::SBezierKey> keys;
	const CStorageContainer *autoIn = nullptr, *autoOut = nullptr;
	double ticksPerFrame = 0.0;
	if (layout->Interpolation == SKeyLayout::Bezier)
	{
		autoIn = claimedContainer(PMB_CTRL_AUTO_IN_CHUNK_ID);
		autoOut = claimedContainer(PMB_CTRL_AUTO_OUT_CHUNK_ID);
		ticksPerFrame = 4800.0 / (double)frameRate();
		keys.resize(n);
		for (uint k = 0; k < n; ++k)
		{
			keys[k].Time = keyTime(k);
			keys[k].Flags = flagsOf(data + (size_t)k * m_KeySize);
			keys[k].AutoIn = autoBit(autoIn, k);
			keys[k].AutoOut = autoBit(autoOut, k);
		}
	}
	for (uint c = 0; c < layout->Components; ++c)
	{
		const float v0 = floatAt(k0, layout->Val, c), v1 = floatAt(k1, layout->Val, c);
		switch (layout->Interpolation)
		{
		case SKeyLayout::Linear:
			out[c] = KEYINTERPOLATION::linear(v0, v1, u);
			break;
		case SKeyLayout::TCB:
			out[c] = KEYINTERPOLATION::hermite(v0, v1, floatAt(k0, layout->OutTan, c), floatAt(k1, layout->InTan, c), eased);
			break;
		case SKeyLayout::Bezier: {
			for (uint k = 0; k < n; ++k)
				keys[k].Value = floatAt(data + (size_t)k * m_KeySize, layout->Val, c);
			KEYINTERPOLATION::SSide leaving, arriving;
			leaving.Type = KEYINTERPOLATION::keyOutType(keys[i].Flags);
			leaving.Auto = keys[i].AutoOut;
			leaving.Tangent = floatAt(k0, layout->OutTan, c);
			leaving.Length = floatAt(k0, layout->OutExtent, c);
			arriving.Type = KEYINTERPOLATION::keyInType(keys[i + 1].Flags);
			arriving.Auto = keys[i + 1].AutoIn;
			arriving.Tangent = floatAt(k1, layout->InTan, c);
			arriving.Length = floatAt(k1, layout->InExtent, c);
			if (!bezierSideKnown(keys[i].Flags, leaving, why) || !bezierSideKnown(keys[i + 1].Flags, arriving, why)) return false;
			currentTangent(keys, i, true, leaving.Tangent);
			currentTangent(keys, i + 1, false, arriving.Tangent);
			out[c] = KEYINTERPOLATION::bezier(keys[i].Time, keys[i + 1].Time, ticks, v0, v1, leaving, arriving, ticksPerFrame);
			break;
		}
		}
	}
	return true;
}

bool CControlKeyFramerBase::keysValueAt(sint32 ticks, float *out, std::string &why) const
{
	using namespace KEYINTERPOLATION;
	const uint n = keyCount();
	if (!n)
	{
		why = keyless() ? std::string("it has no keys")
		                : NLMISC::toString("its key table is of %u bytes, whose keys the tools do not read", (uint32)m_KeyTable->Value.size());
		return false;
	}
	for (uint k = 1; k < n; ++k)
	{
		if (keyTime(k) < keyTime(k - 1))
		{
			why = "its keys are not in the order of their times";
			return false;
		}
	}
	for (uint k = 0; k < nbReferences(); ++k)
	{
		if (getReference(k))
		{
			why = "an ease or a multiplier curve is on it";
			return false;
		}
	}
	const sint32 first = keyTime(0), last = keyTime(n - 1);
	if (ticks >= first && ticks <= last) return keysValueInRange(ticks, out, why);
	const bool before = ticks < first;
	const uint32 type = first == last ? (uint32)OutConstant : outOfRangeType(before);
	const SKeyLayout *layout = keyLayout(m_KeyChunkId);
	switch (type)
	{
	case OutConstant:
		return keysValueInRange(before ? first : last, out, why);
	case OutCycle:
	case OutLoop:
		return keysValueInRange(cycleTime(first, last, ticks), out, why);
	case OutPingPong: {
		const sint32 t = cycleTime(first, last, ticks);
		return keysValueInRange(cycles(first, last, ticks) % 2 ? first + (last - t) : t, out, why);
	}
	case OutLinear: {
		// Along the first, or the last tick of the range
		if (!layout) break;
		float a[7], b[7];
		if (!keysValueInRange(before ? first : last - 1, a, why) || !keysValueInRange(before ? first + 1 : last, b, why)) return false;
		const float away = (float)((double)ticks - (double)(before ? first : last));
		for (uint c = 0; c < layout->Components; ++c)
		{
			const float step = (float)((double)b[c] - (double)a[c]);
			const float whole = (float)((double)step * (double)away);
			out[c] = (float)((double)(before ? a[c] : b[c]) + (double)whole);
		}
		// (the axes of a scale stay those of the inner end of the first tick, and those of the last)
		if (layout->ScaleAxes) memcpy(out + 3, b + 3, 16);
		return true;
	}
	case OutRelativeRepeat: {
		float a[7], b[7];
		if (!keysValueInRange(cycleTime(first, last, ticks), out, why) || !keysValueInRange(first, a, why) || !keysValueInRange(last, b, why)) return false;
		const sint32 count = cycles(first, last, ticks);
		if (layout)
		{
			for (uint c = 0; c < layout->Components; ++c)
			{
				const float whole = (float)(before ? (double)a[c] - (double)b[c] : (double)b[c] - (double)a[c]);
				const float offset = (float)((double)whole * (double)count);
				out[c] = (float)((double)out[c] + (double)offset);
			}
			return true;
		}
		// A rotation is turned by the turn of the whole range once for each repeat
		const float *from = before ? b : a, *to = before ? a : b;
		const float back[4] = { -from[0], -from[1], -from[2], from[3] };
		float whole[4];
		multiply(back, to, whole);
		for (sint32 k = 0; k < count; ++k)
			multiply(out, whole, out);
		return true;
	}
	default:
		break;
	}
	std::string typeName = NLMISC::toString(type);
	if (type == OutLinear) typeName = "linear";
	if (type == OutIdentity) typeName = "identity";
	why = NLMISC::toString("it goes on %s its %s key with the out-of-range type '%s', which the tools do not reproduce%s", before ? "before" : "after",
	    before ? "first" : "last", typeName.c_str(), layout ? "" : " for a rotation");
	return false;
}

bool CControlKeyFramerBase::storedRotationAtKey(sint32 ticks, float *rotation) const
{
	const CControlRotTCB *c = dynamic_cast<const CControlRotTCB *>(this);
	if (!c) return true;
	const uint n = keyCount();
	uint key = 0;
	if (ticks < keyTime(0) ? outOfRangeType(true) != KEYINTERPOLATION::OutConstant : ticks > keyTime(n - 1) && outOfRangeType(false) != KEYINTERPOLATION::OutConstant)
		return true;
	if (ticks >= keyTime(n - 1) && ticks != keyTime(0))
		key = n - 1;
	else if (ticks > keyTime(0))
	{
		while (keyTime(key) < ticks)
			++key;
		if (keyTime(key) != ticks) return true;
	}
	const float *stored = c->keys()[key].AbsQuat;
	for (int i = 0; i < 4; ++i)
		if (!(fabsf(stored[i] - rotation[i]) <= s_SameRotation)) return false;
	memcpy(rotation, stored, 16);
	return true;
}

CControlKeyFramerBase::TValueSource CControlKeyFramerBase::valueSourceAt(sint32 ticks, float *keysValue, uint count) const
{
	// A class of another count of values holds none of this one
	const SKeyLayout *layout = keyLayout(m_KeyChunkId);
	if (count != (layout ? (layout->ScaleAxes ? 7 : layout->Components) : 4)) return ValueStored;
	// One value at every time
	if (keyless()) return ValueStored;
	// A scene read at tick 0, at tick 0: the keys first (CScene::readTime: a file saved at tick 0, or a file read at frame 0
	// it was given)
	sint32 readTicks = 0;
	std::string why;
	const bool readKnown = readTime(readTicks, why);
	why.clear();
	sint32 start, end;
	const bool hasInterval = storedInterval(start, end);
	const bool holds = hasInterval && start <= ticks && ticks <= end && outOfRangeType(true) != KEYINTERPOLATION::OutRelativeRepeat
	    && outOfRangeType(false) != KEYINTERPOLATION::OutRelativeRepeat;
	if (ticks == 0 && readKnown && readTicks == 0)
	{
		// (at a key that stores another rotation than the axes and angles give, the value the file stores decides)
		if (keysValueAt(ticks, keysValue, why) && (storedRotationAtKey(ticks, keysValue) || !holds)) return ValueKeys;
		if (!keyCount()) return ValueStored;
	}
	// The program's own evaluation, where it holds
	if (holds) return ValueStored;
	if (why.empty() && keysValueAt(ticks, keysValue, why)) return ValueKeys;
	// Nothing proven gives it
	if (keyCount())
		why = NLMISC::toString("it has %u keys, from %s to %s, and ", keyCount(), timeText(keyTime(0)).c_str(), timeText(keyTime(keyCount() - 1)).c_str()) + why;
	if (hasInterval && start <= end)
		why += ", and the value the file stores of it holds from " + timeText(start) + " to " + timeText(end);
	else
		why += ", and the file stores no value of it that holds at any time";
	uint32 frame = 0;
	throw EValueAtTime(ucstring(classDesc()->displayName()).toUtf8(), classDesc()->classId(), ticks, timeText(ticks), why,
	    givenFrame(frame) && readKnown && readTicks == ticks);
}

bool CControlKeyFramerBase::timeOfFile(sint32 &ticks) const
{
	std::string why;
	if (readTime(ticks, why)) return true;
	if (keyless()) return false;
	throw EValueAtTime(ucstring(classDesc()->displayName()).toUtf8(), classDesc()->classId(), why);
}

bool CControlKeyFramerBase::floatValueAt(sint32 ticks, float &out) const
{
	return valueSourceAt(ticks, &out, 1) == ValueKeys || floatStoredValue(out);
}

bool CControlKeyFramerBase::posValueAt(sint32 ticks, float out[3]) const
{
	return valueSourceAt(ticks, out, 3) == ValueKeys || posStoredValue(out);
}

bool CControlKeyFramerBase::rotValueAt(sint32 ticks, float out[4]) const
{
	return valueSourceAt(ticks, out, 4) == ValueKeys || rotStoredValue(out);
}

bool CControlKeyFramerBase::scaleValueAt(sint32 ticks, float out[7]) const
{
	return valueSourceAt(ticks, out, 7) == ValueKeys || scaleStoredValue(out);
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
// The stored value

bool CControlKeyFramerBase::floatStoredValue(float &out) const
{
	uint sz = 0;
	const uint8 *d = defaultValue(sz);
	if (d && sz >= 4) { memcpy(&out, d, 4); return true; }
	return false;
}

bool CControlKeyFramerBase::posStoredValue(float out[3]) const
{
	uint sz = 0;
	const uint8 *d = defaultValue(sz);
	if (d && sz >= 12) { memcpy(out, d, 12); return true; }
	return false;
}

bool CControlKeyFramerBase::rotStoredValue(float out[4]) const
{
	uint sz = 0;
	const uint8 *d = defaultValue(sz);
	if (d && sz >= 16) { memcpy(out, d, 16); return true; }
	return false;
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
