/**
 * \file key_interpolation.cpp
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

#include <nel/misc/types_nl.h>
#include "key_interpolation.h"

// STL includes
#include <algorithm>
#include <cmath>
#include <cstring>

// NeL includes

// Project includes
#include "control_keyframer.h"

using namespace std;

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {
namespace KEYINTERPOLATION {

namespace {

// The value rounded to single precision. The functions below round every operation by it, so that neither the precision
// a compiler keeps between operations nor a contraction of two of them changes a value.
inline float r(double v)
{
	volatile float f = (float)v;
	return f;
}

// Single precision products, sums and differences: a double holds the exact product of two singles, and rounding a double
// sum of two singles to single gives their single sum
inline float mul(float a, float b) { return r((double)a * (double)b); }
inline float add(float a, float b) { return r((double)a + (double)b); }
inline float sub(float a, float b) { return r((double)a - (double)b); }
inline float quot(float a, float b) { return r((double)a / (double)b); }

// 1/3, the length of a handle that is not custom
const float s_Third = 1.0f / 3.0f;
// Below it (measured: between 9.54e-7 and 1.01e-6) the angle between two rotations counts as none
const double s_NearlySame = 1e-6;
// How near a full turn the program takes an angle for one
const double s_FullTurnMargin = 1e-5;
const double s_Pi = 3.14159265358979323846;

} /* anonymous namespace */

// ---------------------------------------------------------------------------------------------
// Out of the range of the keys

sint32 cycleTime(sint32 start, sint32 end, sint32 ticks)
{
	// (the remainder takes the sign of the time from the start)
	const sint32 rest = (sint32)(((sint64)ticks - start) % ((sint64)end - start));
	return ticks < start ? end + rest : start + rest;
}

sint32 cycles(sint32 start, sint32 end, sint32 ticks)
{
	const sint64 length = (sint64)end - start;
	if (ticks < start) return (sint32)(((sint64)start - ticks) / length + 1);
	if (ticks > end) return (sint32)(((sint64)ticks - end) / length + 1);
	return 0;
}

// ---------------------------------------------------------------------------------------------
// One value

float linear(float v0, float v1, float u)
{
	return add(mul(sub(1.0f, u), v0), mul(u, v1));
}

float ease(float u, float easeOut, float easeIn)
{
	if (u == 0.0f || u == 1.0f) return u;
	float e0 = easeOut, e1 = easeIn;
	float s = add(e0, e1);
	if (s == 0.0f) return u;
	if (s > 1.0f)
	{
		s = quot(1.0f, s);
		e0 = mul(e0, s);
		e1 = mul(e1, s);
	}
	const float k = quot(1.0f, sub(sub(2.0f, e0), e1));
	if (u < e0) return mul(mul(quot(k, e0), u), u);
	if (u < sub(1.0f, e1)) return mul(k, sub(mul(2.0f, u), e0));
	const float d = sub(1.0f, u);
	return sub(1.0f, mul(mul(quot(k, e1), d), d));
}

float hermite(float v0, float v1, float outTangent, float inTangent, float u)
{
	const float u2 = mul(u, u);
	const float u3 = mul(u2, u);
	const float h1 = sub(mul(3.0f, u2), mul(2.0f, u3));
	const float h0 = sub(1.0f, h1);
	const float h2 = sub(u3, sub(mul(2.0f, u2), u));
	const float h3 = sub(u3, u2);
	return add(add(add(mul(outTangent, h2), mul(inTangent, h3)), mul(v0, h0)), mul(v1, h1));
}

namespace {

// The place on the curve with the times t0 <= x1, x2 <= t1 of its handles where its time is t. The times are monotonic
// along it (the handles stay between the keys), so halving finds it to the last bit of the double.
double curvePlace(double t, double t0, double x1, double x2, double t1)
{
	double low = 0.0, high = 1.0;
	for (int i = 0; i < 60; ++i)
	{
		const double w = (low + high) / 2.0;
		const double s = 1.0 - w;
		if (t0 * s * s * s + 3.0 * x1 * s * s * w + 3.0 * x2 * s * w * w + t1 * w * w * w < t)
			low = w;
		else
			high = w;
	}
	return (low + high) / 2.0;
}

// How far from its key the handle of a side is in time, in ticks
double handleTime(const SSide &side, double span, double ticksPerFrame)
{
	if (side.Type != TangentCustom) return span * s_Third;
	if (side.Auto) return r(r(span / ticksPerFrame) * (double)s_Third) * ticksPerFrame;
	return r(span * side.Length);
}

} /* anonymous namespace */

