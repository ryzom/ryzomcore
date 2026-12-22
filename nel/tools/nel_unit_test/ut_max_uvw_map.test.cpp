/**
 * \file ut_max_uvw_map.test.cpp
 * \brief The mapping of a UVW Map as the modelling program makes it, to the bit, each float as its 32 bits: the map verts
 * of 84 triangles under a UVW Map of box mapping whose normals lean by up to 1e-6 radians to either side of 45 degrees
 * between two axes, with the normals the program made of them (UVWMAP::projectMap, UVWMAP::objectToMap,
 * MAXMATH::faceNormal), and the angle around the axis of a cylindrical mapping at the vertices of two Cylinders. The
 * values as constants; no file is read. Always run.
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

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>

#include <cstring>
#include <map>
#include <vector>

#include "../3d/pipeline_max_export_common/max_math.h"
#include "../3d/pipeline_max_export_common/uvw_map_mod.h"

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

MAXMATH::Point3M point(const uint32 *p)
{
	const MAXMATH::Point3M r = { fromBits(p[0]), fromBits(p[1]), fromBits(p[2]) };
	return r;
}

// A triangle whose first corner is the origin, its map vert (1/2, 1/2, 1/2): its second and third corner, the normal the
// program made of it, and the map verts of its second and third corner. In groups by the two axes its normal lies
// between and their signs, the lean from -1e-6 to 1e-6 radians towards the second axis (0 the exact tie).
struct SBoxFace
{
	uint32 V1[3], V2[3], Normal[3];
	uint32 T1[3], T2[3];
};

// clang-format off
const SBoxFace s_BoxFaces[] = {
	// xy ++
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504e7u, 0xbf3504ffu, 0x00000000u }, { 0x3f3504ffu, 0x3f3504e7u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e16529au, 0x3f000000u, 0x3f5a6b4au } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504efu, 0xbf3504f7u, 0x00000000u }, { 0x3f3504f7u, 0x3f3504efu, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652aau, 0x3f000000u, 0x3f5a6b4eu } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504f2u, 0xbf3504f5u, 0x00000000u }, { 0x3f3504f5u, 0x3f3504f2u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652aeu, 0x3f000000u, 0x3f5a6b50u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0xbf800000u, 0x00000000u }, { 0x3f3504f3u, 0x3f3504f3u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3a02f400u, 0x3f000000u, 0x3f7fdf3fu } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504f5u, 0xbf3504f2u, 0x00000000u }, { 0x3f3504f2u, 0x3f3504f5u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652b4u, 0x3f000000u, 0x3f5a6b52u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504f7u, 0xbf3504efu, 0x00000000u }, { 0x3f3504efu, 0x3f3504f7u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652b6u, 0x3f000000u, 0x3e1652bau } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504ffu, 0xbf3504e7u, 0x00000000u }, { 0x3f3504e7u, 0x3f3504ffu, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652a6u, 0x3f000000u, 0x3e1652cau } },
	// xy --
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504e7u, 0x3f3504ffu, 0x00000000u }, { 0xbf3504ffu, 0xbf3504e7u, 0x80000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e16529au, 0x3f000000u, 0x3e1652d6u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504efu, 0x3f3504f7u, 0x00000000u }, { 0xbf3504f7u, 0xbf3504efu, 0x80000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652aau, 0x3f000000u, 0x3e1652c6u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504f2u, 0x3f3504f5u, 0x00000000u }, { 0xbf3504f5u, 0xbf3504f2u, 0x80000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652aeu, 0x3f000000u, 0x3e1652c0u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf800000u, 0x3f800000u, 0x00000000u }, { 0xbf3504f3u, 0xbf3504f3u, 0x80000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3a02f400u, 0x3f000000u, 0x3a030400u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504f5u, 0x3f3504f2u, 0x00000000u }, { 0xbf3504f2u, 0xbf3504f5u, 0x80000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652b4u, 0x3f000000u, 0x3e1652bau } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504f7u, 0x3f3504efu, 0x00000000u }, { 0xbf3504efu, 0xbf3504f7u, 0x80000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652b6u, 0x3f000000u, 0x3f5a6b52u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504ffu, 0x3f3504e7u, 0x00000000u }, { 0xbf3504e7u, 0xbf3504ffu, 0x80000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652a6u, 0x3f000000u, 0x3f5a6b4eu } },
	// xy +-
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504e7u, 0xbf3504ffu, 0x00000000u }, { 0x3f3504ffu, 0xbf3504e7u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652a6u, 0x3f000000u, 0x3e1652cau } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504efu, 0xbf3504f7u, 0x00000000u }, { 0x3f3504f7u, 0xbf3504efu, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652b6u, 0x3f000000u, 0x3e1652bau } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504f2u, 0xbf3504f5u, 0x00000000u }, { 0x3f3504f5u, 0xbf3504f2u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652b4u, 0x3f000000u, 0x3e1652bau } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf800000u, 0xbf800000u, 0x00000000u }, { 0x3f3504f3u, 0xbf3504f3u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3a02f400u, 0x3f000000u, 0x3a030400u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504f5u, 0xbf3504f2u, 0x00000000u }, { 0x3f3504f2u, 0xbf3504f5u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652aeu, 0x3f000000u, 0x3e1652c0u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504f7u, 0xbf3504efu, 0x00000000u }, { 0x3f3504efu, 0xbf3504f7u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652aau, 0x3f000000u, 0x3e1652c6u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0xbf3504ffu, 0xbf3504e7u, 0x00000000u }, { 0x3f3504e7u, 0xbf3504ffu, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e16529au, 0x3f000000u, 0x3e1652d6u } },
	// xy -+
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504e7u, 0x3f3504ffu, 0x00000000u }, { 0xbf3504ffu, 0x3f3504e7u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652a6u, 0x3f000000u, 0x3f5a6b4eu } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504efu, 0x3f3504f7u, 0x00000000u }, { 0xbf3504f7u, 0x3f3504efu, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652b6u, 0x3f000000u, 0x3f5a6b52u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504f2u, 0x3f3504f5u, 0x00000000u }, { 0xbf3504f5u, 0x3f3504f2u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652b4u, 0x3f000000u, 0x3f5a6b52u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x3f800000u, 0x00000000u }, { 0xbf3504f3u, 0x3f3504f3u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3a02f400u, 0x3f000000u, 0x3f7fdf3fu } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504f5u, 0x3f3504f2u, 0x00000000u }, { 0xbf3504f2u, 0x3f3504f5u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652aeu, 0x3f000000u, 0x3f5a6b50u } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504f7u, 0x3f3504efu, 0x00000000u }, { 0xbf3504efu, 0x3f3504f7u, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e1652aau, 0x3f000000u, 0x3f5a6b4eu } },
	{ { 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f3504ffu, 0x3f3504e7u, 0x00000000u }, { 0xbf3504e7u, 0x3f3504ffu, 0x00000000u },
	    { 0x3f000000u, 0x3f7fdf43u, 0x3f000000u }, { 0x3e16529au, 0x3f000000u, 0x3f5a6b4au } },
	// xz ++
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504e7u, 0x00000000u, 0x3f3504ffu }, { 0x3f3504ffu, 0x00000000u, 0x3f3504e7u },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3f000002u }, { 0x3f000001u, 0x3f5a6b59u, 0x3e1652d0u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504efu, 0x00000000u, 0x3f3504f7u }, { 0x3f3504f7u, 0x00000000u, 0x3f3504efu },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3f000002u }, { 0x3f000001u, 0x3f5a6b55u, 0x3e1652c0u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504f2u, 0x00000000u, 0x3f3504f5u }, { 0x3f3504f5u, 0x00000000u, 0x3f3504f2u },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3f000002u }, { 0x3f000001u, 0x3f5a6b54u, 0x3e1652bau } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf800000u, 0x00000000u, 0x3f800000u }, { 0x3f3504f3u, 0x00000000u, 0x3f3504f3u },
	    { 0x3f000002u, 0x3f7fdf41u, 0x3f000000u }, { 0x3a02fc00u, 0x3f000002u, 0x3f7fdf43u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504f5u, 0x00000000u, 0x3f3504f2u }, { 0x3f3504f2u, 0x00000000u, 0x3f3504f5u },
	    { 0x3f000002u, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652b4u, 0x3f000001u, 0x3f5a6b52u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504f7u, 0x00000000u, 0x3f3504efu }, { 0x3f3504efu, 0x00000000u, 0x3f3504f7u },
	    { 0x3f000002u, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652b0u, 0x3f000001u, 0x3f5a6b51u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504ffu, 0x00000000u, 0x3f3504e7u }, { 0x3f3504e7u, 0x00000000u, 0x3f3504ffu },
	    { 0x3f000002u, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652a0u, 0x3f000001u, 0x3f5a6b4du } },
	// xz --
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504e7u, 0x00000000u, 0xbf3504ffu }, { 0xbf3504ffu, 0x80000000u, 0xbf3504e7u },
	    { 0x3a02fc00u, 0x3f000000u, 0x3f000002u }, { 0x3f000001u, 0x3e16529cu, 0x3f5a6b4cu } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504efu, 0x00000000u, 0xbf3504f7u }, { 0xbf3504f7u, 0x80000000u, 0xbf3504efu },
	    { 0x3a02fc00u, 0x3f000000u, 0x3f000002u }, { 0x3f000001u, 0x3e1652acu, 0x3f5a6b50u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504f2u, 0x00000000u, 0xbf3504f5u }, { 0xbf3504f5u, 0x80000000u, 0xbf3504f2u },
	    { 0x3a02fc00u, 0x3f000000u, 0x3f000002u }, { 0x3f000001u, 0x3e1652b0u, 0x3f5a6b52u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0xbf800000u }, { 0xbf3504f3u, 0x80000000u, 0xbf3504f3u },
	    { 0x3efffffcu, 0x3f7fdf41u, 0x3f000000u }, { 0x3a02fc00u, 0x3efffffcu, 0x3a02f400u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504f5u, 0x00000000u, 0xbf3504f2u }, { 0xbf3504f2u, 0x80000000u, 0xbf3504f5u },
	    { 0x3efffffcu, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652b4u, 0x3efffffdu, 0x3e1652b6u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504f7u, 0x00000000u, 0xbf3504efu }, { 0xbf3504efu, 0x80000000u, 0xbf3504f7u },
	    { 0x3efffffcu, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652b0u, 0x3efffffdu, 0x3e1652bcu } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504ffu, 0x00000000u, 0xbf3504e7u }, { 0xbf3504e7u, 0x80000000u, 0xbf3504ffu },
	    { 0x3efffffcu, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652a0u, 0x3efffffdu, 0x3e1652ccu } },
	// xz +-
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504e7u, 0x00000000u, 0x3f3504ffu }, { 0x3f3504ffu, 0x00000000u, 0xbf3504e7u },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3f000002u }, { 0x3efffffdu, 0x3f5a6b59u, 0x3f5a6b4cu } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504efu, 0x00000000u, 0x3f3504f7u }, { 0x3f3504f7u, 0x00000000u, 0xbf3504efu },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3f000002u }, { 0x3efffffdu, 0x3f5a6b55u, 0x3f5a6b50u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504f2u, 0x00000000u, 0x3f3504f5u }, { 0x3f3504f5u, 0x00000000u, 0xbf3504f2u },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3f000002u }, { 0x3efffffdu, 0x3f5a6b54u, 0x3f5a6b52u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0x3f800000u }, { 0x3f3504f3u, 0x00000000u, 0xbf3504f3u },
	    { 0x3efffffcu, 0x3f7fdf41u, 0x3f000000u }, { 0x3a02fc00u, 0x3efffffcu, 0x3f7fdf43u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504f5u, 0x00000000u, 0x3f3504f2u }, { 0x3f3504f2u, 0x00000000u, 0xbf3504f5u },
	    { 0x3efffffcu, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652b4u, 0x3efffffdu, 0x3f5a6b52u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504f7u, 0x00000000u, 0x3f3504efu }, { 0x3f3504efu, 0x00000000u, 0xbf3504f7u },
	    { 0x3efffffcu, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652b0u, 0x3efffffdu, 0x3f5a6b51u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f3504ffu, 0x00000000u, 0x3f3504e7u }, { 0x3f3504e7u, 0x00000000u, 0xbf3504ffu },
	    { 0x3efffffcu, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652a0u, 0x3efffffdu, 0x3f5a6b4du } },
	// xz -+
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504e7u, 0x00000000u, 0xbf3504ffu }, { 0xbf3504ffu, 0x00000000u, 0x3f3504e7u },
	    { 0x3a02fc00u, 0x3f000000u, 0x3f000002u }, { 0x3efffffdu, 0x3e16529cu, 0x3e1652d0u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504efu, 0x00000000u, 0xbf3504f7u }, { 0xbf3504f7u, 0x00000000u, 0x3f3504efu },
	    { 0x3a02fc00u, 0x3f000000u, 0x3f000002u }, { 0x3efffffdu, 0x3e1652acu, 0x3e1652c0u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504f2u, 0x00000000u, 0xbf3504f5u }, { 0xbf3504f5u, 0x00000000u, 0x3f3504f2u },
	    { 0x3a02fc00u, 0x3f000000u, 0x3f000002u }, { 0x3efffffdu, 0x3e1652b0u, 0x3e1652bau } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf800000u, 0x00000000u, 0xbf800000u }, { 0xbf3504f3u, 0x00000000u, 0x3f3504f3u },
	    { 0x3f000002u, 0x3f7fdf41u, 0x3f000000u }, { 0x3a02fc00u, 0x3f000002u, 0x3a02f400u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504f5u, 0x00000000u, 0xbf3504f2u }, { 0xbf3504f2u, 0x00000000u, 0x3f3504f5u },
	    { 0x3f000002u, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652b4u, 0x3f000001u, 0x3e1652b6u } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504f7u, 0x00000000u, 0xbf3504efu }, { 0xbf3504efu, 0x00000000u, 0x3f3504f7u },
	    { 0x3f000002u, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652b0u, 0x3f000001u, 0x3e1652bcu } },
	{ { 0x00000000u, 0x3f800000u, 0x00000000u }, { 0xbf3504ffu, 0x00000000u, 0xbf3504e7u }, { 0xbf3504e7u, 0x00000000u, 0x3f3504ffu },
	    { 0x3f000002u, 0x3f7fdf41u, 0x3f000000u }, { 0x3e1652a0u, 0x3f000001u, 0x3e1652ccu } },
	// yz ++
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504e7u, 0xbf3504ffu }, { 0x00000000u, 0x3f3504ffu, 0x3f3504e7u },
	    { 0x3a02fc00u, 0x3f000000u, 0x3efffffcu }, { 0x3efffffdu, 0x3e16529cu, 0x3f5a6b4cu } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504efu, 0xbf3504f7u }, { 0x00000000u, 0x3f3504f7u, 0x3f3504efu },
	    { 0x3a02fc00u, 0x3f000000u, 0x3efffffcu }, { 0x3efffffdu, 0x3e1652acu, 0x3f5a6b50u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504f2u, 0xbf3504f5u }, { 0x00000000u, 0x3f3504f5u, 0x3f3504f2u },
	    { 0x3a02fc00u, 0x3f000000u, 0x3efffffcu }, { 0x3efffffdu, 0x3e1652b0u, 0x3f5a6b52u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f800000u, 0xbf800000u }, { 0x00000000u, 0x3f3504f3u, 0x3f3504f3u },
	    { 0x3f7fdf41u, 0x3efffffcu, 0x3f000000u }, { 0x3f000002u, 0x3f7fdf41u, 0x3a02f400u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504f5u, 0xbf3504f2u }, { 0x00000000u, 0x3f3504f2u, 0x3f3504f5u },
	    { 0x3f7fdf41u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3f5a6b53u, 0x3e1652b6u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504f7u, 0xbf3504efu }, { 0x00000000u, 0x3f3504efu, 0x3f3504f7u },
	    { 0x3f7fdf41u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3f5a6b54u, 0x3e1652bcu } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504ffu, 0xbf3504e7u }, { 0x00000000u, 0x3f3504e7u, 0x3f3504ffu },
	    { 0x3f7fdf41u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3f5a6b58u, 0x3e1652ccu } },
	// yz --
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504e7u, 0x3f3504ffu }, { 0x80000000u, 0xbf3504ffu, 0xbf3504e7u },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3efffffcu }, { 0x3efffffdu, 0x3f5a6b59u, 0x3e1652d0u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504efu, 0x3f3504f7u }, { 0x80000000u, 0xbf3504f7u, 0xbf3504efu },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3efffffcu }, { 0x3efffffdu, 0x3f5a6b55u, 0x3e1652c0u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504f2u, 0x3f3504f5u }, { 0x80000000u, 0xbf3504f5u, 0xbf3504f2u },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3efffffcu }, { 0x3efffffdu, 0x3f5a6b54u, 0x3e1652bau } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf800000u, 0x3f800000u }, { 0x80000000u, 0xbf3504f3u, 0xbf3504f3u },
	    { 0x3a02fc00u, 0x3efffffcu, 0x3f000000u }, { 0x3f000002u, 0x3a02fc00u, 0x3f7fdf43u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504f5u, 0x3f3504f2u }, { 0x80000000u, 0xbf3504f2u, 0xbf3504f5u },
	    { 0x3a02fc00u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3e1652b4u, 0x3f5a6b52u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504f7u, 0x3f3504efu }, { 0x80000000u, 0xbf3504efu, 0xbf3504f7u },
	    { 0x3a02fc00u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3e1652b0u, 0x3f5a6b51u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504ffu, 0x3f3504e7u }, { 0x80000000u, 0xbf3504e7u, 0xbf3504ffu },
	    { 0x3a02fc00u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3e1652a0u, 0x3f5a6b4du } },
	// yz +-
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504e7u, 0xbf3504ffu }, { 0x00000000u, 0x3f3504ffu, 0xbf3504e7u },
	    { 0x3a02fc00u, 0x3f000000u, 0x3efffffcu }, { 0x3f000001u, 0x3e16529cu, 0x3e1652d0u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504efu, 0xbf3504f7u }, { 0x00000000u, 0x3f3504f7u, 0xbf3504efu },
	    { 0x3a02fc00u, 0x3f000000u, 0x3efffffcu }, { 0x3f000001u, 0x3e1652acu, 0x3e1652c0u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504f2u, 0xbf3504f5u }, { 0x00000000u, 0x3f3504f5u, 0xbf3504f2u },
	    { 0x3a02fc00u, 0x3f000000u, 0x3efffffcu }, { 0x3f000001u, 0x3e1652b0u, 0x3e1652bau } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf800000u, 0xbf800000u }, { 0x00000000u, 0x3f3504f3u, 0xbf3504f3u },
	    { 0x3a02fc00u, 0x3efffffcu, 0x3f000000u }, { 0x3f000002u, 0x3a02fc00u, 0x3a02f400u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504f5u, 0xbf3504f2u }, { 0x00000000u, 0x3f3504f2u, 0xbf3504f5u },
	    { 0x3a02fc00u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3e1652b4u, 0x3e1652b6u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504f7u, 0xbf3504efu }, { 0x00000000u, 0x3f3504efu, 0xbf3504f7u },
	    { 0x3a02fc00u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3e1652b0u, 0x3e1652bcu } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0xbf3504ffu, 0xbf3504e7u }, { 0x00000000u, 0x3f3504e7u, 0xbf3504ffu },
	    { 0x3a02fc00u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3e1652a0u, 0x3e1652ccu } },
	// yz -+
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504e7u, 0x3f3504ffu }, { 0x00000000u, 0xbf3504ffu, 0x3f3504e7u },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3efffffcu }, { 0x3f000001u, 0x3f5a6b59u, 0x3f5a6b4cu } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504efu, 0x3f3504f7u }, { 0x00000000u, 0xbf3504f7u, 0x3f3504efu },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3efffffcu }, { 0x3f000001u, 0x3f5a6b55u, 0x3f5a6b50u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504f2u, 0x3f3504f5u }, { 0x00000000u, 0xbf3504f5u, 0x3f3504f2u },
	    { 0x3f7fdf41u, 0x3f000000u, 0x3efffffcu }, { 0x3f000001u, 0x3f5a6b54u, 0x3f5a6b52u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0xbf3504f3u, 0x3f3504f3u },
	    { 0x3f7fdf41u, 0x3efffffcu, 0x3f000000u }, { 0x3f000002u, 0x3f7fdf41u, 0x3f7fdf43u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504f5u, 0x3f3504f2u }, { 0x00000000u, 0xbf3504f2u, 0x3f3504f5u },
	    { 0x3f7fdf41u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3f5a6b53u, 0x3f5a6b52u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504f7u, 0x3f3504efu }, { 0x00000000u, 0xbf3504efu, 0x3f3504f7u },
	    { 0x3f7fdf41u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3f5a6b54u, 0x3f5a6b51u } },
	{ { 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f3504ffu, 0x3f3504e7u }, { 0x00000000u, 0xbf3504e7u, 0x3f3504ffu },
	    { 0x3f7fdf41u, 0x3efffffcu, 0x3f000000u }, { 0x3f000001u, 0x3f5a6b58u, 0x3f5a6b4du } },
};
// clang-format on

// A vertex of a Cylinder of radius one, x and y, and u and w of its map vert
struct SRingVertex
{
	uint32 XY[2];
	uint32 UW[2];
};

// clang-format off
const SRingVertex s_RingVertices[] = {
	// the ring at the bottom of the Cylinder of 18 sides
	{ { 0x3f800000u, 0x00000000u }, { 0x3f400000u, 0x3f800000u } },
	{ { 0x3f708fb2u, 0x3eaf1d44u }, { 0x3f4e38e4u, 0x3f800000u } },
	{ { 0x3f441b7du, 0x3f248dbbu }, { 0x3f5c71c7u, 0x3f800000u } },
	{ { 0x3effffffu, 0x3f5db3d8u }, { 0x3f6aaaabu, 0x3f800000u } },
	{ { 0x3e31d0cfu, 0x3f7c1c5du }, { 0x3f78e38eu, 0x3f800000u } },
	{ { 0xbe31d0dcu, 0x3f7c1c5cu }, { 0x3ce38e4au, 0x3f800000u } },
	{ { 0xbf000001u, 0x3f5db3d7u }, { 0x3daaaaadu, 0x3f800000u } },
	{ { 0xbf441b7du, 0x3f248dbbu }, { 0x3e0e38e4u, 0x3f800000u } },
	{ { 0xbf708fb2u, 0x3eaf1d46u }, { 0x3e471c71u, 0x3f800000u } },
	{ { 0xbf800000u, 0x34222169u }, { 0x3e7fffffu, 0x3f800000u } },
	{ { 0xbf708fb3u, 0xbeaf1d3du }, { 0x3e9c71c6u, 0x3f800000u } },
	{ { 0xbf441b80u, 0xbf248db7u }, { 0x3eb8e38du, 0x3f800000u } },
	{ { 0xbf000005u, 0xbf5db3d4u }, { 0x3ed55554u, 0x3f7fffffu } },
	{ { 0xbe31d0f0u, 0xbf7c1c5bu }, { 0x3ef1c71au, 0x3f800000u } },
	{ { 0x3e31d0b3u, 0xbf7c1c5eu }, { 0x3f071c71u, 0x3f800000u } },
	{ { 0x3effffefu, 0xbf5db3dcu }, { 0x3f155554u, 0x3f800000u } },
	{ { 0x3f441b76u, 0xbf248dc3u }, { 0x3f238e37u, 0x3f7fffffu } },
	{ { 0x3f708faeu, 0xbeaf1d5au }, { 0x3f31c71au, 0x3f800000u } },
	// the ring at the bottom of the Cylinder of 7 sides
	{ { 0x3f800000u, 0x00000000u }, { 0x3f400000u, 0x3f800000u } },
	{ { 0x3f1f9d07u, 0x3f48261cu }, { 0x3f649249u, 0x3f800000u } },
	{ { 0xbe63dc88u, 0x3f7994e0u }, { 0x3d124928u, 0x3f800000u } },
	{ { 0xbf66a5e6u, 0x3ede25feu }, { 0x3e36db70u, 0x3f7fffffu } },
	{ { 0xbf66a5e5u, 0xbede2603u }, { 0x3ea49249u, 0x3f800000u } },
	{ { 0xbe63dc8cu, 0xbf7994e0u }, { 0x3eedb6dbu, 0x3f800000u } },
	{ { 0x3f1f9d05u, 0xbf48261eu }, { 0x3f1b6db7u, 0x3f800001u } },
};
// clang-format on

// The channel 1 of a mesh of separate triangles, mapped
UVWMAP::SMeshView::SChannel mapped(const UVWMAP::SProjection &projection, std::vector<MAXMATH::Point3M> &verts)
{
	std::vector<sint32> faceVerts(verts.size());
	for (size_t i = 0; i < faceVerts.size(); ++i)
		faceVerts[i] = (sint32)i;
	std::map<int, UVWMAP::SMeshView::SChannel> maps;
	UVWMAP::SMeshView mesh;
	mesh.Verts = &verts;
	mesh.FaceVerts = &faceVerts;
	mesh.FaceFlags = NULL;
	mesh.FaceSel = NULL;
	mesh.Maps = &maps;
	EXPECT_EQ(0u, UVWMAP::projectMap(projection, mesh, 1));
	return maps[1];
}

} /* anonymous namespace */

