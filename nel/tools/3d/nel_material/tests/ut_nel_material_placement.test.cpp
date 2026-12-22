/**
 * \file ut_nel_material_placement.test.cpp
 * \brief The matrix of the placement of a map and the texture coordinates baked with it, to the bit, each float as its 32
 * bits: for 15 placements (angles about V and W, tilings, offsets, and all together) the texture matrix the export plugin
 * wrote into the material of a plane, and the UVs it wrote for the nine corners of that plane where it bakes the placement
 * instead (NLMTL::placementMatrix, NLMTL::uvMatrixToNel, NLMTL::bakeCoordinates). The values as constants. Always run.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <gtest/gtest.h>

#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/matrix.h>

#include "../material_build.h"
#include "../material_params.h"

using namespace NLMTL;

namespace {

float fromBits(uint32 bits)
{
	float f;
	memcpy(&f, &bits, sizeof(f));
	return f;
}

uint32 toBits(float f)
{
	uint32 bits;
	memcpy(&bits, &f, sizeof(bits));
	return bits;
}

// The nine map vertices of the plane (u, v, w)
// clang-format off
const uint32 s_MapVertices[9][3] = {
	{ 0x00000000u, 0x00000000u, 0x00000000u },
	{ 0x3f000000u, 0x00000000u, 0x00000000u },
	{ 0x3f800000u, 0x00000000u, 0x3f800000u },
	{ 0x00000000u, 0x3f000000u, 0x00000000u },
	{ 0x3f000000u, 0x3f000000u, 0x00000000u },
	{ 0x3f800000u, 0x3f000000u, 0x00000000u },
	{ 0x00000000u, 0x3f800000u, 0x00000000u },
	{ 0x3f000000u, 0x3f800000u, 0x00000000u },
	{ 0x3f800000u, 0x3f800000u, 0x00000000u },
};

// A placement (the angles in degrees, one tiling and one offset for U and V), the rows and the translation of the texture
// matrix the plugin wrote, and the U and V of the nine map vertices it baked
struct SPlacementRow
{
	const char *Name;
	int VAngle, WAngle;
	float Tiling, Offset;
	uint32 Rows[9];
	uint32 Translation[3];
	uint32 U[9], V[9];
};

const SPlacementRow s_Placements[] = {
	{ "w0", 0, 0, 1.f, 0.f,
	    { 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
	    { 0x00000000u, 0x00000000u, 0x00000000u },
	    { 0x00000000u, 0x3f000000u, 0x3f800000u, 0x00000000u, 0x3f000000u, 0x3f800000u, 0x00000000u, 0x3f000000u, 0x3f800000u },
	    { 0x3f800000u, 0x3f800000u, 0x3f800000u, 0x3f000000u, 0x3f000000u, 0x3f000000u, 0x00000000u, 0x00000000u, 0x00000000u } },
	{ "w30", 0, 30, 1.f, 0.f,
	    { 0x3f5db3d8u, 0x3f000000u, 0x00000000u, 0xbf000000u, 0x3f5db3d8u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0xbe3b67aeu, 0x3ea24c28u, 0x00000000u },
	    { 0x3ea24c29u, 0x3f400000u, 0x3f976cf6u, 0x3d8930a4u, 0x3f000000u, 0x3f6ed9ecu, 0xbe3b67aeu, 0x3e800001u, 0x3f2ed9ecu },
	    { 0x3f976cf6u, 0x3f6ed9ecu, 0x3f2ed9ecu, 0x3f400000u, 0x3f000000u, 0x3e800000u, 0x3ea24c28u, 0x3d8930a0u, 0xbe3b67b0u } },
	{ "w45", 0, 45, 1.f, 0.f,
	    { 0x3f3504f4u, 0x3f3504f3u, 0x00000000u, 0xbf3504f3u, 0x3f3504f3u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0xbe5413ccu, 0x3f000001u, 0x00000000u },
	    { 0x3f000000u, 0x3f5a827au, 0x3f9a827au, 0x3e15f61au, 0x3f000000u, 0x3f5a827au, 0xbe5413ccu, 0x3e15f61cu, 0x3f000001u },
	    { 0x3f9a827au, 0x3f5a827au, 0x3f000000u, 0x3f5a827au, 0x3f000000u, 0x3e15f61cu, 0x3f000000u, 0x3e15f61cu, 0xbe5413d0u } },
	{ "w90", 0, 90, 1.f, 0.f,
	    { 0x00000000u, 0x3f800000u, 0x00000000u, 0xbf800000u, 0xb3000000u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0x00000000u, 0x3f800000u, 0x00000000u },
	    { 0x3f800000u, 0x3f800000u, 0x3f800000u, 0x3f000000u, 0x3f000000u, 0x3f000000u, 0x00000000u, 0x00000000u, 0x00000000u },
	    { 0x3f800000u, 0x3f000000u, 0x00000000u, 0x3f800000u, 0x3f000000u, 0x00000000u, 0x3f800000u, 0x3f000000u, 0x00000000u } },
	{ "w136", 0, 136, 1.f, 0.f,
	    { 0xbf3826a6u, 0x3f31d522u, 0x00000000u, 0xbf31d522u, 0xbf3826a6u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0x3f0328c2u, 0x3f9a7ef2u, 0x00000000u },
	    { 0x3f9a7ef2u, 0x3f58ea91u, 0x3ef9ae7cu, 0x3f5c1353u, 0x3f000000u, 0x3e0fb2b0u, 0x3f0328c2u, 0x3e1c55c0u, 0xbe53f790u },
	    { 0x3ef9ae7cu, 0x3e0fb2b4u, 0xbe53f790u, 0x3f58ea91u, 0x3f000000u, 0x3e1c55bcu, 0x3f9a7ef2u, 0x3f5c1353u, 0x3f0328c2u } },
	{ "w180", 0, 180, 1.f, 0.f,
	    { 0xbf800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0xbf800000u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0x3f800000u, 0x3f800000u, 0x00000000u },
	    { 0x3f800000u, 0x3f000000u, 0x00000000u, 0x3f800000u, 0x3f000000u, 0x00000000u, 0x3f800000u, 0x3f000000u, 0x00000000u },
	    { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f000000u, 0x3f000000u, 0x3f000000u, 0x3f800000u, 0x3f800000u, 0x3f800000u } },
	{ "w270", 0, 270, 1.f, 0.f,
	    { 0x00000000u, 0xbf800000u, 0x00000000u, 0x3f800000u, 0x80000000u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0x3f800000u, 0x00000000u, 0x00000000u },
	    { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f000000u, 0x3f000000u, 0x3f000000u, 0x3f800000u, 0x3f800000u, 0x3f800000u },
	    { 0x00000000u, 0x3f000000u, 0x3f800000u, 0x00000000u, 0x3f000000u, 0x3f800000u, 0x00000000u, 0x3f000000u, 0x3f800000u } },
	{ "v180", 180, 0, 1.f, 0.f,
	    { 0xbf800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0xbf800000u },
	    { 0x3f800000u, 0x00000000u, 0x3f800000u },
	    { 0x3f800000u, 0x3f000000u, 0x00000000u, 0x3f800000u, 0x3f000000u, 0x00000000u, 0x3f800000u, 0x3f000000u, 0x00000000u },
	    { 0x3f800000u, 0x3f800000u, 0x3f800000u, 0x3f000000u, 0x3f000000u, 0x3f000000u, 0x00000000u, 0x00000000u, 0x00000000u } },
	{ "v180 w180", 180, 180, 1.f, 0.f,
	    { 0x3f7fffffu, 0xb3800000u, 0x33800000u, 0x00000000u, 0xbf800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0xbf800000u },
	    { 0x00000000u, 0x3f800000u, 0x3f800000u },
	    { 0xb3800000u, 0x3efffffdu, 0x3f7fffffu, 0xb3000000u, 0x3efffffeu, 0x3f7fffffu, 0x00000000u, 0x3efffffeu, 0x3f7fffffu },
	    { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f000000u, 0x3f000000u, 0x3f000000u, 0x3f800000u, 0x3f800000u, 0x3f800000u } },
	{ "tile2", 0, 0, 2.f, 0.f,
	    { 0x40000000u, 0x80000000u, 0x00000000u, 0x00000000u, 0x40000000u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0xbf000000u, 0xbf000000u, 0x00000000u },
	    { 0xbf000000u, 0x3f000000u, 0x3fc00000u, 0xbf000000u, 0x3f000000u, 0x3fc00000u, 0xbf000000u, 0x3f000000u, 0x3fc00000u },
	    { 0x3fc00000u, 0x3fc00000u, 0x3fc00000u, 0x3f000000u, 0x3f000000u, 0x3f000000u, 0xbf000000u, 0xbf000000u, 0xbf000000u } },
	{ "tile0.5", 0, 0, 0.5f, 0.f,
	    { 0x3f000000u, 0x80000000u, 0x00000000u, 0x00000000u, 0x3f000000u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0x3e800000u, 0x3e800000u, 0x00000000u },
	    { 0x3e800000u, 0x3f000000u, 0x3f400000u, 0x3e800000u, 0x3f000000u, 0x3f400000u, 0x3e800000u, 0x3f000000u, 0x3f400000u },
	    { 0x3f400000u, 0x3f400000u, 0x3f400000u, 0x3f000000u, 0x3f000000u, 0x3f000000u, 0x3e800000u, 0x3e800000u, 0x3e800000u } },
	{ "tile1.1", 0, 0, 1.1f, 0.f,
	    { 0x3f8cccccu, 0x80000000u, 0x00000000u, 0x00000000u, 0x3f8cccccu, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0xbd4cccd0u, 0xbd4cccc0u, 0x00000000u },
	    { 0xbd4cccd0u, 0x3efffffeu, 0x3f866666u, 0xbd4cccd0u, 0x3efffffeu, 0x3f866666u, 0xbd4cccd0u, 0x3efffffeu, 0x3f866666u },
	    { 0x3f866666u, 0x3f866666u, 0x3f866666u, 0x3f000001u, 0x3f000001u, 0x3f000001u, 0xbd4cccc0u, 0xbd4cccc0u, 0xbd4cccc0u } },
	{ "offset0.05", 0, 0, 1.f, 0.05f,
	    { 0x3f800000u, 0x80000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0xbd4cccd0u, 0x3d4cccc0u, 0x00000000u },
	    { 0xbd4cccd0u, 0x3ee66666u, 0x3f733333u, 0xbd4cccd0u, 0x3ee66666u, 0x3f733333u, 0xbd4cccd0u, 0x3ee66666u, 0x3f733333u },
	    { 0x3f866666u, 0x3f866666u, 0x3f866666u, 0x3f0ccccdu, 0x3f0ccccdu, 0x3f0ccccdu, 0x3d4cccd0u, 0x3d4cccd0u, 0x3d4cccd0u } },
	{ "offset0.5", 0, 0, 1.f, 0.5f,
	    { 0x3f800000u, 0x80000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0xbf000000u, 0x3f000000u, 0x00000000u },
	    { 0xbf000000u, 0x00000000u, 0x3f000000u, 0xbf000000u, 0x00000000u, 0x3f000000u, 0xbf000000u, 0x00000000u, 0x3f000000u },
	    { 0x3fc00000u, 0x3fc00000u, 0x3fc00000u, 0x3f800000u, 0x3f800000u, 0x3f800000u, 0x3f000000u, 0x3f000000u, 0x3f000000u } },
	{ "w30 tile1.1 offset0.05", 0, 30, 1.1f, 0.05f,
	    { 0x3f73df6du, 0x3f0ccccdu, 0x00000000u, 0xbf0ccccdu, 0x3f73df6du, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u },
	    { 0xbe8afae4u, 0x3ebf64feu, 0x00000000u },
	    { 0x3e8e9eb6u, 0x3f413f12u, 0x3f9d9764u, 0x3b68f480u, 0x3ef5b156u, 0x3f74c861u, 0xbe8afae4u, 0x3e51c912u, 0x3f2e61fbu },
	    { 0x3fa9c8f6u, 0x3f8695c3u, 0x3f46c520u, 0x3f59a236u, 0x3f133bd0u, 0x3e99aad2u, 0x3ebf6500u, 0x3dca60c8u, 0xbe346930u } },
};
// clang-format on

CTextureSlot slotOf(const SPlacementRow &row)
{
	CTextureSlot slot;
	slot.VAngle = (float)(row.VAngle * NLMISC::Pi / 180.0);
	slot.WAngle = (float)(row.WAngle * NLMISC::Pi / 180.0);
	slot.UTiling = slot.VTiling = row.Tiling;
	slot.UOffset = slot.VOffset = row.Offset;
	return slot;
}

} /* anonymous namespace */

