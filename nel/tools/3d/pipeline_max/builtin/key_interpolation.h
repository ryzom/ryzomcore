/**
 * \file key_interpolation.h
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

#ifndef PIPELINE_KEY_INTERPOLATION_H
#define PIPELINE_KEY_INTERPOLATION_H
#include <nel/misc/types_nl.h>

// STL includes

// NeL includes

// Project includes

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

/**
 * The interpolation of keys as the modelling program does it, fitted on the values it printed (the probe P_key_eval) and
 * checked on controllers of the graphics data nothing was fitted on. Every operation of single values is rounded to
 * single precision, in the order written here; what is written as double is double. How close each is, against the
 * values the program printed: what is said to be exact gave every one of them to the bit.
 *
 * u is the place between the keys: (ticks - time of the earlier key) / (time between the keys), in single precision.
 */
namespace KEYINTERPOLATION {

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
//@}

//! \name Rotations (x, y, z, w)
//@{
/// From p to q as they are, never turned to the nearer of q and -q. Exact. False when they are nearly opposite, where
/// the program does something that is not measured.
bool slerp(const float p[4], const float q[4], float t, float out[4]);
//@}

} /* namespace KEYINTERPOLATION */

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_KEY_INTERPOLATION_H */

/* end of file */