// The side a box mapping gives each face, and every coordinate of its map verts: the default gizmo, whose rotation the
// files hold as (-0, -0, -1, -7.54979013e-8), and the size the program fitted it to (the mesh's box in the space of the
// gizmo and a thousandth more: 2.002 along z, two float steps more along x and y, which the turn of the gizmo leaves)
TEST(CUTMaxUvwMap, ABoxMappingGivesAFaceOf45DegreesTheSideTheProgramGivesIt)
{
	const MAXMATH::QuatM turn = { -0.f, -0.f, -1.f, -7.54979013e-08f };
	const float size = fromBits(0x400020c7u), height = fromBits(0x400020c5u);
	UVWMAP::SProjection projection;
	projection.Type = UVWMAP::MAP_BOX;
	projection.ObjectToMap = UVWMAP::objectToMap(UVWMAP::MAP_BOX, size, size, height, 2, true, MAXMATH::quatToMatrix3(turn), MAXMATH::Matrix3M::identity());
	const size_t count = sizeof(s_BoxFaces) / sizeof(s_BoxFaces[0]);
	std::vector<MAXMATH::Point3M> verts;
	const uint32 origin[3] = { 0, 0, 0 };
	for (size_t f = 0; f < count; ++f)
	{
		verts.push_back(point(origin));
		verts.push_back(point(s_BoxFaces[f].V1));
		verts.push_back(point(s_BoxFaces[f].V2));
	}
	const UVWMAP::SMeshView::SChannel channel = mapped(projection, verts);
	ASSERT_EQ(count * 3, channel.UVs.size());
	ASSERT_EQ(count * 3, channel.FaceUVs.size());
	const uint32 middle[3] = { 0x3f000000u, 0x3f000000u, 0x3f000000u };
	for (size_t f = 0; f < count; ++f)
	{
		const uint32 *expected[3] = { middle, s_BoxFaces[f].T1, s_BoxFaces[f].T2 };
		for (size_t c = 0; c < 3; ++c)
		{
			ASSERT_EQ((sint32)(f * 3 + c), channel.FaceUVs[f * 3 + c]) << "face " << f;
			const NLMISC::CVector &t = channel.UVs[f * 3 + c];
			EXPECT_EQ(expected[c][0], toBits(t.x)) << "face " << f << " corner " << c << " u";
			EXPECT_EQ(expected[c][1], toBits(t.y)) << "face " << f << " corner " << c << " v";
			EXPECT_EQ(expected[c][2], toBits(t.z)) << "face " << f << " corner " << c << " w";
		}
	}
}

