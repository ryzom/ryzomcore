/**
 * \file control_keyframer.h
 * \brief CControlKeyFramer
 * \date 2026-07-06
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Claude Opus 5.5
 * \author Claude Opus 5.6
 * Typed classes for the builtin keyframe animation controllers (Linear / Bezier / TCB
 * position, rotation, scale and float variants).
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

#ifndef PIPELINE_CONTROL_KEYFRAMER_H
#define PIPELINE_CONTROL_KEYFRAMER_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "reference_target.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

/**
 * The value of a controller at a time that the tools do not read: thrown by the readers of a value at a time
 * (CControlKeyFramerBase::floatValueAt and the others) where neither the value the file stores holds there nor the
 * keys are evaluated there (CControlKeyFramerBase::keysValueAt says what is not), and where the time is that of a file
 * that does not store it, so that no value of another time stands in for it. A reader that knows the node the
 * controller drives sets Node (setNode), and the export of that node fails with the message.
 */
struct EValueAtTime : public NLMISC::Exception
{
	EValueAtTime(const std::string &controller, const NLMISC::CClassId &classId, sint32 ticks, const std::string &timeText, const std::string &why,
	    bool given = false);
	/// At the time of a file that does not store it
	EValueAtTime(const std::string &controller, const NLMISC::CClassId &classId, const std::string &why);
	virtual ~EValueAtTime() NL_OVERRIDE { }

	/// The display name of the class of the controller, and its class id
	std::string Controller;
	NLMISC::CClassId ClassId;
	/// The time, in ticks, and as a message says it ("frame 50"); not known for a file that does not store its time (tick 0,
	/// "the time of its file")
	sint32 Ticks;
	bool TimeKnown;
	std::string TimeText;
	/// Why its value there is not read
	std::string Why;
	/// The time is a frame the scene was given to be read at (CScene::setGivenFrame), not the time of its file
	bool Given;
	/// The node whose value it is, when a reader knows it
	std::string Node;
	/// The material whose value it is, and the parameter of it ("U offset of texture slot 2"), when readers know them: the
	/// value is not one of the node then, which the node only uses
	std::string Material;
	std::string Parameter;

	/// "its Bezier Float controller (0x00002007, 0x00000000) has no value at frame 50 that the tools read: why", and the
	/// remedy, with "the parameter 'P' of the material 'M': " in front when they are known, and "node 'NAME': " in front of
	/// all when the node is known (what() gives the same); at a given frame "at frame 25, the given frame,"
	std::string text() const;
	/// Names the node, for a reader that knows it and passes the exception on (a node already named stays)
	void setNode(const std::string &node);
	/// Names the material, as setNode (a material already named, the innermost one, stays)
	void setMaterial(const std::string &material);
	/// Names the parameter, for a reader that knows it and passes the exception on: the first reader names it, each reader
	/// after it the part that holds it ("U offset", then "U offset of texture slot 2")
	void qualifyParameter(const std::string &part);
};

/**
 * Key record layouts as stored in the .max key-table chunks: little-endian dwords, no
 * padding (corpus-verified: every table's byte size is an exact multiple of the record size).
 *
 * Common fields: Time is in the modelling program's ticks (4800/s, 160/frame); Flags is the key-flags dword
 * (Bezier: tangent types at bits 7..9 in / 10..12 out, BEZKEY_STEP = 2).
 *
 * The tangents of keys whose type is not custom, the tangents of TCB keys, and the rotation quaternions of TCB keys are
 * what the modelling program made of the keys when the file was saved. It makes them again when it has loaded a file
 * (KEYINTERPOLATION). They are preserved verbatim for roundtrip, as the "Extra" fields, whose meaning is not known.
 */

/// Linear Position (0x2002, 0) — chunk 0x2513
struct CStorageLinPoint3Key
{
	sint32 Time;
	uint32 Flags;
	float Val[3];
};

/// Linear Rotation (0x2003, 0) — chunk 0x2514. Quat is the ABSOLUTE key rotation (x,y,z,w);
/// the reference exporter's ILinRotKey conversion negates w for NeL.
struct CStorageLinRotKey
{
	sint32 Time;
	uint32 Flags;
	float Quat[4];
};

