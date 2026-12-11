// Ported from Kaetemi's cra-web/port stochastic kernel-switching dither.
// SPDX-License-Identifier: BSD-3-Clause
/*
BSD 3-Clause License

Copyright (C) 2026 Jan BOON (Kaetemi) jan.boon@kaetemi.be All rights reserved.

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.

Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.

Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/
#include "rgb565_dither.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace {
uint32 lowbias32(uint32 x)
{
	x ^= x >> 16;
	x *= 0x21f0aaadU;
	x ^= x >> 15;
	x *= 0x735a2d97U;
	return x ^ (x >> 15);
}

float clampUnit(float x) { return std::max(0.0f, std::min(1.0f, x)); }

struct Tap { int dx; uint dy; float weight; };
const Tap FS[] = {{1,0,7.0f/16}, {-1,1,3.0f/16}, {0,1,5.0f/16}, {1,1,1.0f/16}};
const Tap JJN[] = {
	{1,0,7.0f/48}, {2,0,5.0f/48},
	{-2,1,3.0f/48}, {-1,1,5.0f/48}, {0,1,7.0f/48}, {1,1,5.0f/48}, {2,1,3.0f/48},
	{-2,2,1.0f/48}, {-1,2,3.0f/48}, {0,2,5.0f/48}, {1,2,3.0f/48}, {2,2,1.0f/48}
};

struct Grid
{
	uint count;
	uint8 code[64];
	float value[64];
	explicit Grid(uint bits) : count(1U << bits)
	{
		for (uint i = 0; i < count; ++i)
		{
			// Match CBitmap::readDDS, not the bit-replicated RGB grid used
			// for cra's generic raster output. Packing truncates these exactly.
			code[i] = uint8((i * 255 + (count - 1) / 2) / (count - 1));
			value[i] = code[i] / 255.0f;
		}
	}
	void bounds(float target, uint &lo, uint &hi) const
	{
		float byte = clampUnit(target) * 255.0f;
		lo = 0;
		while (lo + 1 < count && code[lo + 1] <= byte) ++lo;
		hi = lo;
		if (code[lo] < byte && hi + 1 < count) ++hi;
	}
};

float distance(const float target[3], const float candidate[3])
{
	float d[3], over[3];
	for (uint c = 0; c < 3; ++c)
	{
		d[c] = target[c] - candidate[c];
		float opposing = 2.0f * target[c] - candidate[c];
		over[c] = opposing - clampUnit(opposing);
	}
	// cra's default gamut overshoot penalty, with both spaces left linear.
	float factor = 1.0f + std::sqrt(over[0]*over[0] + over[1]*over[1] + over[2]*over[2]);
	return (d[0]*d[0] + d[1]*d[1] + d[2]*d[2]) * (factor * factor);
}
}

void ditherRGB565(NLMISC::CBitmap &bitmap)
{
	nlassert(bitmap.PixelFormat == NLMISC::CBitmap::RGBA);
	const Grid grid[3] = {Grid(5), Grid(6), Grid(5)};
	const uint hashBit[3] = {29, 31, 30}; // R, G, B, as in cra-web/port.
	const uint32 hashedSeed = lowbias32(12345);
	for (uint mip = 0; mip < bitmap.getMipMapCount(); ++mip)
	{
		uint32 w = bitmap.getWidth(mip), h = bitmap.getHeight(mip);
		if (!w || !h) continue;
		NLMISC::CObjectVector<uint8> &pixels = bitmap.getPixels(mip);
		// Keep the edge samples unchanged throughout seeding, even when the
		// real row has already been quantized. Alpha is irrelevant to lightmaps.
		const std::vector<uint8> source(pixels.getPtr(), pixels.getPtr() + pixels.size());
		const size_t stride = size_t(w) + 8; // overshoot2 | seed2 | image | seed2 | overshoot2
		std::vector<float> error[3];
		for (uint row = 0; row < 3; ++row) error[row].resize(stride * 3, 0.0f);
		for (size_t y = 0; y < size_t(h) + 2; ++y)
		{
			uint32 iy = y < 2 ? 0 : uint32(y - 2);
			for (size_t px = 0; px < size_t(w) + 4; ++px)
			{
				size_t bx = px + 2;
				uint32 hx = px < 2 ? 0 : uint32(px - 2);
				uint32 ix = std::min(w - 1, hx);
				float target[3];
				uint lo[3], hi[3];
				for (uint c = 0; c < 3; ++c)
				{
					target[c] = source[(size_t(iy) * w + ix) * 4 + c] / 255.0f + error[y % 3][bx * 3 + c];
					grid[c].bounds(target[c], lo[c], hi[c]);
				}
				float bestDistance = std::numeric_limits<float>::infinity();
				uint best[3] = {lo[0], lo[1], lo[2]};
				for (uint r = lo[0]; r <= hi[0]; ++r)
				for (uint g = lo[1]; g <= hi[1]; ++g)
				for (uint b = lo[2]; b <= hi[2]; ++b)
				{
					float candidate[3] = {grid[0].value[r], grid[1].value[g], grid[2].value[b]};
					float score = distance(target, candidate);
					if (score < bestDistance) { bestDistance = score; best[0] = r; best[1] = g; best[2] = b; }
				}
				uint32 hash = lowbias32(hx ^ (iy << 16) ^ hashedSeed);
				for (uint c = 0; c < 3; ++c)
				{
					if (y >= 2 && px >= 2 && px < size_t(w) + 2)
						pixels[(size_t(iy) * w + hx) * 4 + c] = grid[c].code[best[c]];
					float residual = target[c] - grid[c].value[best[c]];
					bool jjn = ((hash >> hashBit[c]) & 1) != 0;
					const Tap *taps = jjn ? JJN : FS;
					uint count = jjn ? 12 : 4;
					for (uint tap = 0; tap < count; ++tap)
					{
						size_t x = size_t(ptrdiff_t(bx) + taps[tap].dx);
						error[(y + taps[tap].dy) % 3][x * 3 + c] += residual * taps[tap].weight;
					}
				}
			}
			std::fill(error[y % 3].begin(), error[y % 3].end(), 0.0f);
		}
	}
}
