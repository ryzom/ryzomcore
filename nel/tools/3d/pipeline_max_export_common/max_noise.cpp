/**
 * \file max_noise.cpp
 * \brief See max_noise.h.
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

#include "max_noise.h"

#include <cmath>
#include <algorithm>

using namespace MAXMATH;

namespace MAXNOISE {

// The noise is Ken Perlin's of 1985 (a gradient at each point of the lattice, found through a permutation, and the gradients
// blended along s = t t (3 - 2 t)) with tables of 512 entries. How it was found: the program printed it at 343 points; the
// 32 gradients those points determine by themselves are whole numbers of -512 to 511 brought to length one, and their numbers
// stand in one sequence of the run-time library's random numbers (x = x * 214013 + 2531011, bits 16 to 30). The sequence draws,
// for each entry in turn, a number for one dimension and vectors for two, three and four, each of these again until it lies
// in the unit ball, then the exchanges of the permutation. The lattice starts at 10000. With that every one of the 343 values
// comes out to the bit, and so do the 108 coordinates of the 36 vertices of the node Lightning (sfx/meshtoparticle) and those
// of nine points under a Noise modifier with each of its settings varied.
class CTables
{
public:
	uint Permutation[TableSize];
	float Gradient[TableSize][3];

	CTables()
	    : m_State(0x85e85)
	{
		for (uint i = 0; i < TableSize; ++i)
		{
			Permutation[i] = i;
			sint v[4];
			draw(); // the noise of one dimension
			drawInBall(v, 2);
			drawInBall(v, 3);
			const float squares = (float)(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) / (float)(TableSize * TableSize);
			const float overLength = (float)(1.0 / (double)(float)sqrt((double)squares));
			for (uint a = 0; a < 3; ++a)
				Gradient[i][a] = floatMul((float)v[a] / (float)TableSize, overLength);
			drawInBall(v, 4);
		}
		for (uint i = TableSize - 1; i > 0; --i)
			std::swap(Permutation[i], Permutation[draw() % TableSize]);
	}

private:
	// the state of the generator before the first entry (its low 26 bits, all the draws below depend on)
	uint32 m_State;

	uint draw()
	{
		m_State = m_State * 214013u + 2531011u;
		return (m_State >> 16) & 0x7fff;
	}

	void drawInBall(sint *v, uint dimensions)
	{
		sint squares;
		do
		{
			squares = 0;
			for (uint a = 0; a < dimensions; ++a)
			{
				v[a] = (sint)(draw() % (TableSize * 2)) - (sint)TableSize;
				squares += v[a] * v[a];
			}
		} while (squares > (sint)(TableSize * TableSize));
	}
};

static const CTables s_Tables;

// The arithmetic is the program's object code, single precision steps and, where it kept a value in a register, extended
// ones: the blend along z, the last gradient and the blends it goes through. Which are which is as the values printed have it.

static float gradientAt(const float *g, float x, float y, float z)
{
	return floatAdd(floatMul(x, g[0]), floatAdd(floatMul(y, g[1]), floatMul(z, g[2])));
}

static float blendStep(float t)
{
	return floatMul(t, floatMul(t, floatSub(3.0f, floatMul(2.0f, t))));
}

static float blend(float t, float a, float b)
{
	return floatAdd(a, floatMul(t, floatSub(b, a)));
}

float noise3(float x, float y, float z)
{
	const float at[3] = { x, y, z };
	uint low[3], high[3];
	float below[3], above[3]; // from the lattice point before and after
	for (uint a = 0; a < 3; ++a)
	{
		const double place = (double)at[a] + 10000.0;
		const sint cell = (sint)place;
		low[a] = (uint)cell % TableSize;
		high[a] = (low[a] + 1) % TableSize;
		below[a] = (float)(place - (double)cell);
		above[a] = floatSub(below[a], 1.0f);
	}
	const uint *p = s_Tables.Permutation;
	const float(*g)[3] = s_Tables.Gradient;
	const uint c00 = p[(p[low[0]] + low[1]) % TableSize], c10 = p[(p[high[0]] + low[1]) % TableSize];
	const uint c01 = p[(p[low[0]] + high[1]) % TableSize], c11 = p[(p[high[0]] + high[1]) % TableSize];
	const uint zl = low[2], zh = high[2];
	const float sx = blendStep(below[0]), sy = blendStep(below[1]);
	const double t = below[2], sz = t * t * (3.0 - 2.0 * t);

	const float a0 = blend(sx, gradientAt(g[(c00 + zl) % TableSize], below[0], below[1], below[2]), gradientAt(g[(c10 + zl) % TableSize], above[0], below[1], below[2]));
	const float b0 = blend(sx, gradientAt(g[(c01 + zl) % TableSize], below[0], above[1], below[2]), gradientAt(g[(c11 + zl) % TableSize], above[0], above[1], below[2]));
	const float lower = blend(sy, a0, b0);

	const float a1 = blend(sx, gradientAt(g[(c00 + zh) % TableSize], below[0], below[1], above[2]), gradientAt(g[(c10 + zh) % TableSize], above[0], below[1], above[2]));
	const double u = gradientAt(g[(c01 + zh) % TableSize], below[0], above[1], above[2]);
	const float *last = g[(c11 + zh) % TableSize];
	const double v = (double)above[0] * last[0] + (double)above[1] * last[1] + (double)above[2] * last[2];
	const double b1 = u + (double)sx * (v - u);
	const double upper = a1 + (double)sy * (b1 - a1);

	return (float)(lower + sz * (upper - lower));
}

// The program computes the weights of the octaves when it meets a roughness, for as many octaves as that noise has, and
// keeps them until it meets another roughness: a noise of the same roughness and more iterations evaluated after one with
// fewer is without its upper octaves, whatever file they are in. This is the noise with all its octaves, which the program
// gives where the modifier is the first of its roughness it evaluates.
float fractalNoise(float x, float y, float z, float roughness, float octaves)
{
	const double falloff = (double)(1.0f - roughness);
	const sint whole = (sint)octaves;
	const float rest = octaves - (float)whole;
	float sum = 0.0f, frequency = 1.0f;
	for (sint i = 0; i < whole || (i == whole && rest > 0.0f); ++i)
	{
		const float weight = (float)pow((double)frequency, -falloff);
		const float noise = noise3(x, y, z);
		sum = floatAdd(sum, floatMul(i < whole ? noise : floatMul(rest, noise), weight));
		x *= 2.0f;
		y *= 2.0f;
		z *= 2.0f;
		frequency *= 2.0f;
	}
	return sum;
}

SSettings::SSettings()
    : Seed(0)
    , Scale(1.0f)
    , Fractal(false)
    , Roughness(0.0f)
    , Iterations(1.0f)
    , Animate(false)
    , Frequency(0.0f)
    , Phase(0.0f)
{
	Strength.x = Strength.y = Strength.z = 0.0f;
}

Point3M displaced(const Point3M &p, const SSettings &settings)
{
	const float overScale = (float)(1.0 / (double)settings.Scale);
	const float at[3] = { floatAdd(floatMul(p.x, overScale), 0.5f), floatAdd(floatMul(p.y, overScale), 0.5f), floatAdd(floatMul(p.z, overScale), 0.5f) };
	// The third coordinate is the entry of the noise's permutation that the seed counts, and with the animation on the phase
	// moves it by its frequency each 800 ticks
	float place = (float)s_Tables.Permutation[settings.Seed % TableSize];
	if (settings.Animate)
		place = floatAdd(place, (float)((double)settings.Phase * settings.Frequency / 800.0));
	const float strength[3] = { settings.Strength.x, settings.Strength.y, settings.Strength.z };
	float by[3];
	for (uint a = 0; a < 3; ++a)
	{
		const float u = at[a == 0 ? 1 : 0], v = at[a == 2 ? 1 : 2];
		by[a] = floatMul(settings.Fractal ? fractalNoise(u, v, place, settings.Roughness, settings.Iterations) : noise3(u, v, place), strength[a]);
	}
	const Point3M r = { floatAdd(p.x, by[0]), floatAdd(p.y, by[1]), floatAdd(p.z, by[2]) };
	return r;
}

} /* namespace MAXNOISE */

/* end of file */