/// Linear Scale (0x2004, 0) — chunk 0x2515. Max ScaleValue: per-axis scale S plus the scale
/// axis system quat Q.
struct CStorageLinScaleKey
{
	sint32 Time;
	uint32 Flags;
	float S[3];
	float Q[4];
};

/// Linear Float (0x2001, 0) — chunk 0x2511
struct CStorageLinFloatKey
{
	sint32 Time;
	uint32 Flags;
	float Val;
};

/// Bezier Float (0x2007, 0) — chunk 0x2525. InTan/OutTan are in value units per tick, InTan with the sign turned (the value
/// of its handle less that of the key); InLen/OutLen are the lengths of the handles, in parts of the span, -1 where
/// there is no span
struct CStorageBezFloatKey
{
	sint32 Time;
	uint32 Flags;
	float Val;
	float InTan;
	float OutTan;
	float InLen;
	float OutLen;
};

/// Bezier Position / Point3 (0x2008, 0) — chunk 0x2526. InTan/OutTan are in value units per
/// tick (the reference exporter multiplies by 4800 for NeL's per-second convention). InLen/OutLen as for Bezier Float.
struct CStorageBezPoint3Key
{
	sint32 Time;
	uint32 Flags;
	float Val[3];
	float InTan[3];
	float OutTan[3];
	float InLen[3];
	float OutLen[3];
	float Extra[3];
};

/// Bezier Scale (0x2010, 0), chunk 0x2528. Layout resolved against the fauna direct-reference
/// anims (plante_carnivore family carries the first corpus keys with nonzero tangents;
/// character corpus is zero-tangents throughout). After S[3]+Q[4], four 7-float blocks at
/// stride 7 = {InTan, OutTan, InLen, OutLen}, each block = vec3 data + 3 zero floats + a
/// constant 1.0 tail. OutTan sits at floats [14..16]; InLen carries -1 sentinels (default 1/3)
/// on first keys.
struct CStorageBezScaleKey
{
	sint32 Time;
	uint32 Flags;
	float S[3];
	float Q[4];
	float InTan[3];
	float InTanPad[4]; // 3 zeros + 1.0 block tail
	float OutTan[3];
	float OutTanPad[4]; // 3 zeros + 1.0 block tail
	float InLen[3]; // -1 sentinels = default 1/3
	float InLenPad[4]; // 3 zeros + 1.0 block tail
	float OutLen[3];
	float OutLenPad[4]; // 3 zeros + 1.0 block tail
};

/// TCB Position / Point3 (0x442312, 0) — chunk 0x2521. InTan/OutTan are the tangents of the spans arriving at and leaving
/// the key, in value units per span.
struct CStorageTCBPoint3Key
{
	sint32 Time;
	uint32 Flags;
	float Val[3];
	float Tens, Cont, Bias, EaseIn, EaseOut;
	float InTan[3];
	float OutTan[3];
};

/// TCB Rotation (0x442313, 0) — chunk 0x2522. AbsQuat is the cumulative absolute rotation at
/// this key; Axis+Angle is the RELATIVE angle-axis from the previous key (axis in world space)
/// — this is what the modelling program's GetKey returns in ITCBRotKey.val and what the reference exporter
/// converts to NeL's CKeyTCBQuat (with the angle negated). InQuat/OutQuat are the inner rotations of the spans arriving
/// at and leaving the key.
struct CStorageTCBRotKey
{
	sint32 Time;
	uint32 Flags;
	float AbsQuat[4];
	float Tens, Cont, Bias, EaseIn, EaseOut;
	float Axis[3];
	float Angle;
	float InQuat[4];
	float OutQuat[4];
};

/// TCB Scale (0x442315, 0) — chunk 0x2523. Max ScaleValue (per-axis S + axis-system quat Q)
/// followed by the TCB params, same field order as the other TCB records; decoded against
/// weapon-box scale tracks in the character anim corpus (fy_hof_a_stun_end Ma_Epee2M et al).
struct CStorageTCBScaleKey
{
	sint32 Time;
	uint32 Flags;
	float S[3];
	float Q[4];
	float Tens, Cont, Bias, EaseIn, EaseOut;
	float InTan[3]; // of S, in value units per span
	float InTanPad[4];
	float OutTan[3];
	float OutTanPad[4];
};

