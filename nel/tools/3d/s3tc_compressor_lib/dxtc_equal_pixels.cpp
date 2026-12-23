// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include "dxtc_equal_pixels.h"

// DXT1, DXT3, DXT5
#include "s3tc_compressor.h"

#include "nel/misc/debug.h"

#include <cmath>
#include <cstring>
#include <algorithm>

namespace {

// The weights of red, green and blue CS3TCCompressor gives squish; an error is the sum of the squares of the
// weighted differences.
const double s_Metric[3] = { 0.3086, 0.6094, 0.0820 };

// One pixel of a set of blocks
struct CSetPixel
{
	// red, green, blue, alpha of the source
	int Source[4];
	// where it goes: the block in the set and the pixel in the block
	uint Block;
	uint InBlock;
};

// ***************************************************************************
// End colours

inline void unpack565(uint16 color, int rgb[3])
{
	const int r = (color >> 11) & 31;
	const int g = (color >> 5) & 63;
	const int b = color & 31;
	rgb[0] = (r << 3) | (r >> 2);
	rgb[1] = (g << 2) | (g >> 4);
	rgb[2] = (b << 3) | (b >> 2);
}

inline uint16 pack565(const double rgb[3])
{
	int r = (int)floor(rgb[0] * 31.0 / 255.0 + 0.5);
	int g = (int)floor(rgb[1] * 63.0 / 255.0 + 0.5);
	int b = (int)floor(rgb[2] * 31.0 / 255.0 + 0.5);
	r = std::min(31, std::max(0, r));
	g = std::min(63, std::max(0, g));
	b = std::min(31, std::max(0, b));
	return (uint16)((r << 11) | (g << 5) | b);
}

// The four colours of a block without transparent pixels: the two end colours and the two between them
inline void makeColorPalette(uint16 color0, uint16 color1, int palette[4][3])
{
	unpack565(color0, palette[0]);
	unpack565(color1, palette[1]);
	for (uint c = 0; c < 3; ++c)
	{
		palette[2][c] = (2 * palette[0][c] + palette[1][c]) / 3;
		palette[3][c] = (palette[0][c] + 2 * palette[1][c]) / 3;
	}
}

// Chooses for each pixel the nearest of the four colours, the first of equally near ones: equal pixels choose the
// same. Returns the error.
double chooseColors(const std::vector<CSetPixel> &pixels, uint16 color0, uint16 color1, std::vector<uint8> *choices)
{
	int palette[4][3];
	makeColorPalette(color0, color1, palette);
	double total = 0;
	for (uint i = 0; i < pixels.size(); ++i)
	{
		double best = 0;
		uint bestChoice = 0;
		for (uint k = 0; k < 4; ++k)
		{
			double error = 0;
			for (uint c = 0; c < 3; ++c)
			{
				const double d = s_Metric[c] * (double)(pixels[i].Source[c] - palette[k][c]);
				error += d * d;
			}
			if (k == 0 || error < best)
			{
				best = error;
				bestChoice = k;
			}
		}
		total += best;
		if (choices)
			(*choices)[i] = (uint8)bestChoice;
	}
	return total;
}

// The end colours that fit the pixels best with the choices as they are (least squares). False when the choices do
// not tell two end colours apart.
bool fitColorsToChoices(const std::vector<CSetPixel> &pixels, const std::vector<uint8> &choices, uint16 &color0, uint16 &color1)
{
	// the share of the first end colour in each of the four colours
	static const double share[4] = { 1.0, 0.0, 2.0 / 3.0, 1.0 / 3.0 };
	double aa = 0, bb = 0, ab = 0;
	double ax[3] = { 0, 0, 0 }, bx[3] = { 0, 0, 0 };
	for (uint i = 0; i < pixels.size(); ++i)
	{
		const double a = share[choices[i]];
		const double b = 1.0 - a;
		aa += a * a;
		bb += b * b;
		ab += a * b;
		for (uint c = 0; c < 3; ++c)
		{
			ax[c] += a * pixels[i].Source[c];
			bx[c] += b * pixels[i].Source[c];
		}
	}
	const double det = aa * bb - ab * ab;
	if (fabs(det) < 1e-9)
		return false;
	double end0[3], end1[3];
	for (uint c = 0; c < 3; ++c)
	{
		end0[c] = (ax[c] * bb - bx[c] * ab) / det;
		end1[c] = (bx[c] * aa - ax[c] * ab) / det;
	}
	color0 = pack565(end0);
	color1 = pack565(end1);
	return true;
}

// From a pair of end colours, moves between choosing colours and fitting end colours while the error goes down
double improveColors(const std::vector<CSetPixel> &pixels, uint16 &color0, uint16 &color1)
{
	std::vector<uint8> choices(pixels.size());
	double error = chooseColors(pixels, color0, color1, &choices);
	for (uint pass = 0; pass < 8; ++pass)
	{
		uint16 next0, next1;
		if (!fitColorsToChoices(pixels, choices, next0, next1))
			break;
		std::vector<uint8> nextChoices(pixels.size());
		const double nextError = chooseColors(pixels, next0, next1, &nextChoices);
		if (nextError >= error)
			break;
		error = nextError;
		color0 = next0;
		color1 = next1;
		choices.swap(nextChoices);
	}
	return error;
}

// Tries each part of both end colours one step up and down, while the error goes down
double stepColors(const std::vector<CSetPixel> &pixels, uint16 &color0, uint16 &color1, double error)
{
	static const uint shift[3] = { 11, 5, 0 };
	static const int top[3] = { 31, 63, 31 };
	for (uint pass = 0; pass < 8; ++pass)
	{
		bool better = false;
		for (uint end = 0; end < 2; ++end)
		{
			for (uint c = 0; c < 3; ++c)
			{
				for (int step = -1; step <= 1; step += 2)
				{
					uint16 colors[2] = { color0, color1 };
					const int value = ((colors[end] >> shift[c]) & top[c]) + step;
					if (value < 0 || value > top[c])
						continue;
					colors[end] = (uint16)((colors[end] & ~(top[c] << shift[c])) | (value << shift[c]));
					const double stepError = chooseColors(pixels, colors[0], colors[1], nullptr);
					if (stepError < error)
					{
						error = stepError;
						color0 = colors[0];
						color1 = colors[1];
						better = true;
					}
				}
			}
		}
		if (!better)
			break;
	}
	return error;
}

// The two ends of the pixels along the line they vary most along
void colorsAlongMainLine(const std::vector<CSetPixel> &pixels, uint16 &color0, uint16 &color1)
{
	double mean[3] = { 0, 0, 0 };
	for (uint i = 0; i < pixels.size(); ++i)
		for (uint c = 0; c < 3; ++c)
			mean[c] += pixels[i].Source[c];
	for (uint c = 0; c < 3; ++c)
		mean[c] /= (double)pixels.size();

	double cov[3][3];
	memset(cov, 0, sizeof(cov));
	for (uint i = 0; i < pixels.size(); ++i)
	{
		double d[3];
		for (uint c = 0; c < 3; ++c)
			d[c] = s_Metric[c] * (pixels[i].Source[c] - mean[c]);
		for (uint r = 0; r < 3; ++r)
			for (uint c = 0; c < 3; ++c)
				cov[r][c] += d[r] * d[c];
	}

	// power iteration
	double axis[3] = { 1, 1, 1 };
	for (uint pass = 0; pass < 16; ++pass)
	{
		double next[3];
		for (uint r = 0; r < 3; ++r)
			next[r] = cov[r][0] * axis[0] + cov[r][1] * axis[1] + cov[r][2] * axis[2];
		const double length = sqrt(next[0] * next[0] + next[1] * next[1] + next[2] * next[2]);
		if (length < 1e-9)
			break;
		for (uint r = 0; r < 3; ++r)
			axis[r] = next[r] / length;
	}

	double low = 0, high = 0;
	for (uint i = 0; i < pixels.size(); ++i)
	{
		double along = 0;
		for (uint c = 0; c < 3; ++c)
			along += axis[c] * s_Metric[c] * (pixels[i].Source[c] - mean[c]);
		if (i == 0 || along < low)
			low = along;
		if (i == 0 || along > high)
			high = along;
	}
	double end0[3], end1[3];
	for (uint c = 0; c < 3; ++c)
	{
		// the axis is in weighted differences
		end0[c] = std::min(255.0, std::max(0.0, mean[c] + high * axis[c] / s_Metric[c]));
		end1[c] = std::min(255.0, std::max(0.0, mean[c] + low * axis[c] / s_Metric[c]));
	}
	color0 = pack565(end0);
	color1 = pack565(end1);
}

// ***************************************************************************
// End alphas of DXTC5

// The eight alphas of a block: the two ends and six between them, or four between them, none and full
inline void makeAlphaPalette(uint8 alpha0, uint8 alpha1, int palette[8])
{
	palette[0] = alpha0;
	palette[1] = alpha1;
	if (alpha0 > alpha1)
	{
		for (int i = 1; i <= 6; ++i)
			palette[1 + i] = ((7 - i) * alpha0 + i * alpha1) / 7;
	}
	else
	{
		for (int i = 1; i <= 4; ++i)
			palette[1 + i] = ((5 - i) * alpha0 + i * alpha1) / 5;
		palette[6] = 0;
		palette[7] = 255;
	}
}

double chooseAlphas(const std::vector<CSetPixel> &pixels, uint8 alpha0, uint8 alpha1, std::vector<uint8> *choices)
{
	int palette[8];
	makeAlphaPalette(alpha0, alpha1, palette);
	double total = 0;
	for (uint i = 0; i < pixels.size(); ++i)
	{
		int best = 0;
		uint bestChoice = 0;
		for (uint k = 0; k < 8; ++k)
		{
			const int d = pixels[i].Source[3] - palette[k];
			if (k == 0 || d * d < best)
			{
				best = d * d;
				bestChoice = k;
			}
		}
		total += best;
		if (choices)
			(*choices)[i] = (uint8)bestChoice;
	}
	return total;
}

// Tries both end alphas one step up and down, while the error goes down
double stepAlphas(const std::vector<CSetPixel> &pixels, uint8 &alpha0, uint8 &alpha1, double error)
{
	for (uint pass = 0; pass < 32 && error > 0; ++pass)
	{
		bool better = false;
		for (uint end = 0; end < 2; ++end)
		{
			for (int step = -1; step <= 1; step += 2)
			{
				int alphas[2] = { alpha0, alpha1 };
				alphas[end] += step;
				if (alphas[end] < 0 || alphas[end] > 255)
					continue;
				const double stepError = chooseAlphas(pixels, (uint8)alphas[0], (uint8)alphas[1], nullptr);
				if (stepError < error)
				{
					error = stepError;
					alpha0 = (uint8)alphas[0];
					alpha1 = (uint8)alphas[1];
					better = true;
				}
			}
		}
		if (!better)
			break;
	}
	return error;
}

// ***************************************************************************
// Blocks

inline uint blockSize(uint algo)
{
	return algo == DXT1 ? 8 : 16;
}

inline uint8 *colorBlock(uint8 *block, uint algo)
{
	return algo == DXT1 ? block : block + 8;
}

inline uint16 readUint16(const uint8 *p)
{
	return (uint16)(p[0] | (p[1] << 8));
}

inline void writeUint16(uint8 *p, uint16 value)
{
	p[0] = (uint8)(value & 0xff);
	p[1] = (uint8)(value >> 8);
}

// The sixteen pixels of a block as red, green, blue, alpha
void decodeBlock(const uint8 *block, uint algo, uint8 rgba[16][4])
{
	const uint8 *color = algo == DXT1 ? block : block + 8;
	const uint16 color0 = readUint16(color);
	const uint16 color1 = readUint16(color + 2);
	int palette[4][3];
	makeColorPalette(color0, color1, palette);
	bool transparent = false;
	if (algo == DXT1 && color0 <= color1)
	{
		// three colours and a transparent one
		for (uint c = 0; c < 3; ++c)
		{
			palette[2][c] = (palette[0][c] + palette[1][c]) / 2;
			palette[3][c] = 0;
		}
		transparent = true;
	}
	const uint32 choices = (uint32)color[4] | ((uint32)color[5] << 8) | ((uint32)color[6] << 16) | ((uint32)color[7] << 24);
	for (uint i = 0; i < 16; ++i)
	{
		const uint k = (choices >> (2 * i)) & 3;
		rgba[i][0] = (uint8)palette[k][0];
		rgba[i][1] = (uint8)palette[k][1];
		rgba[i][2] = (uint8)palette[k][2];
		rgba[i][3] = (transparent && k == 3) ? 0 : 255;
	}
	if (algo == DXT3)
	{
		for (uint i = 0; i < 16; ++i)
		{
			const uint a = (block[i / 2] >> (4 * (i & 1))) & 15;
			rgba[i][3] = (uint8)(a | (a << 4));
		}
	}
	else if (algo == DXT5)
	{
		int alphas[8];
		makeAlphaPalette(block[0], block[1], alphas);
		uint64 choices64 = 0;
		for (uint b = 0; b < 6; ++b)
			choices64 |= (uint64)block[2 + b] << (8 * b);
		for (uint i = 0; i < 16; ++i)
			rgba[i][3] = (uint8)alphas[(choices64 >> (3 * i)) & 7];
	}
}

// Orders pixels by their values, so a fit depends on which pixels it gets and not on their order
bool lessSource(const CSetPixel &a, const CSetPixel &b)
{
	for (uint c = 0; c < 4; ++c)
	{
		if (a.Source[c] != b.Source[c])
			return a.Source[c] < b.Source[c];
	}
	return false;
}

// True when two pixels are stored the same way: their blocks have the same end colours and the pixels the same choice
// among them (and the same for the alpha). They are equal then however the colours between the end colours are
// rounded, which differs between decoders.
bool storedEqual(const uint8 *blocks, uint algo, uint width, uint p, uint q)
{
	const uint size = blockSize(algo);
	const uint blocksWide = width / 4;
	const uint8 *blockP = blocks + ((p / width / 4) * blocksWide + (p % width) / 4) * size;
	const uint8 *blockQ = blocks + ((q / width / 4) * blocksWide + (q % width) / 4) * size;
	const uint inP = ((p / width) & 3) * 4 + ((p % width) & 3);
	const uint inQ = ((q / width) & 3) * 4 + ((q % width) & 3);

	const uint8 *colorP = algo == DXT1 ? blockP : blockP + 8;
	const uint8 *colorQ = algo == DXT1 ? blockQ : blockQ + 8;
	if (memcmp(colorP, colorQ, 4) != 0)
		return false;
	if (((colorP[4 + inP / 4] >> (2 * (inP & 3))) & 3) != ((colorQ[4 + inQ / 4] >> (2 * (inQ & 3))) & 3))
		return false;

	if (algo == DXT3)
	{
		if (((blockP[inP / 2] >> (4 * (inP & 1))) & 15) != ((blockQ[inQ / 2] >> (4 * (inQ & 1))) & 15))
			return false;
	}
	else if (algo == DXT5)
	{
		if (blockP[0] != blockQ[0] || blockP[1] != blockQ[1])
			return false;
		uint64 choicesP = 0, choicesQ = 0;
		for (uint b = 0; b < 6; ++b)
		{
			choicesP |= (uint64)blockP[2 + b] << (8 * b);
			choicesQ |= (uint64)blockQ[2 + b] << (8 * b);
		}
		if (((choicesP >> (3 * inP)) & 7) != ((choicesQ >> (3 * inQ)) & 7))
			return false;
	}
	return true;
}

// The set a block is in (union-find)
uint findSet(std::vector<uint32> &parent, uint block)
{
	while (parent[block] != block)
	{
		parent[block] = parent[parent[block]];
		block = parent[block];
	}
	return block;
}

} // anonymous namespace

