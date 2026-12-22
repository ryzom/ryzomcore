/**
 * \file max_noise.h
 * \brief The three-dimensional noise of the modelling program and what its Noise modifier adds to a point, to the bit as the
 * program printed them (see max_noise.cpp). Shared arithmetic of the mesh evaluation.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_MAX_NOISE_H
#define PIPELINE_MAX_EXPORT_COMMON_MAX_NOISE_H

#include <nel/misc/types_nl.h>

#include "max_math.h"

namespace MAXNOISE {

/// The entries of the tables of the noise.
const uint TableSize = 512;

/// The noise at a point: a gradient noise on the lattice of the whole numbers, zero at each of them.
float noise3(float x, float y, float z);

/// The noise in octaves: each at twice the coordinates of the one before and with the weight 2^-(1 - roughness) of its.
/// \a octaves may have a fraction, which its last octave has for a factor.
float fractalNoise(float x, float y, float z, float roughness, float octaves);

/// The settings of a Noise modifier.
struct SSettings
{
	uint Seed;
	float Scale;
	MAXMATH::Point3M Strength;
	bool Fractal;
	float Roughness, Iterations; ///< with Fractal
	bool Animate;
	float Frequency, Phase; ///< with Animate; the phase in ticks

	/// Seed 0, scale 1, no strength, neither fractal nor animated.
	SSettings();
};

/// A point in the space of the gizmo of a Noise modifier, moved by it: along each axis by the noise of the other two
/// coordinates, over the scale, times the strength of the axis.
MAXMATH::Point3M displaced(const MAXMATH::Point3M &p, const SSettings &settings);

} /* namespace MAXNOISE */

#endif /* PIPELINE_MAX_EXPORT_COMMON_MAX_NOISE_H */

/* end of file */