/**
 * \brief CControlKeyFramerBase
 * \date 2026-07-06
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * Shared machinery for the typed keyframe controllers. Claims the controller's known chunks
 * head-first in file order (default value, 0x2500, 0x3002, 0x3003 range, 0x2532/33/34,
 * key table, 0x3005), stopping at the first unrecognized id so unknown chunks stay orphaned
 * pass-through. All claimed chunks are re-emitted verbatim in original order by build();
 * the key table and range are additionally exposed through typed read accessors. The raw
 * bytes remain authoritative (no authoring direction yet), so roundtrip is byte-exact by
 * construction.
 */
class CControlKeyFramerBase : public CReferenceTarget
{
public:
	CControlKeyFramerBase(CScene *scene, uint16 defaultChunkId, uint16 keyChunkId, uint keySize);
	virtual ~CControlKeyFramerBase() NL_OVERRIDE;

	// inherited
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;
	virtual void init() NL_OVERRIDE;
	virtual void toStringLocal(std::ostream &ostream, const std::string &pad = "", uint filter = 0) const NL_OVERRIDE;

	// read access
	/// Number of keys in the key table (0 when absent or when the table size is not an exact
	/// multiple of the record size — the latter never happens in the corpus, but a variant
	/// layout degrades to "no typed keys" rather than misreading).
	uint keyCount() const;
	/// Raw pointer to the first key record, NULL when keyCount() == 0.
	const void *keyData() const;
	/// Default value bytes (chunk 0x2503/0x2504/0x2505/0x2501 depending on the controller
	/// type), NULL when absent. Size returned in sizeOut.
	const uint8 *defaultValue(uint &sizeOut) const;
	/// Controller time range from chunk 0x3003 (Max Interval, 2 x sint32 ticks).
	bool range(sint32 &start, sint32 &end) const;
	/// The chunks claimed off the head of the object, in file order (diagnostics).
	inline const TStorageObjectContainer &claimedChunks() const { return m_Claimed; }

	/// Rewrite the 0x3003 range in place. False when the controller stores no range chunk of
	/// the expected size (adding one is a structural edit).
	bool setRange(sint32 start, sint32 end);
	/// Rewrite a 4-byte default value (the value of a float controller without keys) in place.
	/// False when the controller stores no default value chunk of that size.
	bool setDefaultFloat(float value);
	/// The controller stores a key table chunk (a controller without keys has its value of its own)
	inline bool hasKeyTable() const { return m_KeyTable != nullptr; }
	/// The key table holds whole keys of this controller's key size, and the file is saved at tick 0
	/// (keysWritableAtFileTime); why otherwise
	bool keyTableWritable(std::string &why) const;
	/// Whether the keys can be edited: in a file saved at tick 0. A file saved at another time stores the value of the
	/// controller at that time, which the readers take there (floatValueAt and the others) and which an edit of the keys
	/// would leave as it was. This holds of the time the file stores, also when the scene is read at another frame
	/// (CScene::setGivenFrame): the tools read the file again at the frame it was saved at, where they take that stored
	/// value (whether the modelling program keeps it when it opens the file there is not known). why says so otherwise
	bool keysWritableAtFileTime(std::string &why) const;
	/// No range chunk, or one of 8 bytes (the start and end a key edit writes); why otherwise
	bool rangeWritable(std::string &why) const;