float bezier(sint32 time0, sint32 time1, sint32 ticks, float v0, float v1, const SSide &leaving, const SSide &arriving, double ticksPerFrame)
{
	if (leaving.Type == TangentStep || arriving.Type == TangentStep) return v0;
	const double span = (double)time1 - (double)time0;
	const float u = r(((double)ticks - (double)time0) / span);
	const float third = r(span * s_Third);
	if (leaving.Type != TangentCustom && arriving.Type != TangentCustom)
	{
		const float p1 = add(v0, mul(leaving.Tangent, third));
		const float p2 = add(v1, mul(arriving.Tangent, third));
		const float s = sub(1.0f, u);
		const float u2 = mul(u, u);
		const float a = add(mul(s, v0), mul(mul(3.0f, u), p1));
		const float b = add(mul(a, s), mul(mul(3.0f, u2), p2));
		return add(mul(b, s), mul(u, mul(u2, v1)));
	}
	// The values of the handles. A linear side beside a custom one points at the other key, whatever tangent it stores.
	double p1, p2;
	if (leaving.Type == TangentLinear)
		p1 = add(v0, mul(sub(v1, v0), s_Third));
	else if (leaving.Type == TangentCustom && !leaving.Auto)
		p1 = r(v0 + (double)r(leaving.Tangent * ticksPerFrame) * (double)r(r(span * leaving.Length) / ticksPerFrame));
	else
		p1 = r(v0 + (double)leaving.Tangent * (double)third);
	if (arriving.Type == TangentLinear)
		p2 = (double)v1 + mul(sub(v0, v1), s_Third);
	else if (arriving.Type == TangentCustom)
		p2 = (double)v1 + (double)mul(arriving.Tangent, arriving.Auto ? s_Third : arriving.Length) * span;
	else
		p2 = (double)v1 + r((double)mul(arriving.Tangent, s_Third) * span);
	const double t = r(time0 + u * span);
	const double w = curvePlace(t, time0, r(time0 + handleTime(leaving, span, ticksPerFrame)), time1 - handleTime(arriving, span, ticksPerFrame), time1);
	const double s = 1.0 - w;
	return r(v0 * s * s * s + 3.0 * p1 * s * s * w + 3.0 * p2 * s * w * w + v1 * w * w * w);
}

// ---------------------------------------------------------------------------------------------
// Rotations

bool slerp(const float p[4], const float q[4], float t, float out[4])
{
	const float c = add(add(add(mul(p[0], q[0]), mul(p[1], q[1])), mul(p[2], q[2])), mul(p[3], q[3]));
	if (!(1.0 + c > s_NearlySame)) return false;
	float a, b;
	if (1.0 - c > s_NearlySame)
	{
		const double omega = acos((double)c);
		const double sine = sin(omega);
		a = r(sin((1.0 - t) * omega) / sine);
		b = r(sin(t * omega) / sine);
	}
	else
	{
		a = sub(1.0f, t);
		b = t;
	}
	for (int i = 0; i < 4; ++i)
		out[i] = add(mul(a, p[i]), mul(b, q[i]));
	return true;
}

void multiply(const float a[4], const float b[4], float out[4])
{
	const float x = sub(add(add(mul(a[3], b[0]), mul(a[1], b[2])), mul(a[0], b[3])), mul(a[2], b[1]));
	const float y = sub(add(add(mul(a[3], b[1]), mul(a[2], b[0])), mul(a[1], b[3])), mul(a[0], b[2]));
	const float z = sub(add(add(mul(a[3], b[2]), mul(a[0], b[1])), mul(a[2], b[3])), mul(a[1], b[0]));
	const float w = sub(sub(sub(mul(a[3], b[3]), mul(a[0], b[0])), mul(a[1], b[1])), mul(a[2], b[2]));
	out[0] = x;
	out[1] = y;
	out[2] = z;
	out[3] = w;
}