TEST(NelMaterialPlacement, TheTextureMatrixIsTheExportPluginsToTheBit)
{
	for (size_t p = 0; p < sizeof(s_Placements) / sizeof(s_Placements[0]); ++p)
	{
		const SPlacementRow &row = s_Placements[p];
		const NLMISC::CMatrix m = uvMatrixToNel(placementMatrix(slotOf(row)));
		NLMISC::CVector i, j, k, t;
		m.getRot(i, j, k);
		m.getPos(t);
		const float rows[9] = { i.x, j.x, k.x, i.y, j.y, k.y, i.z, j.z, k.z };
		// (by value: a zero of either sign; EXPECT_EQ prints both numbers)
		for (uint c = 0; c < 9; ++c)
			EXPECT_EQ(fromBits(row.Rows[c]), rows[c]) << row.Name << ", row " << c / 3 << " column " << c % 3;
		EXPECT_EQ(fromBits(row.Translation[0]), t.x) << row.Name;
		EXPECT_EQ(fromBits(row.Translation[1]), t.y) << row.Name;
		EXPECT_EQ(fromBits(row.Translation[2]), t.z) << row.Name;
	}
}

TEST(NelMaterialPlacement, TheBakedCoordinatesAreTheExportPluginsToTheBit)
{
	for (size_t p = 0; p < sizeof(s_Placements) / sizeof(s_Placements[0]); ++p)
	{
		const SPlacementRow &row = s_Placements[p];
		const CUVMatrix m = placementMatrix(slotOf(row));
		for (uint v = 0; v < 9; ++v)
		{
			float bakedU, bakedV;
			bakeCoordinates(m, fromBits(s_MapVertices[v][0]), fromBits(s_MapVertices[v][1]), fromBits(s_MapVertices[v][2]), 0.f, 0.f, 1.f, 1.f, bakedU, bakedV);
			EXPECT_EQ(fromBits(row.U[v]), bakedU) << row.Name << ", map vertex " << v;
			EXPECT_EQ(fromBits(row.V[v]), bakedV) << row.Name << ", map vertex " << v;
		}
	}
}

// The crop and the turn of V are one expression, rounded once, as the reference export has the UVs of its cropped maps (some
// of these values are a float step off when each operation is rounded)
TEST(NelMaterialPlacement, TheCropAndTheTurnOfVAreRoundedOnce)
{
	const CUVMatrix m = CUVMatrix::identity();
	uint roundedTwice = 0;
	for (uint i = 0; i <= 1000; ++i)
	{
		const float v = (float)i / 1000.f, cropV = 0.123f, cropH = 0.456f;
		float bakedU, bakedV;
		bakeCoordinates(m, v, v, 0.f, cropV, cropV, cropH, cropH, bakedU, bakedV);
		EXPECT_EQ(toBits((float)((double)v * cropH + cropV)), toBits(bakedU)) << i;
		EXPECT_EQ(toBits((float)((1.0 - v) * cropH + cropV)), toBits(bakedV)) << i;
		const float turned = 1.f - v, scaled = turned * cropH;
		if (scaled + cropV != bakedV)
			++roundedTwice;
	}
	EXPECT_GT(roundedTwice, 0u);
}

/* end of file */
