/**
 * \file key_interpolation.cpp
 * \brief The interpolation of the keys of the builtin key controllers
 * \date 2026-12-22
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 * How the modelling program evaluates the keys of its Linear controllers between two keys, and past
 * the first and the last key.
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
#include <cmath>

// NeL includes

// Project includes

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

// Below it (measured: between 9.54e-7 and 1.01e-6) the angle between two rotations counts as none
const double s_NearlySame = 1e-6;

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

} /* namespace KEYINTERPOLATION */
} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