	//! \name Value of the keys at a time
	//@{
	/// The value the keys give at a time, in ticks, as the modelling program evaluates them (KEYINTERPOLATION): between
	/// two keys, and before the first and after the last as the out-of-range types of the controller say. \a out takes as
	/// many values as the class has: 1 for a float, 3 for a position, point3 or color, 4 for a rotation, 7 for a scale (s,
	/// then q). False with why for what is not evaluated: keys that are missing, not whole or not in the order of their
	/// times, an ease or a multiplier curve, a tangent type that is not known, the handles of a key set free of their
	/// times or a custom one of a length other than a third of the span, a key passed at a constant speed, a rotation of
	/// more than one full turn between two keys, or whose first key stores another rotation than its axis and angle give
	/// (its stored value has it), the linear and the identity out-of-range type of a rotation, and the
	/// identity type of all others.
	bool keysValueAt(sint32 ticks, float *out, std::string &why) const;
	//@}

	//! \name Value at a time
	//! The value this controller drives at a time, in ticks, as the modelling program evaluates it, read from what the
	//! file holds (the probes P_keyed_default, whose file saved at frame 50 the tests read, and P_key_eval):
	//! - in a scene read at tick 0, at tick 0: the value of the keys there, else the stored value. At a key of a TCB
	//!   Rotation the rotation as the key stores it, as the tools have read every file of the graphics folder: the
	//!   program's evaluation is the same but for the last bits. Where a key stores another rotation than its axis and
	//!   angle give, the stored value while it holds;
	//! - a controller without keys has one value at every time, its stored value (K1 and K5 of the first probe: the values
	//!   the program printed at frames 0, 50 and 100 are the stored ones);
	//! - the stored value is the program's own evaluation at the last time it evaluated the controller before the save,
	//!   and holds over the interval chunk 0x2500 stores: a time in that interval takes it (the keyed controllers of
	//!   the probe hold over 8000 to 8000 the values the program printed at frame 50, and over 0 to 0 in its file saved
	//!   at frame 0 those of frame 0). The program gives it too when it has loaded the file, until it evaluates the
	//!   controller at a time out of the interval. Not where the controller repeats its keys with an offset out of their range: the
	//!   interval is that of the time in the range which the value was evaluated from;
	//! - anywhere else the value of the keys (keysValueAt). Where that is not evaluated EValueAtTime is thrown, never a
	//!   value of another time.
	//! Raw component form (no external math types). Returns false when the controller holds no value of the width (no
	//! stored value of the size). `out` widths: float[1] / pos float[3] / rot quat float[4] / scale float[7] (per-axis
	//! scale s[0..2] + axis-system quat q[3..6]); the rotation in the convention the file stores.
	//@{
	bool floatValueAt(sint32 ticks, float &out) const;
	bool posValueAt(sint32 ticks, float out[3]) const;
	bool rotValueAt(sint32 ticks, float out[4]) const;
	bool scaleValueAt(sint32 ticks, float out[7]) const;
	//@}

	//! \name Value at the time of the file
	//! The value at the time the file was saved at (CSceneClass::fileTime: the time slider the artist saved with, at
	//! which the export plugin evaluates the scene in that session; its scripted build opens a file at frame 0). For a
	//! file that does not store its time, a controller without keys gives its stored value, and one with keys throws
	//! EValueAtTime.
	//@{
	bool floatValue(float &out) const;
	bool posValue(float out[3]) const;
	bool rotValue(float out[4]) const;
	bool scaleValue(float out[7]) const;
	//@}

	//! \name Stored value
	//! The value the controller holds of its own whatever keys it has: its default-value chunk. It is the program's
	//! evaluation of the controller at the last time it evaluated it before the save, over the interval of
	//! storedInterval (see the values at a time). The skeleton export takes it in a file saved at tick 0, as the
	//! reference skeletons hold it: for 22 bones of 19 skeleton files it differs from the key table read at tick 0. The
	//! same widths as the values at a time. False when the controller holds no default-value chunk of the size.
	//@{
	bool floatStoredValue(float &out) const;
	bool posStoredValue(float out[3]) const;
	bool rotStoredValue(float out[4]) const;
	bool scaleStoredValue(float out[7]) const;
	/// The interval the stored value holds over (chunk 0x2500: its first and its last tick). False when the controller
	/// stores no 8-byte interval.
	bool storedInterval(sint32 &start, sint32 &end) const;
	//@}

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

