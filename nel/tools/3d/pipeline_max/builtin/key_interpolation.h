/**
 * \file key_interpolation.h
 * \brief The interpolation of the keys of the builtin key controllers
 * \date 2026-12-22
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 * How the modelling program evaluates the keys of its Linear, Bezier and TCB controllers between
 * two keys, past the first and the last key, and which tangents it gives them.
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

#ifndef PIPELINE_KEY_INTERPOLATION_H
#define PIPELINE_KEY_INTERPOLATION_H
#include <nel/misc/types_nl.h>

// STL includes
#include <vector>

// NeL includes

// Project includes

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

struct CStorageTCBRotKey;

/**
 * The interpolation of keys as the modelling program does it, fitted on the values it printed (the probe P_key_eval) and
 * checked on controllers of the graphics data nothing was fitted on. Every operation of single values is rounded to
 * single precision, in the order written here; what is written as double is double. How close each is, against the
 * values the program printed: what is said to be exact gave every one of them to the bit.
 *
 * u is the place between the keys: (ticks - time of the earlier key) / (time between the keys), in single precision.
 */
namespace KEYINTERPOLATION {

//! \name Key flags
//@{
/// The tangent types of a Bezier key, three bits each side: bits 7 to 9 arriving at the key, bits 10 to 12 leaving it
enum TTangentType
{
	TangentSmooth = 0,
	TangentLinear = 1,
	TangentStep = 2,
	TangentFast = 3,
	TangentSlow = 4,
	/// Set by hand; also the type of an auto tangent, which the flags of the key do not tell (the chunks 0x2532 to
	/// 0x2534 of the controller hold a bit per key)
	TangentCustom = 5
};
/// The handles of the key are set free of their times: their lengths count (no graphics file has one)
const uint32 KeyFlagFreeHandle = 0x00100000;
/// The key is passed at a constant speed (no graphics file has one)
const uint32 KeyFlagConstantVelocity = 0x00008000;

inline uint keyInType(uint32 flags) { return (flags >> 7) & 7; }
inline uint keyOutType(uint32 flags) { return (flags >> 10) & 7; }
//@}

//! \name Out of the range of the keys
//@{
/// What a controller does before its first and after its last key (chunk 0x8499: 0x3000 before, 0x3001 after)
enum TOutOfRange
{
	OutConstant = 1,
	OutCycle = 2,
	OutLoop = 3,
	OutPingPong = 4,
	OutLinear = 5,
	OutIdentity = 6,
	OutRelativeRepeat = 7
};
/// The time in the range [start, end] a time out of it repeats, end > start
sint32 cycleTime(sint32 start, sint32 end, sint32 ticks);
/// How many times the range is repeated to reach the time (1 just out of it)
sint32 cycles(sint32 start, sint32 end, sint32 ticks);
//@}

//! \name One value
//@{
/// Between two linear keys. Exact.
float linear(float v0, float v1, float u);

/// The place between two TCB keys with their easing: leaving the earlier key and arriving at the later. Exact.
float ease(float u, float easeOut, float easeIn);
/// Between two TCB keys, u eased, with the tangent leaving the earlier key and the one arriving at the later. Exact.
float hermite(float v0, float v1, float outTangent, float inTangent, float u);

/// One side of a span of Bezier keys: its type, whether a custom side is an auto one, its tangent as the key stores it
/// (per tick, the arriving one with the sign turned) and its length
struct SSide
{
	uint Type;
	bool Auto;
	float Tangent;
	float Length;
};
/// Between two Bezier keys. A step on either side holds the earlier value. Exact when neither side is custom or auto.
/// With such a side the program solves the time of the curve too, in double: within 1 unit of the last place of the
/// larger value for auto sides (which depend on the frame rate), a few for custom ones. ticksPerFrame: 4800 / the
/// frames a second of the scene.
float bezier(sint32 time0, sint32 time1, sint32 ticks, float v0, float v1, const SSide &leaving, const SSide &arriving, double ticksPerFrame);
//@}

//! \name Rotations (x, y, z, w)
//@{
/// From p to q as they are, never turned to the nearer of q and -q. Exact. False when they are nearly opposite, where
/// the program does something that is not measured.
bool slerp(const float p[4], const float q[4], float t, float out[4]);
/// a after b, in the order of sums the program uses. Exact.
void multiply(const float a[4], const float b[4], float out[4]);

/// The rotations of TCB keys the program makes of the axis and angle of each key when it has loaded them, which are in the
/// file only as they were when it was saved: the rotation at each key (exact), and the two inner ones of the
/// spans arriving at and leaving it (within 2 units of the last place; where all stored rotations are those made of the
/// axes and angles the stored inner ones are the program's too and are taken, exact).
struct STCBRotations
{
	struct SKey
	{
		float Rot[4];
		float In[4];
		float Out[4];
	};
	std::vector<SKey> Keys;
	/// The greatest difference of a component between a stored rotation and the one made of the axes and angles
	float FarthestStored;
};
void tcbRotations(const CStorageTCBRotKey *keys, uint count, STCBRotations &out);

/// Between the TCB rotation keys i and i + 1, u not eased. False when it is not measured what the program does: a turn of
/// more than one full turn, or rotations that are nearly opposite otherwise.
bool tcbRotation(const CStorageTCBRotKey *keys, const STCBRotations &rotations, uint i, float u, float out[4]);
//@}

//! \name Tangents
//@{
/// One Bezier key for the tangents: its time, its value, its flags, and whether its custom sides are auto ones
struct SBezierKey
{
	sint32 Time;
	float Value;
	uint32 Flags;
	bool AutoIn;
	bool AutoOut;
};
/// The tangent the program gives a side of a key, as it stores it; the program computes them again when it has loaded a file
/// (every tangent the graphics data stores is the one computed here, within 4 units of the last place). True with the
/// tangent; false for a custom side, which holds its own, and for a side past the first or the last key.
bool bezierTangent(const std::vector<SBezierKey> &keys, uint i, bool leaving, float &tangent);
//@}

} /* namespace KEYINTERPOLATION */

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_KEY_INTERPOLATION_H */

/* end of file */