namespace {

// The rotation about an axis by an angle
void fromAxisAngle(const float axis[3], float angle, float out[4])
{
	const double half = (double)angle / 2.0;
	const double sine = sin(half);
	for (int i = 0; i < 3; ++i)
		out[i] = r(axis[i] * sine);
	out[3] = r(cos(half));
}

// Between p and q along the inner rotations a and b
bool squad(const float p[4], const float a[4], const float b[4], const float q[4], float t, float out[4])
{
	float outer[4], inner[4];
	if (!slerp(p, q, t, outer) || !slerp(a, b, t, inner)) return false;
	return slerp(outer, inner, r((double)r(2.0 * sub(1.0f, t)) * t), out);
}

// The rotations below are not those the program makes to the bit: they are made in double, so that no more than their own
// rounding is between the two.

// a after b, in double
void multiplyDouble(const double a[4], const double b[4], double out[4])
{
	out[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
	out[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
	out[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
	out[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

// The logarithm of the turn from the rotation of a TCB key to that of the next, whose axis and angle are given: of the
// shorter way (turned to the nearer of the other rotation and its opposite), and of a full turn half of it about its axis
void logOfTurn(const float from[4], const float to[4], const CStorageTCBRotKey &next, double out[3])
{
	double turn[4];
	if (fabs((double)next.Angle) > 2.0 * s_Pi - s_FullTurnMargin)
	{
		for (int i = 0; i < 3; ++i)
			turn[i] = next.Angle < 0.0f ? -next.Axis[i] : next.Axis[i];
		turn[3] = 0.0;
	}
	else
	{
		const bool opposite = (double)from[0] * to[0] + (double)from[1] * to[1] + (double)from[2] * to[2] + (double)from[3] * to[3] < 0.0;
		const double sign = opposite ? -1.0 : 1.0;
		const double back[4] = { -from[0] * sign, -from[1] * sign, -from[2] * sign, from[3] * sign };
		const double end[4] = { to[0], to[1], to[2], to[3] };
		multiplyDouble(back, end, turn);
	}
	const double sine = sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2]);
	const double factor = sine < 1e-12 ? 1.0 : atan2(sine, turn[3]) / sine;
	for (int i = 0; i < 3; ++i)
		out[i] = turn[i] * factor;
}

// The rotation turned by the exponential of a vector
void turnBy(const float rotation[4], const double v[3], float out[4])
{
	const double length = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	const double factor = length < 1e-12 ? 1.0 : sin(length) / length;
	const double from[4] = { rotation[0], rotation[1], rotation[2], rotation[3] };
	const double turn[4] = { v[0] * factor, v[1] * factor, v[2] * factor, cos(length) };
	double turned[4];
	multiplyDouble(from, turn, turned);
	for (int i = 0; i < 4; ++i)
		out[i] = r(turned[i]);
}

} /* anonymous namespace */

void tcbRotations(const CStorageTCBRotKey *keys, uint count, STCBRotations &out)
{
	out.Keys.resize(count);
	out.FarthestStored = 0.0f;
	bool stored = true;
	for (uint i = 0; i < count; ++i)
	{
		// The axis and angle of a key are its turn from the key before it
		float turn[4];
		fromAxisAngle(keys[i].Axis, keys[i].Angle, turn);
		if (i)
			multiply(out.Keys[i - 1].Rot, turn, out.Keys[i].Rot);
		else
			memcpy(out.Keys[i].Rot, turn, sizeof(turn));
		for (int c = 0; c < 4; ++c)
		{
			const float d = fabsf(out.Keys[i].Rot[c] - keys[i].AbsQuat[c]);
			if (!(d <= out.FarthestStored)) out.FarthestStored = d;
			if (out.Keys[i].Rot[c] != keys[i].AbsQuat[c]) stored = false;
		}
	}
	for (uint i = 0; i < count; ++i)
	{
		STCBRotations::SKey &k = out.Keys[i];
		if (stored)
		{
			memcpy(k.In, keys[i].InQuat, sizeof(k.In));
			memcpy(k.Out, keys[i].OutQuat, sizeof(k.Out));
			continue;
		}
		if (count == 1)
		{
			memcpy(k.In, k.Rot, sizeof(k.In));
			memcpy(k.Out, k.Rot, sizeof(k.Out));
			continue;
		}
		// The turns arriving at the key and leaving it; at an end the one there is
		double before[3], after[3];
		if (i > 0) logOfTurn(out.Keys[i - 1].Rot, k.Rot, keys[i], before);
		if (i + 1 < count) logOfTurn(k.Rot, out.Keys[i + 1].Rot, keys[i + 1], after);
		if (i == 0) memcpy(before, after, sizeof(before));
		if (i + 1 == count) memcpy(after, before, sizeof(after));
		// The times of the spans on both sides against their mean, which continuity evens out
		float timeBefore = 1.0f, timeAfter = 1.0f;
		if (i > 0 && i + 1 < count)
		{
			const float mean = r(0.5 * ((double)keys[i + 1].Time - (double)keys[i - 1].Time));
			timeBefore = r(((double)keys[i].Time - (double)keys[i - 1].Time) / mean);
			timeAfter = r(((double)keys[i + 1].Time - (double)keys[i].Time) / mean);
			const float c = fabsf(keys[i].Cont);
			timeBefore = sub(add(timeBefore, c), mul(c, timeBefore));
			timeAfter = sub(add(timeAfter, c), mul(c, timeAfter));
		}
		const float cm = sub(1.0f, keys[i].Cont);
		const float tm = mul(0.5f, sub(1.0f, keys[i].Tens));
		const float cp = sub(2.0f, cm);
		const float bm = sub(1.0f, keys[i].Bias);
		const float bp = sub(2.0f, bm);
		const float tmcm = mul(tm, cm);
		const float tmcp = mul(tm, cp);
		const float inBefore = mul(mul(tmcm, bp), timeBefore);
		const float inAfter = mul(mul(tmcp, bm), timeBefore);
		const float outBefore = mul(mul(tmcp, bp), timeAfter);
		const float outAfter = mul(mul(tmcm, bm), timeAfter);
		double vIn[3], vOut[3];
		for (int c = 0; c < 3; ++c)
		{
			vIn[c] = 0.5 * (before[c] * (1.0 - inBefore) - after[c] * inAfter);
			vOut[c] = 0.5 * (before[c] * outBefore + after[c] * (outAfter - 1.0));
		}
		turnBy(k.Rot, vIn, k.In);
		turnBy(k.Rot, vOut, k.Out);
	}
}

bool tcbRotation(const CStorageTCBRotKey *keys, const STCBRotations &rotations, uint i, float u, float out[4])
{
	const STCBRotations::SKey &k0 = rotations.Keys[i];
	const STCBRotations::SKey &k1 = rotations.Keys[i + 1];
	const float t = ease(u, keys[i].EaseOut, keys[i + 1].EaseIn);
	const double angle = fabs((double)keys[i + 1].Angle);
	if (angle < 2.0 * s_Pi - s_FullTurnMargin) return squad(k0.Rot, k0.Out, k1.In, k1.Rot, t, out);
	// More than a full turn: what the program does in the middle of the span is not measured
	if (angle > 2.0 * s_Pi + s_FullTurnMargin) return false;
	// A full turn: to half a turn about the axis, and from there
	const float turns = r(r(angle * 0.5) / (double)(float)s_Pi);
	const float s = r(2.0 * mul(t, turns));
	const float sign = keys[i + 1].Angle < 0.0f ? -1.0f : 1.0f;
	const float half[4] = { sign * keys[i + 1].Axis[0], sign * keys[i + 1].Axis[1], sign * keys[i + 1].Axis[2], 0.0f };
	float middle[4];
	if (s < 1.0f)
	{
		multiply(k0.Rot, half, middle);
		return squad(k0.Rot, k0.Out, middle, middle, s, out);
	}
	multiply(k1.Rot, half, middle);
	for (int c = 0; c < 4; ++c)
		middle[c] = -middle[c];
	return squad(middle, middle, k1.In, k1.Rot, add(sub(s, mul(2.0f, turns)), 1.0f), out);
}

// ---------------------------------------------------------------------------------------------
// Tangents

namespace {

// The slope from the key i to the next, not rounded
double slope(const std::vector<SBezierKey> &keys, uint i)
{
	return sub(keys[i + 1].Value, keys[i].Value) / ((double)keys[i + 1].Time - (double)keys[i].Time);
}

// The slope through a key between two others: those of its two sides, each weighted by the time of the other side
float smoothSlope(const std::vector<SBezierKey> &keys, uint i)
{
	const double before = (double)keys[i].Time - (double)keys[i - 1].Time;
	const double after = (double)keys[i + 1].Time - (double)keys[i].Time;
	const float weightBefore = r(after / (before + after));
	const float weightAfter = r(before / (before + after));
	return add(r(slope(keys, i - 1) * weightBefore), r(slope(keys, i) * weightAfter));
}

// The slope at a key of the span between it and its neighbour (the next, or the one before it) that has the smooth slope
// at the neighbour: twice the slope of the span less that one. The slope of the span itself where the neighbour is an end.
float towardsSmooth(const std::vector<SBezierKey> &keys, uint i, bool next)
{
	const double s = slope(keys, next ? i : i - 1);
	const uint neighbour = next ? i + 1 : i - 1;
	if (neighbour == 0 || neighbour + 1 == keys.size()) return r(s);
	return sub(r(2.0 * s), smoothSlope(keys, neighbour));
}

// The slope through an auto key: none at an end, a top or a bottom, else that from the key before to the one after, less
// where the two sides differ much, so that the curve stays between the keys
float autoSlope(const std::vector<SBezierKey> &keys, uint i)
{
	if (i == 0 || i + 1 == keys.size()) return 0.0f;
	const double d0 = sub(keys[i].Value, keys[i - 1].Value);
	const double d1 = sub(keys[i + 1].Value, keys[i].Value);
	if (!(d0 * d1 > 0.0)) return 0.0f;
	const double time = (double)keys[i + 1].Time - (double)keys[i - 1].Time;
	const double q = ((double)keys[i].Time - (double)keys[i - 1].Time) / time;
	const double whole = sub(keys[i + 1].Value, keys[i - 1].Value) / time;
	const double limit1 = d1 / d0 * pow(1.0 + q, 4.0);
	const double limit0 = d0 / d1 * pow(2.0 - q, 4.0);
	return r(whole * std::min(1.0, std::min(limit0, limit1)));
}

// The slope of a side of a key; false for one that holds its own
bool sideSlope(const std::vector<SBezierKey> &keys, uint i, bool leaving, bool mate, float &out)
{
	const SBezierKey &k = keys[i];
	const uint type = leaving ? keyOutType(k.Flags) : keyInType(k.Flags);
	const uint other = leaving ? keyInType(k.Flags) : keyOutType(k.Flags);
	const bool isAuto = type == TangentCustom && (leaving ? k.AutoOut : k.AutoIn);
	const bool outside = leaving ? i + 1 == keys.size() : i == 0;
	switch (type)
	{
	case TangentStep:
	case TangentSlow:
		out = 0.0f;
		return true;
	case TangentLinear:
	case TangentFast:
		if (outside) return false;
		if (type == TangentFast)
			out = r(2.0 * slope(keys, leaving ? i : i - 1));
		else if ((leaving ? keyInType(keys[i + 1].Flags) : keyOutType(keys[i - 1].Flags)) == TangentLinear)
			out = r(slope(keys, leaving ? i : i - 1));
		else
			out = towardsSmooth(keys, i, leaving);
		return true;
	case TangentSmooth:
	case TangentCustom:
		if (type == TangentCustom && !isAuto) return false;
		if (i > 0 && i + 1 < keys.size() && other != type)
		{
			// The curve goes on through the key as its other side arrives or leaves
			return !mate && sideSlope(keys, i, !leaving, true, out);
		}
		if (type == TangentCustom)
			out = autoSlope(keys, i);
		else if (i > 0 && i + 1 < keys.size())
			out = smoothSlope(keys, i);
		else if (outside)
			return false;
		else
			out = towardsSmooth(keys, i, leaving);
		return true;
	default:
		return false;
	}
}

} /* anonymous namespace */

bool bezierTangent(const std::vector<SBezierKey> &keys, uint i, bool leaving, float &tangent)
{
	if (keys.size() < 2 || (leaving ? i + 1 == keys.size() : i == 0)) return false;
	float s;
	if (!sideSlope(keys, i, leaving, false, s)) return false;
	tangent = leaving ? s : -s;
	return true;
}

} /* namespace KEYINTERPOLATION */
} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