	/// Replace the key table with \a count records of the controller's key size. False when the
	/// controller has no key table chunk.
	bool writeKeyTable(const void *keys, uint count);
	/// The key table chunk, NULL when absent (for in-place record edits)
	inline CStorageRaw *keyTable() { return m_KeyTable; }

private:
	bool isKnownChunkId(uint16 id) const;

	/// Where the value at a time comes from
	enum TValueSource
	{
		/// The stored value
		ValueStored,
		/// The keys, whose value is given
		ValueKeys
	};
	/// Where the value at the time comes from, with the value of the keys when it is they (\a count values, as the class
	/// has; the stored value is taken for a class of another count, which holds none); throws EValueAtTime where none
	/// gives it
	TValueSource valueSourceAt(sint32 ticks, float *keysValue, uint count) const;
	/// The time of the file, for the values at the time of the file; false for a file that does not store it, when the
	/// controller has no keys (its stored value is its value then); throws EValueAtTime when it has keys
	bool timeOfFile(sint32 &ticks) const;
	/// The controller holds no key (no key table, or an empty one)
	bool keyless() const;

	/// The first chunk claimed off the head of the object with the id, as a container; NULL when there is none
	const CStorageContainer *claimedContainer(uint16 id) const;
	/// The time of a key
	sint32 keyTime(uint key) const;
	/// What the controller does before its first (KEYINTERPOLATION::TOutOfRange), or after its last key
	uint32 outOfRangeType(bool before) const;
	/// The value of the keys at a time from the first to the last key, both included
	bool keysValueInRange(sint32 ticks, float *out, std::string &why) const;
	/// The rotation of a TCB Rotation key as the key stores it, in place of the one its axis and angle give, where the time
	/// is at a key or the controller holds the first or the last there. False where the two are not the same but for
	/// rounding, the rotation left as it was
	bool storedRotationAtKey(sint32 ticks, float *rotation) const;

	uint16 m_DefaultChunkId;
	uint16 m_KeyChunkId;
	uint m_KeySize;

	/// Chunks claimed off the orphan list head, in original file order; re-emitted verbatim.
	TStorageObjectContainer m_Claimed;

	// Views into m_Claimed (not owned separately)
	CStorageRaw *m_KeyTable;
	CStorageRaw *m_Default;
	CStorageRaw *m_Range;
	CStorageRaw *m_Interval;

}; /* class CControlKeyFramerBase */

/// Declare one concrete typed controller class. They differ only in identity and key layout.
#define PMB_DECLARE_CONTROL_KEYFRAMER(className, keyType)                                         \
	class className : public CControlKeyFramerBase                                                \
	{                                                                                             \
	public:                                                                                       \
		className(CScene *scene);                                                                 \
		virtual ~className() NL_OVERRIDE;                                                         \
		static const ucstring DisplayName;                                                        \
		static const char *InternalName;                                                          \
		static const NLMISC::CClassId ClassId;                                                    \
		static const TSClassId SuperClassId;                                                      \
		virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;                  \
		virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;                             \
		inline const keyType *keys() const { return (const keyType *)keyData(); }                 \
	};                                                                                            \
	typedef CSceneClassDesc<className> className##ClassDesc;                                      \
	extern const className##ClassDesc className##Desc;

PMB_DECLARE_CONTROL_KEYFRAMER(CControlPosLinear, CStorageLinPoint3Key)
PMB_DECLARE_CONTROL_KEYFRAMER(CControlRotLinear, CStorageLinRotKey)
PMB_DECLARE_CONTROL_KEYFRAMER(CControlScaleLinear, CStorageLinScaleKey)

/**
 * \brief CControlFloatLinear
 * Linear Float (0x2001, 0), the controller of animated texture placement coordinates
 * (waterfalls). Its key table can be replaced: setKeys writes the given keys, sorted by strictly
 * increasing time, and sets the 0x3003 range to the time of the first and the last key, as the
 * corpus stores it (see the census). Making a parameter constant (zero keys) is a structural
 * edit and is refused.
 */