// ***************************************************************************
void CDxtcEqualPixels::decode(const uint8 *blocks, uint algo, uint width, uint height, std::vector<uint8> &rgba)
{
	nlassert(algo == DXT1 || algo == DXT3 || algo == DXT5);
	nlassert((width % 4) == 0 && (height % 4) == 0);
	rgba.resize(width * height * 4);
	const uint blocksWide = width / 4;
	const uint size = blockSize(algo);
	for (uint by = 0; by < height / 4; ++by)
	{
		for (uint bx = 0; bx < blocksWide; ++bx)
		{
			uint8 pixels[16][4];
			decodeBlock(blocks + (by * blocksWide + bx) * size, algo, pixels);
			for (uint i = 0; i < 16; ++i)
				memcpy(&rgba[((by * 4 + i / 4) * width + bx * 4 + (i & 3)) * 4], pixels[i], 4);
		}
	}
}

// ***************************************************************************
void CDxtcEqualPixels::process(uint8 *blocks, uint algo, const uint8 *rgba, uint width, uint height, const std::vector<uint32> &firstEqualPixel, const IEndColorSource *endColorSource, CStats &stats)
{
	nlassert(algo == DXT1 || algo == DXT3 || algo == DXT5);
	nlassert((width % 4) == 0 && (height % 4) == 0);
	nlassert(firstEqualPixel.size() == width * height);

	const uint blocksWide = width / 4;
	const uint numBlocks = blocksWide * (height / 4);
	const uint size = blockSize(algo);

	// the sets of blocks that share equal pixels
	std::vector<uint32> parent(numBlocks);
	for (uint b = 0; b < numBlocks; ++b)
		parent[b] = b;
	std::vector<bool> shares(numBlocks, false);
	for (uint y = 0; y < height; ++y)
	{
		for (uint x = 0; x < width; ++x)
		{
			const uint first = firstEqualPixel[y * width + x];
			if (first == y * width + x)
				continue;
			nlassert(memcmp(rgba + first * 4, rgba + (y * width + x) * 4, 4) == 0);
			const uint block = (y / 4) * blocksWide + x / 4;
			const uint firstBlock = (first / width / 4) * blocksWide + (first % width) / 4;
			shares[block] = true;
			shares[firstBlock] = true;
			const uint a = findSet(parent, block);
			const uint b = findSet(parent, firstBlock);
			if (a != b)
				parent[std::max(a, b)] = std::min(a, b);
		}
	}

	// the blocks of each set, in their order in the picture
	std::vector<std::vector<uint32>> sets(numBlocks);
	for (uint b = 0; b < numBlocks; ++b)
	{
		if (shares[b])
			sets[findSet(parent, b)].push_back(b);
	}

	std::vector<uint8> decoded;
	decode(blocks, algo, width, height, decoded);
	for (uint p = 0; p < width * height; ++p)
	{
		if (firstEqualPixel[p] != p && !storedEqual(blocks, algo, width, p, firstEqualPixel[p]))
			++stats.UnequalBefore;
	}

	for (uint s = 0; s < numBlocks; ++s)
	{
		const std::vector<uint32> &set = sets[s];
		if (set.empty())
			continue;
		++stats.Sets;

		// the pixels of the set, and whether its equal pixels come out equal already
		std::vector<CSetPixel> pixels;
		pixels.reserve(set.size() * 16);
		bool equal = true;
		for (uint m = 0; m < set.size(); ++m)
		{
			const uint bx = set[m] % blocksWide;
			const uint by = set[m] / blocksWide;
			for (uint i = 0; i < 16; ++i)
			{
				const uint p = (by * 4 + i / 4) * width + bx * 4 + (i & 3);
				CSetPixel pixel;
				for (uint c = 0; c < 4; ++c)
					pixel.Source[c] = rgba[p * 4 + c];
				pixel.Block = m;
				pixel.InBlock = i;
				pixels.push_back(pixel);
				if (firstEqualPixel[p] != p && !storedEqual(blocks, algo, width, p, firstEqualPixel[p]))
					equal = false;
			}
		}

		// the pixels the end colours are made from: those of the source, in an order of their own, or those of the set
		std::vector<CSetPixel> fitPixels;
		std::vector<uint32> sourcePixels;
		const bool fromSource = endColorSource && endColorSource->getEndColorPixels(set[0] % blocksWide, set[0] / blocksWide, sourcePixels);
		if (fromSource)
		{
			nlassert(!sourcePixels.empty());
			fitPixels.resize(sourcePixels.size());
			for (uint i = 0; i < sourcePixels.size(); ++i)
			{
				nlassert(sourcePixels[i] < width * height);
				for (uint c = 0; c < 4; ++c)
					fitPixels[i].Source[c] = rgba[sourcePixels[i] * 4 + c];
				fitPixels[i].Block = 0;
				fitPixels[i].InBlock = 0;
			}
			std::sort(fitPixels.begin(), fitPixels.end(), lessSource);
			++stats.SetsFromSource;
		}
		else
		{
			if (equal)
				continue;
			fitPixels = pixels;
		}

		++stats.SetsCompressed;
		stats.Blocks += (uint)set.size();
		stats.Pixels += (uint)pixels.size();
		for (uint i = 0; i < pixels.size(); ++i)
		{
			const uint bx = set[pixels[i].Block] % blocksWide;
			const uint by = set[pixels[i].Block] / blocksWide;
			const uint p = (by * 4 + pixels[i].InBlock / 4) * width + bx * 4 + (pixels[i].InBlock & 3);
			for (uint c = 0; c < 3; ++c)
			{
				const double d = (double)pixels[i].Source[c] - (double)decoded[p * 4 + c];
				stats.SquareErrorBefore += d * d;
			}
		}

		// *** End colours: from those of each block of the set and from the line the pixels vary along, improved.
		// With a source the blocks are left out: their end colours were made from pixels the source does not have.
		uint16 bestColor0 = 0, bestColor1 = 0;
		double bestError = -1;
		for (uint m = fromSource ? (uint)set.size() : 0; m <= set.size(); ++m)
		{
			uint16 color0, color1;
			if (m < set.size())
			{
				const uint8 *color = colorBlock(blocks + set[m] * size, algo);
				color0 = readUint16(color);
				color1 = readUint16(color + 2);
			}
			else
			{
				colorsAlongMainLine(fitPixels, color0, color1);
			}
			const double error = improveColors(fitPixels, color0, color1);
			if (bestError < 0 || error < bestError)
			{
				bestError = error;
				bestColor0 = color0;
				bestColor1 = color1;
			}
		}
		stepColors(fitPixels, bestColor0, bestColor1, bestError);

		// DXTC1 takes the larger end colour first for four colours; equal end colours make every pixel choose the first
		if (bestColor0 < bestColor1)
			std::swap(bestColor0, bestColor1);
		std::vector<uint8> choices(pixels.size());
		chooseColors(pixels, bestColor0, bestColor1, &choices);

		// *** End alphas of DXTC5: from those of each block of the set, the lowest and highest alpha, and the lowest
		// and highest alpha that is neither none nor full
		uint8 bestAlpha0 = 255, bestAlpha1 = 255;
		std::vector<uint8> alphaChoices(pixels.size(), 0);
		if (algo == DXT5)
		{
			int low = 255, high = 0, lowInside = 255, highInside = 0;
			for (uint i = 0; i < fitPixels.size(); ++i)
			{
				const int a = fitPixels[i].Source[3];
				low = std::min(low, a);
				high = std::max(high, a);
				if (a != 0 && a != 255)
				{
					lowInside = std::min(lowInside, a);
					highInside = std::max(highInside, a);
				}
			}
			double bestAlphaError = -1;
			for (uint m = fromSource ? (uint)set.size() : 0; m < set.size() + 2; ++m)
			{
				uint8 alpha0, alpha1;
				if (m < set.size())
				{
					alpha0 = blocks[set[m] * size];
					alpha1 = blocks[set[m] * size + 1];
				}
				else if (m == set.size())
				{
					alpha0 = (uint8)high;
					alpha1 = (uint8)low;
				}
				else
				{
					if (lowInside > highInside)
						continue;
					alpha0 = (uint8)lowInside;
					alpha1 = (uint8)highInside;
				}
				double error = chooseAlphas(fitPixels, alpha0, alpha1, nullptr);
				error = stepAlphas(fitPixels, alpha0, alpha1, error);
				if (bestAlphaError < 0 || error < bestAlphaError)
				{
					bestAlphaError = error;
					bestAlpha0 = alpha0;
					bestAlpha1 = alpha1;
				}
			}
			chooseAlphas(pixels, bestAlpha0, bestAlpha1, &alphaChoices);
		}

		// *** Write the blocks
		for (uint m = 0; m < set.size(); ++m)
		{
			uint8 *block = blocks + set[m] * size;
			uint8 *color = colorBlock(block, algo);
			writeUint16(color, bestColor0);
			writeUint16(color + 2, bestColor1);
			uint32 bits = 0;
			uint64 alphaBits = 0;
			for (uint i = 0; i < 16; ++i)
			{
				// the pixels of a block follow each other in the set
				nlassert(pixels[m * 16 + i].Block == m && pixels[m * 16 + i].InBlock == i);
				bits |= (uint32)choices[m * 16 + i] << (2 * i);
				alphaBits |= (uint64)alphaChoices[m * 16 + i] << (3 * i);
			}
			color[4] = (uint8)(bits & 0xff);
			color[5] = (uint8)((bits >> 8) & 0xff);
			color[6] = (uint8)((bits >> 16) & 0xff);
			color[7] = (uint8)(bits >> 24);
			if (algo == DXT5)
			{
				block[0] = bestAlpha0;
				block[1] = bestAlpha1;
				for (uint b = 0; b < 6; ++b)
					block[2 + b] = (uint8)((alphaBits >> (8 * b)) & 0xff);
			}
			// DXTC3 keeps its alphas: each pixel has its own, and equal pixels got equal ones

			uint8 after[16][4];
			decodeBlock(block, algo, after);
			for (uint i = 0; i < 16; ++i)
			{
				for (uint c = 0; c < 3; ++c)
				{
					const double d = (double)pixels[m * 16 + i].Source[c] - (double)after[i][c];
					stats.SquareErrorAfter += d * d;
				}
			}
		}
	}

	for (uint p = 0; p < width * height; ++p)
	{
		if (firstEqualPixel[p] != p && !storedEqual(blocks, algo, width, p, firstEqualPixel[p]))
			++stats.UnequalAfter;
	}
}