TEST(CUTMaxUvwMap, TheNormalOfAFaceIsTheProgramsToTheBit)
{
	const uint32 origin[3] = { 0, 0, 0 };
	for (size_t f = 0; f < sizeof(s_BoxFaces) / sizeof(s_BoxFaces[0]); ++f)
	{
		const MAXMATH::Point3M n = MAXMATH::faceNormal(point(origin), point(s_BoxFaces[f].V1), point(s_BoxFaces[f].V2));
		// (the program printed the zeros of some of them with the other sign)
		EXPECT_EQ(fromBits(s_BoxFaces[f].Normal[0]), n.x) << "face " << f;
		EXPECT_EQ(fromBits(s_BoxFaces[f].Normal[1]), n.y) << "face " << f;
		EXPECT_EQ(fromBits(s_BoxFaces[f].Normal[2]), n.z) << "face " << f;
	}
}

// The coordinates around the axis of a cylindrical mapping turned by a quarter, at the vertices of the two Cylinders whose
// mapping coordinates the program printed
TEST(CUTMaxUvwMap, ACylindricalMappingTakesTheAngleOnTheUnitCircle)
{
	UVWMAP::SProjection projection;
	projection.Type = UVWMAP::MAP_CYLINDRICAL;
	projection.ObjectToMap = MAXMATH::rotateAxisM3(MAXMATH::Matrix3M::identity(), 2, (double)((float)NLMISC::Pi * 0.5f));
	for (size_t i = 0; i < sizeof(s_RingVertices) / sizeof(s_RingVertices[0]); ++i)
	{
		const MAXMATH::Point3M p = { fromBits(s_RingVertices[i].XY[0]), fromBits(s_RingVertices[i].XY[1]), 0.f };
		std::vector<MAXMATH::Point3M> verts(3, p);
		const UVWMAP::SMeshView::SChannel channel = mapped(projection, verts);
		ASSERT_EQ(3u, channel.UVs.size());
		EXPECT_EQ(s_RingVertices[i].UW[0], toBits(channel.UVs[0].x)) << "vertex " << i << " u " << channel.UVs[0].x;
		EXPECT_EQ(s_RingVertices[i].UW[1], toBits(channel.UVs[0].z)) << "vertex " << i << " w " << channel.UVs[0].z;
	}
}

/* end of file */