class CControlFloatLinear : public CControlKeyFramerBase
{
public:
	CControlFloatLinear(CScene *scene);
	virtual ~CControlFloatLinear() NL_OVERRIDE;
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;
	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;
	inline const CStorageLinFloatKey *keys() const { return (const CStorageLinFloatKey *)keyData(); }

	/// Replace every key (time in ticks, flags, value) and set the range to the key span.
	bool setKeys(const std::vector<CStorageLinFloatKey> &keys, std::string &err);
	/// Replace every key from times and values. Key i keeps the flags of the stored key i; a
	/// key past the stored count takes the flags of the last stored key without its selection
	/// bits (the low four bits, 0xf on the keys the corpus stores as selected).
	bool setKeys(const std::vector<sint32> &times, const std::vector<float> &values, std::string &err);

	/// Whether setValueAt0 can give the controller a value at tick 0: without keys it holds a 4-byte
	/// value of its own; with keys, tick 0 is on a key, before the first or after the last (that key
	/// holds the value); between two keys the value is interpolated and is not set. The keys are
	/// written as a whole, which sets the range to their span: a range that is not their span is
	/// refused. why says what refuses.
	bool canSetValueAt0(std::string &why) const;
	bool setValueAt0(float value, std::string &err);
};
typedef CSceneClassDesc<CControlFloatLinear> CControlFloatLinearClassDesc;
extern const CControlFloatLinearClassDesc CControlFloatLinearDesc;

/**
 * \brief CControlFloatBezier
 * Bezier Float (0x2007, 0). Existing keys can be moved and given new values in place; the key
 * count, the tangents, the tangent types (key flags) and the interpolation cache fields stay as
 * stored. setKeyTime keeps the keys in strictly increasing time order and moves the 0x3003 range
 * with the first and the last key.
 */
class CControlFloatBezier : public CControlKeyFramerBase
{
public:
	CControlFloatBezier(CScene *scene);
	virtual ~CControlFloatBezier() NL_OVERRIDE;
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;
	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;
	inline const CStorageBezFloatKey *keys() const { return (const CStorageBezFloatKey *)keyData(); }

	bool setKeyValue(uint index, float value, std::string &err);
	bool setKeyTime(uint index, sint32 time, std::string &err);

	/// As CControlFloatLinear::canSetValueAt0 (a key is set in place, the range is kept).
	bool canSetValueAt0(std::string &why) const;
	bool setValueAt0(float value, std::string &err);
};
typedef CSceneClassDesc<CControlFloatBezier> CControlFloatBezierClassDesc;
extern const CControlFloatBezierClassDesc CControlFloatBezierDesc;

PMB_DECLARE_CONTROL_KEYFRAMER(CControlPosBezier, CStorageBezPoint3Key)
// Bezier Point3 (0x200A, CTRL_POINT3 0x9005) and Bezier Color (0x2011, CTRL_COLOR 0x9009)
// share the Position Bezier key table layout (chunk 0x2526): the color / light-group anim
// path. Same storage as CControlPosBezier; distinct class ids so the ClassDirectory3 lookup
// instantiates the typed keyframer instead of a raw unknown.
PMB_DECLARE_CONTROL_KEYFRAMER(CControlPoint3Bezier, CStorageBezPoint3Key)
PMB_DECLARE_CONTROL_KEYFRAMER(CControlColorBezier, CStorageBezPoint3Key)
PMB_DECLARE_CONTROL_KEYFRAMER(CControlScaleBezier, CStorageBezScaleKey)
PMB_DECLARE_CONTROL_KEYFRAMER(CControlPosTCB, CStorageTCBPoint3Key)
PMB_DECLARE_CONTROL_KEYFRAMER(CControlRotTCB, CStorageTCBRotKey)
PMB_DECLARE_CONTROL_KEYFRAMER(CControlScaleTCB, CStorageTCBScaleKey)
// TCB Point3 (0x442314) — same keys as TCB Position, color/point3 role.
PMB_DECLARE_CONTROL_KEYFRAMER(CControlPoint3TCB, CStorageTCBPoint3Key)

#undef PMB_DECLARE_CONTROL_KEYFRAMER

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_CONTROL_KEYFRAMER_H */

/* end of file */
