/**
 * \file ut_max_primitive_mesh.test.cpp
 * \brief The meshes of the parametric primitives as the modelling program makes them (PRIMMESH::buildParametricMesh), to
 * the bit, each float as its 32 bits: vertices, faces with their hidden edges, material ids and smoothing groups, and the
 * map verts and map faces of the generated mapping, of two Cylinders, a Sphere, two Boxes and two Planes. The values as
 * constants; no file is read. Always run.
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
#include <nel/misc/vector.h>

#include <cstring>
#include <map>
#include <vector>

#include "../3d/pipeline_max_export_common/old_param_block.h"
#include "../3d/pipeline_max_export_common/parametric_mesh.h"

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

// A face as the program printed it, counted from 0: its vertices, its hidden edges (1: V0-V1, 2: V1-V2, 4: V2-V0), its
// material id and its smoothing groups
struct SFace
{
	uint32 V[3];
	uint32 HiddenEdges;
	uint32 MatId;
	uint32 SmGroup;
};

// clang-format off
// A Cylinder of radius 1 and height 2, 18 sides, generated mapping on: 38 vertices, 72 faces, 43 map vertices
const uint32 s_Cylinder18Verts[][3] = {
	{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0x00000000u },
	{ 0x3f708fb2u, 0x3eaf1d44u, 0x00000000u }, { 0x3f441b7du, 0x3f248dbbu, 0x00000000u },
	{ 0x3effffffu, 0x3f5db3d8u, 0x00000000u }, { 0x3e31d0cfu, 0x3f7c1c5du, 0x00000000u },
	{ 0xbe31d0dcu, 0x3f7c1c5cu, 0x00000000u }, { 0xbf000001u, 0x3f5db3d7u, 0x00000000u },
	{ 0xbf441b7du, 0x3f248dbbu, 0x00000000u }, { 0xbf708fb2u, 0x3eaf1d46u, 0x00000000u },
	{ 0xbf800000u, 0x34222169u, 0x00000000u }, { 0xbf708fb3u, 0xbeaf1d3du, 0x00000000u },
	{ 0xbf441b80u, 0xbf248db7u, 0x00000000u }, { 0xbf000005u, 0xbf5db3d4u, 0x00000000u },
	{ 0xbe31d0f0u, 0xbf7c1c5bu, 0x00000000u }, { 0x3e31d0b3u, 0xbf7c1c5eu, 0x00000000u },
	{ 0x3effffefu, 0xbf5db3dcu, 0x00000000u }, { 0x3f441b76u, 0xbf248dc3u, 0x00000000u },
	{ 0x3f708faeu, 0xbeaf1d5au, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0x40000000u },
	{ 0x3f708fb2u, 0x3eaf1d44u, 0x40000000u }, { 0x3f441b7du, 0x3f248dbbu, 0x40000000u },
	{ 0x3effffffu, 0x3f5db3d8u, 0x40000000u }, { 0x3e31d0cfu, 0x3f7c1c5du, 0x40000000u },
	{ 0xbe31d0dcu, 0x3f7c1c5cu, 0x40000000u }, { 0xbf000001u, 0x3f5db3d7u, 0x40000000u },
	{ 0xbf441b7du, 0x3f248dbbu, 0x40000000u }, { 0xbf708fb2u, 0x3eaf1d46u, 0x40000000u },
	{ 0xbf800000u, 0x34222169u, 0x40000000u }, { 0xbf708fb3u, 0xbeaf1d3du, 0x40000000u },
	{ 0xbf441b80u, 0xbf248db7u, 0x40000000u }, { 0xbf000005u, 0xbf5db3d4u, 0x40000000u },
	{ 0xbe31d0f0u, 0xbf7c1c5bu, 0x40000000u }, { 0x3e31d0b3u, 0xbf7c1c5eu, 0x40000000u },
	{ 0x3effffefu, 0xbf5db3dcu, 0x40000000u }, { 0x3f441b76u, 0xbf248dc3u, 0x40000000u },
	{ 0x3f708faeu, 0xbeaf1d5au, 0x40000000u }, { 0x00000000u, 0x00000000u, 0x40000000u },
};
const SFace s_Cylinder18Faces[] = {
	{ { 0, 2, 1 }, 5, 1, 0x01 }, { { 0, 3, 2 }, 5, 1, 0x01 }, { { 0, 4, 3 }, 5, 1, 0x01 }, { { 0, 5, 4 }, 5, 1, 0x01 },
	{ { 0, 6, 5 }, 5, 1, 0x01 }, { { 0, 7, 6 }, 5, 1, 0x01 }, { { 0, 8, 7 }, 5, 1, 0x01 }, { { 0, 9, 8 }, 5, 1, 0x01 },
	{ { 0, 10, 9 }, 5, 1, 0x01 }, { { 0, 11, 10 }, 5, 1, 0x01 }, { { 0, 12, 11 }, 5, 1, 0x01 }, { { 0, 13, 12 }, 5, 1, 0x01 },
	{ { 0, 14, 13 }, 5, 1, 0x01 }, { { 0, 15, 14 }, 5, 1, 0x01 }, { { 0, 16, 15 }, 5, 1, 0x01 }, { { 0, 17, 16 }, 5, 1, 0x01 },
	{ { 0, 18, 17 }, 5, 1, 0x01 }, { { 0, 1, 18 }, 5, 1, 0x01 }, { { 1, 20, 19 }, 1, 2, 0x08 }, { { 1, 2, 20 }, 4, 2, 0x08 },
	{ { 2, 21, 20 }, 1, 2, 0x08 }, { { 2, 3, 21 }, 4, 2, 0x08 }, { { 3, 22, 21 }, 1, 2, 0x08 }, { { 3, 4, 22 }, 4, 2, 0x08 },
	{ { 4, 23, 22 }, 1, 2, 0x08 }, { { 4, 5, 23 }, 4, 2, 0x08 }, { { 5, 24, 23 }, 1, 2, 0x08 }, { { 5, 6, 24 }, 4, 2, 0x08 },
	{ { 6, 25, 24 }, 1, 2, 0x08 }, { { 6, 7, 25 }, 4, 2, 0x08 }, { { 7, 26, 25 }, 1, 2, 0x08 }, { { 7, 8, 26 }, 4, 2, 0x08 },
	{ { 8, 27, 26 }, 1, 2, 0x08 }, { { 8, 9, 27 }, 4, 2, 0x08 }, { { 9, 28, 27 }, 1, 2, 0x08 }, { { 9, 10, 28 }, 4, 2, 0x08 },
	{ { 10, 29, 28 }, 1, 2, 0x08 }, { { 10, 11, 29 }, 4, 2, 0x08 }, { { 11, 30, 29 }, 1, 2, 0x08 },
	{ { 11, 12, 30 }, 4, 2, 0x08 }, { { 12, 31, 30 }, 1, 2, 0x08 }, { { 12, 13, 31 }, 4, 2, 0x08 },
	{ { 13, 32, 31 }, 1, 2, 0x08 }, { { 13, 14, 32 }, 4, 2, 0x08 }, { { 14, 33, 32 }, 1, 2, 0x08 },
	{ { 14, 15, 33 }, 4, 2, 0x08 }, { { 15, 34, 33 }, 1, 2, 0x08 }, { { 15, 16, 34 }, 4, 2, 0x08 },
	{ { 16, 35, 34 }, 1, 2, 0x08 }, { { 16, 17, 35 }, 4, 2, 0x08 }, { { 17, 36, 35 }, 1, 2, 0x08 },
	{ { 17, 18, 36 }, 4, 2, 0x08 }, { { 18, 19, 36 }, 1, 2, 0x08 }, { { 18, 1, 19 }, 4, 2, 0x08 },
	{ { 37, 19, 20 }, 5, 0, 0x01 }, { { 37, 20, 21 }, 5, 0, 0x01 }, { { 37, 21, 22 }, 5, 0, 0x01 },
	{ { 37, 22, 23 }, 5, 0, 0x01 }, { { 37, 23, 24 }, 5, 0, 0x01 }, { { 37, 24, 25 }, 5, 0, 0x01 },
	{ { 37, 25, 26 }, 5, 0, 0x01 }, { { 37, 26, 27 }, 5, 0, 0x01 }, { { 37, 27, 28 }, 5, 0, 0x01 },
	{ { 37, 28, 29 }, 5, 0, 0x01 }, { { 37, 29, 30 }, 5, 0, 0x01 }, { { 37, 30, 31 }, 5, 0, 0x01 },
	{ { 37, 31, 32 }, 5, 0, 0x01 }, { { 37, 32, 33 }, 5, 0, 0x01 }, { { 37, 33, 34 }, 5, 0, 0x01 },
	{ { 37, 34, 35 }, 5, 0, 0x01 }, { { 37, 35, 36 }, 5, 0, 0x01 }, { { 37, 36, 19 }, 5, 0, 0x01 },
};
const uint32 s_Cylinder18MapVerts[][3] = {
	{ 0x3f000000u, 0x00000000u, 0x00000000u }, { 0x3f400000u, 0x00000000u, 0x3f800000u },
	{ 0x3f4e38e4u, 0x00000000u, 0x3f800000u }, { 0x3f5c71c7u, 0x00000000u, 0x3f800000u },
	{ 0x3f6aaaabu, 0x00000000u, 0x3f800000u }, { 0x3f78e38eu, 0x00000000u, 0x3f800000u },
	{ 0x3ce38e4au, 0x00000000u, 0x3f800000u }, { 0x3daaaaadu, 0x00000000u, 0x3f800000u },
	{ 0x3e0e38e4u, 0x00000000u, 0x3f800000u }, { 0x3e471c71u, 0x00000000u, 0x3f800000u },
	{ 0x3e7fffffu, 0x00000000u, 0x3f800000u }, { 0x3e9c71c6u, 0x00000000u, 0x3f800000u },
	{ 0x3eb8e38du, 0x00000000u, 0x3f800000u }, { 0x3ed55554u, 0x00000000u, 0x3f7fffffu },
	{ 0x3ef1c71au, 0x00000000u, 0x3f800000u }, { 0x3f071c71u, 0x00000000u, 0x3f800000u },
	{ 0x3f155554u, 0x00000000u, 0x3f800000u }, { 0x3f238e37u, 0x00000000u, 0x3f7fffffu },
	{ 0x3f31c71au, 0x00000000u, 0x3f800000u }, { 0x3f400000u, 0x3f800000u, 0x3f800000u },
	{ 0x3f4e38e4u, 0x3f800000u, 0x3f800000u }, { 0x3f5c71c7u, 0x3f800000u, 0x3f800000u },
	{ 0x3f6aaaabu, 0x3f800000u, 0x3f800000u }, { 0x3f78e38eu, 0x3f800000u, 0x3f800000u },
	{ 0x3ce38e4au, 0x3f800000u, 0x3f800000u }, { 0x3daaaaadu, 0x3f800000u, 0x3f800000u },
	{ 0x3e0e38e4u, 0x3f800000u, 0x3f800000u }, { 0x3e471c71u, 0x3f800000u, 0x3f800000u },
	{ 0x3e7fffffu, 0x3f800000u, 0x3f800000u }, { 0x3e9c71c6u, 0x3f800000u, 0x3f800000u },
	{ 0x3eb8e38du, 0x3f800000u, 0x3f800000u }, { 0x3ed55554u, 0x3f800000u, 0x3f7fffffu },
	{ 0x3ef1c71au, 0x3f800000u, 0x3f800000u }, { 0x3f071c71u, 0x3f800000u, 0x3f800000u },
	{ 0x3f155554u, 0x3f800000u, 0x3f800000u }, { 0x3f238e37u, 0x3f800000u, 0x3f7fffffu },
	{ 0x3f31c71au, 0x3f800000u, 0x3f800000u }, { 0x3f000000u, 0x3f800000u, 0x00000000u },
	{ 0xbce38e40u, 0x00000000u, 0x3f800000u }, { 0xbce38e40u, 0x00000000u, 0x3f800000u },
	{ 0xbce38e40u, 0x3f800000u, 0x3f800000u }, { 0xbce38e40u, 0x00000000u, 0x3f800000u },
	{ 0xbce38e40u, 0x3f800000u, 0x3f800000u },
};
const uint32 s_Cylinder18MapFaces[][3] = {
	{ 0, 2, 1 }, { 0, 3, 2 }, { 0, 4, 3 }, { 0, 5, 4 }, { 0, 6, 38 }, { 0, 7, 6 }, { 0, 8, 7 }, { 0, 9, 8 }, { 0, 10, 9 },
	{ 0, 11, 10 }, { 0, 12, 11 }, { 0, 13, 12 }, { 0, 14, 13 }, { 0, 15, 14 }, { 0, 16, 15 }, { 0, 17, 16 }, { 0, 18, 17 },
	{ 0, 1, 18 }, { 1, 20, 19 }, { 1, 2, 20 }, { 2, 21, 20 }, { 2, 3, 21 }, { 3, 22, 21 }, { 3, 4, 22 }, { 4, 23, 22 },
	{ 4, 5, 23 }, { 39, 24, 40 }, { 41, 6, 24 }, { 6, 25, 24 }, { 6, 7, 25 }, { 7, 26, 25 }, { 7, 8, 26 }, { 8, 27, 26 },
	{ 8, 9, 27 }, { 9, 28, 27 }, { 9, 10, 28 }, { 10, 29, 28 }, { 10, 11, 29 }, { 11, 30, 29 }, { 11, 12, 30 }, { 12, 31, 30 },
	{ 12, 13, 31 }, { 13, 32, 31 }, { 13, 14, 32 }, { 14, 33, 32 }, { 14, 15, 33 }, { 15, 34, 33 }, { 15, 16, 34 },
	{ 16, 35, 34 }, { 16, 17, 35 }, { 17, 36, 35 }, { 17, 18, 36 }, { 18, 19, 36 }, { 18, 1, 19 }, { 37, 19, 20 },
	{ 37, 20, 21 }, { 37, 21, 22 }, { 37, 22, 23 }, { 37, 42, 24 }, { 37, 24, 25 }, { 37, 25, 26 }, { 37, 26, 27 },
	{ 37, 27, 28 }, { 37, 28, 29 }, { 37, 29, 30 }, { 37, 30, 31 }, { 37, 31, 32 }, { 37, 32, 33 }, { 37, 33, 34 },
	{ 37, 34, 35 }, { 37, 35, 36 }, { 37, 36, 19 },
};

// The same of 7 sides: 16 vertices, 28 faces, 21 map vertices
const uint32 s_Cylinder7Verts[][3] = {
	{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0x00000000u },
	{ 0x3f1f9d07u, 0x3f48261cu, 0x00000000u }, { 0xbe63dc88u, 0x3f7994e0u, 0x00000000u },
	{ 0xbf66a5e6u, 0x3ede25feu, 0x00000000u }, { 0xbf66a5e5u, 0xbede2603u, 0x00000000u },
	{ 0xbe63dc8cu, 0xbf7994e0u, 0x00000000u }, { 0x3f1f9d05u, 0xbf48261eu, 0x00000000u },
	{ 0x3f800000u, 0x00000000u, 0x40000000u }, { 0x3f1f9d07u, 0x3f48261cu, 0x40000000u },
	{ 0xbe63dc88u, 0x3f7994e0u, 0x40000000u }, { 0xbf66a5e6u, 0x3ede25feu, 0x40000000u },
	{ 0xbf66a5e5u, 0xbede2603u, 0x40000000u }, { 0xbe63dc8cu, 0xbf7994e0u, 0x40000000u },
	{ 0x3f1f9d05u, 0xbf48261eu, 0x40000000u }, { 0x00000000u, 0x00000000u, 0x40000000u },
};
const SFace s_Cylinder7Faces[] = {
	{ { 0, 2, 1 }, 5, 1, 0x01 }, { { 0, 3, 2 }, 5, 1, 0x01 }, { { 0, 4, 3 }, 5, 1, 0x01 }, { { 0, 5, 4 }, 5, 1, 0x01 },
	{ { 0, 6, 5 }, 5, 1, 0x01 }, { { 0, 7, 6 }, 5, 1, 0x01 }, { { 0, 1, 7 }, 5, 1, 0x01 }, { { 1, 9, 8 }, 1, 2, 0x08 },
	{ { 1, 2, 9 }, 4, 2, 0x08 }, { { 2, 10, 9 }, 1, 2, 0x08 }, { { 2, 3, 10 }, 4, 2, 0x08 }, { { 3, 11, 10 }, 1, 2, 0x08 },
	{ { 3, 4, 11 }, 4, 2, 0x08 }, { { 4, 12, 11 }, 1, 2, 0x08 }, { { 4, 5, 12 }, 4, 2, 0x08 }, { { 5, 13, 12 }, 1, 2, 0x08 },
	{ { 5, 6, 13 }, 4, 2, 0x08 }, { { 6, 14, 13 }, 1, 2, 0x08 }, { { 6, 7, 14 }, 4, 2, 0x08 }, { { 7, 8, 14 }, 1, 2, 0x08 },
	{ { 7, 1, 8 }, 4, 2, 0x08 }, { { 15, 8, 9 }, 5, 0, 0x01 }, { { 15, 9, 10 }, 5, 0, 0x01 }, { { 15, 10, 11 }, 5, 0, 0x01 },
	{ { 15, 11, 12 }, 5, 0, 0x01 }, { { 15, 12, 13 }, 5, 0, 0x01 }, { { 15, 13, 14 }, 5, 0, 0x01 },
	{ { 15, 14, 8 }, 5, 0, 0x01 },
};
const uint32 s_Cylinder7MapVerts[][3] = {
	{ 0x3f000000u, 0x00000000u, 0x00000000u }, { 0x3f400000u, 0x00000000u, 0x3f800000u },
	{ 0x3f649249u, 0x00000000u, 0x3f800000u }, { 0x3d124928u, 0x00000000u, 0x3f800000u },
	{ 0x3e36db70u, 0x00000000u, 0x3f7fffffu }, { 0x3ea49249u, 0x00000000u, 0x3f800000u },
	{ 0x3eedb6dbu, 0x00000000u, 0x3f800000u }, { 0x3f1b6db7u, 0x00000000u, 0x3f800001u },
	{ 0x3f400000u, 0x3f800000u, 0x3f800000u }, { 0x3f649249u, 0x3f800000u, 0x3f800000u },
	{ 0x3d124928u, 0x3f800000u, 0x3f800000u }, { 0x3e36db70u, 0x3f800000u, 0x3f7fffffu },
	{ 0x3ea49249u, 0x3f800000u, 0x3f800000u }, { 0x3eedb6dbu, 0x3f800000u, 0x3f800000u },
	{ 0x3f1b6db7u, 0x3f800000u, 0x3f800001u }, { 0x3f000000u, 0x3f800000u, 0x00000000u },
	{ 0xbddb6db8u, 0x00000000u, 0x3f800000u }, { 0xbddb6db8u, 0x00000000u, 0x3f800000u },
	{ 0xbddb6db8u, 0x3f800000u, 0x3f800000u }, { 0xbddb6db8u, 0x00000000u, 0x3f800000u },
	{ 0xbddb6db8u, 0x3f800000u, 0x3f800000u },
};
const uint32 s_Cylinder7MapFaces[][3] = {
	{ 0, 2, 1 }, { 0, 3, 16 }, { 0, 4, 3 }, { 0, 5, 4 }, { 0, 6, 5 }, { 0, 7, 6 }, { 0, 1, 7 }, { 1, 9, 8 }, { 1, 2, 9 },
	{ 17, 10, 18 }, { 19, 3, 10 }, { 3, 11, 10 }, { 3, 4, 11 }, { 4, 12, 11 }, { 4, 5, 12 }, { 5, 13, 12 }, { 5, 6, 13 },
	{ 6, 14, 13 }, { 6, 7, 14 }, { 7, 8, 14 }, { 7, 1, 8 }, { 15, 8, 9 }, { 15, 20, 10 }, { 15, 10, 11 }, { 15, 11, 12 },
	{ 15, 12, 13 }, { 15, 13, 14 }, { 15, 14, 8 },
};

// A Sphere of radius 1.5, 16 segments: 114 vertices, 224 faces, no map channel
const uint32 s_Sphere16Verts[][3] = {
	{ 0x00000000u, 0x00000000u, 0x3fc00000u }, { 0xb2d788a8u, 0x3f12f350u, 0x3fb16287u },
	{ 0xbe60f12au, 0x3f07c3b6u, 0x3fb16287u }, { 0xbecfd1beu, 0x3ecfd1beu, 0x3fb16287u },
	{ 0xbf07c3b6u, 0x3e60f129u, 0x3fb16287u }, { 0xbf12f350u, 0x33ba224cu, 0x3fb16287u },
	{ 0xbf07c3b7u, 0xbe60f11fu, 0x3fb16287u }, { 0xbecfd1c2u, 0xbecfd1bau, 0x3fb16287u },
	{ 0xbe60f12cu, 0xbf07c3b6u, 0x3fb16287u }, { 0x31eb32dau, 0xbf12f350u, 0x3fb16287u },
	{ 0x3e60f12du, 0xbf07c3b6u, 0x3fb16287u }, { 0x3ecfd1c3u, 0xbecfd1bau, 0x3fb16287u },
	{ 0x3f07c3b8u, 0xbe60f115u, 0x3fb16287u }, { 0x3f12f350u, 0x34c8d57au, 0x3fb16287u },
	{ 0x3f07c3b4u, 0x3e60f144u, 0x3fb16287u }, { 0x3ecfd1b1u, 0x3ecfd1cbu, 0x3fb16287u },
	{ 0x3e60f0ffu, 0x3f07c3bbu, 0x3fb16287u }, { 0xb3472095u, 0x3f87c3b7u, 0x3f87c3b6u },
	{ 0xbecfd1c1u, 0x3f7adc2fu, 0x3f87c3b6u }, { 0xbf400000u, 0x3f400000u, 0x3f87c3b6u },
	{ 0xbf7adc2fu, 0x3ecfd1c0u, 0x3f87c3b6u }, { 0xbf87c3b7u, 0x342bf723u, 0x3f87c3b6u },
	{ 0xbf7adc31u, 0xbecfd1b7u, 0x3f87c3b6u }, { 0xbf400004u, 0xbf3ffffcu, 0x3f87c3b6u },
	{ 0xbecfd1c3u, 0xbf7adc2eu, 0x3f87c3b6u }, { 0x32594b93u, 0xbf87c3b7u, 0x3f87c3b6u },
	{ 0x3ecfd1c4u, 0xbf7adc2eu, 0x3f87c3b6u }, { 0x3f400004u, 0xbf3ffffcu, 0x3f87c3b6u },
	{ 0x3f7adc33u, 0xbecfd1aeu, 0x3f87c3b6u }, { 0x3f87c3b7u, 0x35398bdcu, 0x3f87c3b6u },
	{ 0x3f7adc2au, 0x3ecfd1d9u, 0x3f87c3b6u }, { 0x3f3ffff4u, 0x3f40000du, 0x3f87c3b6u },
	{ 0x3ecfd199u, 0x3f7adc37u, 0x3f87c3b6u }, { 0xb382160eu, 0x3fb16287u, 0x3f12f350u },
	{ 0xbf07c3b8u, 0x3fa3e1dbu, 0x3f12f350u }, { 0xbf7adc2fu, 0x3f7adc2fu, 0x3f12f350u },
	{ 0xbfa3e1dbu, 0x3f07c3b8u, 0x3f12f350u }, { 0xbfb16287u, 0x3460aeffu, 0x3f12f350u },
	{ 0xbfa3e1dcu, 0xbf07c3b1u, 0x3f12f350u }, { 0xbf7adc34u, 0xbf7adc2au, 0x3f12f350u },
	{ 0xbf07c3bau, 0xbfa3e1dbu, 0x3f12f350u }, { 0x328df477u, 0xbfb16287u, 0x3f12f350u },
	{ 0x3f07c3bau, 0xbfa3e1dau, 0x3f12f350u }, { 0x3f7adc34u, 0xbf7adc29u, 0x3f12f350u },
	{ 0x3fa3e1ddu, 0xbf07c3acu, 0x3f12f350u }, { 0x3fb16287u, 0x35726d8eu, 0x3f12f350u },
	{ 0x3fa3e1d8u, 0x3f07c3c8u, 0x3f12f350u }, { 0x3f7adc1fu, 0x3f7adc3fu, 0x3f12f350u },
	{ 0x3f07c39eu, 0x3fa3e1e0u, 0x3f12f350u }, { 0xb38ccde3u, 0x3fc00000u, 0xb38ccde3u },
	{ 0xbf12f352u, 0x3fb16286u, 0xb38ccde3u }, { 0xbf87c3b6u, 0x3f87c3b6u, 0xb38ccde3u },
	{ 0xbfb16287u, 0x3f12f352u, 0xb38ccde3u }, { 0xbfc00000u, 0x3473321du, 0xb38ccde3u },
	{ 0xbfb16288u, 0xbf12f34bu, 0xb38ccde3u }, { 0xbf87c3b9u, 0xbf87c3b4u, 0xb38ccde3u },
	{ 0xbf12f353u, 0xbfb16286u, 0xb38ccde3u }, { 0x3299a6a2u, 0xbfc00000u, 0xb38ccde3u },
	{ 0x3f12f354u, 0xbfb16286u, 0xb38ccde3u }, { 0x3f87c3b9u, 0xbf87c3b3u, 0xb38ccde3u },
	{ 0x3fb16289u, 0xbf12f344u, 0xb38ccde3u }, { 0x3fc00000u, 0x35833379u, 0xb38ccde3u },
	{ 0x3fb16283u, 0x3f12f363u, 0xb38ccde3u }, { 0x3f87c3aeu, 0x3f87c3bfu, 0xb38ccde3u },
	{ 0x3f12f336u, 0x3fb1628cu, 0xb38ccde3u }, { 0xb382160eu, 0x3fb16286u, 0xbf12f352u },
	{ 0xbf07c3b8u, 0x3fa3e1dau, 0xbf12f352u }, { 0xbf7adc2eu, 0x3f7adc2eu, 0xbf12f352u },
	{ 0xbfa3e1dbu, 0x3f07c3b8u, 0xbf12f352u }, { 0xbfb16286u, 0x3460aeffu, 0xbf12f352u },
	{ 0xbfa3e1dcu, 0xbf07c3b1u, 0xbf12f352u }, { 0xbf7adc33u, 0xbf7adc29u, 0xbf12f352u },
	{ 0xbf07c3b9u, 0xbfa3e1dau, 0xbf12f352u }, { 0x328df476u, 0xbfb16286u, 0xbf12f352u },
	{ 0x3f07c3bau, 0xbfa3e1dau, 0xbf12f352u }, { 0x3f7adc34u, 0xbf7adc29u, 0xbf12f352u },
	{ 0x3fa3e1ddu, 0xbf07c3acu, 0xbf12f352u }, { 0x3fb16286u, 0x35726d8eu, 0xbf12f352u },
	{ 0x3fa3e1d7u, 0x3f07c3c8u, 0xbf12f352u }, { 0x3f7adc1eu, 0x3f7adc3eu, 0xbf12f352u },
	{ 0x3f07c39eu, 0x3fa3e1e0u, 0xbf12f352u }, { 0xb3472095u, 0x3f87c3b6u, 0xbf87c3b6u },
	{ 0xbecfd1c1u, 0x3f7adc2eu, 0xbf87c3b6u }, { 0xbf400000u, 0x3f400000u, 0xbf87c3b6u },
	{ 0xbf7adc2eu, 0x3ecfd1c0u, 0xbf87c3b6u }, { 0xbf87c3b6u, 0x342bf722u, 0xbf87c3b6u },
	{ 0xbf7adc30u, 0xbecfd1b6u, 0xbf87c3b6u }, { 0xbf400004u, 0xbf3ffffcu, 0xbf87c3b6u },
	{ 0xbecfd1c3u, 0xbf7adc2eu, 0xbf87c3b6u }, { 0x32594b93u, 0xbf87c3b6u, 0xbf87c3b6u },
	{ 0x3ecfd1c3u, 0xbf7adc2eu, 0xbf87c3b6u }, { 0x3f400004u, 0xbf3ffffcu, 0xbf87c3b6u },
	{ 0x3f7adc32u, 0xbecfd1aeu, 0xbf87c3b6u }, { 0x3f87c3b6u, 0x35398bdcu, 0xbf87c3b6u },
	{ 0x3f7adc29u, 0x3ecfd1d8u, 0xbf87c3b6u }, { 0x3f3ffff4u, 0x3f40000cu, 0xbf87c3b6u },
	{ 0x3ecfd199u, 0x3f7adc36u, 0xbf87c3b6u }, { 0xb2d788aau, 0x3f12f352u, 0xbfb16287u },
	{ 0xbe60f12cu, 0x3f07c3b8u, 0xbfb16287u }, { 0xbecfd1c0u, 0x3ecfd1c0u, 0xbfb16287u },
	{ 0xbf07c3b8u, 0x3e60f12cu, 0xbfb16287u }, { 0xbf12f352u, 0x33ba224eu, 0xbfb16287u },
	{ 0xbf07c3b9u, 0xbe60f121u, 0xbfb16287u }, { 0xbecfd1c4u, 0xbecfd1bcu, 0xbfb16287u },
	{ 0xbe60f12eu, 0xbf07c3b7u, 0xbfb16287u }, { 0x31eb32ddu, 0xbf12f352u, 0xbfb16287u },
	{ 0x3e60f12fu, 0xbf07c3b7u, 0xbfb16287u }, { 0x3ecfd1c5u, 0xbecfd1bcu, 0xbfb16287u },
	{ 0x3f07c3bau, 0xbe60f117u, 0xbfb16287u }, { 0x3f12f352u, 0x34c8d57cu, 0xbfb16287u },
	{ 0x3f07c3b5u, 0x3e60f146u, 0xbfb16287u }, { 0x3ecfd1b3u, 0x3ecfd1cdu, 0xbfb16287u },
	{ 0x3e60f101u, 0x3f07c3bcu, 0xbfb16287u }, { 0x00000000u, 0x00000000u, 0xbfc00000u },
};
const SFace s_Sphere16Faces[] = {
	{ { 0, 1, 2 }, 0, 1, 0x01 }, { { 0, 2, 3 }, 0, 1, 0x01 }, { { 0, 3, 4 }, 0, 1, 0x01 }, { { 0, 4, 5 }, 0, 1, 0x01 },
	{ { 0, 5, 6 }, 0, 1, 0x01 }, { { 0, 6, 7 }, 0, 1, 0x01 }, { { 0, 7, 8 }, 0, 1, 0x01 }, { { 0, 8, 9 }, 0, 1, 0x01 },
	{ { 0, 9, 10 }, 0, 1, 0x01 }, { { 0, 10, 11 }, 0, 1, 0x01 }, { { 0, 11, 12 }, 0, 1, 0x01 }, { { 0, 12, 13 }, 0, 1, 0x01 },
	{ { 0, 13, 14 }, 0, 1, 0x01 }, { { 0, 14, 15 }, 0, 1, 0x01 }, { { 0, 15, 16 }, 0, 1, 0x01 }, { { 0, 16, 1 }, 0, 1, 0x01 },
	{ { 1, 17, 18 }, 4, 1, 0x01 }, { { 1, 18, 2 }, 1, 1, 0x01 }, { { 2, 18, 19 }, 4, 1, 0x01 }, { { 2, 19, 3 }, 1, 1, 0x01 },
	{ { 3, 19, 20 }, 4, 1, 0x01 }, { { 3, 20, 4 }, 1, 1, 0x01 }, { { 4, 20, 21 }, 4, 1, 0x01 }, { { 4, 21, 5 }, 1, 1, 0x01 },
	{ { 5, 21, 22 }, 4, 1, 0x01 }, { { 5, 22, 6 }, 1, 1, 0x01 }, { { 6, 22, 23 }, 4, 1, 0x01 }, { { 6, 23, 7 }, 1, 1, 0x01 },
	{ { 7, 23, 24 }, 4, 1, 0x01 }, { { 7, 24, 8 }, 1, 1, 0x01 }, { { 8, 24, 25 }, 4, 1, 0x01 }, { { 8, 25, 9 }, 1, 1, 0x01 },
	{ { 9, 25, 26 }, 4, 1, 0x01 }, { { 9, 26, 10 }, 1, 1, 0x01 }, { { 10, 26, 27 }, 4, 1, 0x01 },
	{ { 10, 27, 11 }, 1, 1, 0x01 }, { { 11, 27, 28 }, 4, 1, 0x01 }, { { 11, 28, 12 }, 1, 1, 0x01 },
	{ { 12, 28, 29 }, 4, 1, 0x01 }, { { 12, 29, 13 }, 1, 1, 0x01 }, { { 13, 29, 30 }, 4, 1, 0x01 },
	{ { 13, 30, 14 }, 1, 1, 0x01 }, { { 14, 30, 31 }, 4, 1, 0x01 }, { { 14, 31, 15 }, 1, 1, 0x01 },
	{ { 15, 31, 32 }, 4, 1, 0x01 }, { { 15, 32, 16 }, 1, 1, 0x01 }, { { 16, 32, 17 }, 4, 1, 0x01 },
	{ { 16, 17, 1 }, 1, 1, 0x01 }, { { 17, 33, 34 }, 4, 1, 0x01 }, { { 17, 34, 18 }, 1, 1, 0x01 },
	{ { 18, 34, 35 }, 4, 1, 0x01 }, { { 18, 35, 19 }, 1, 1, 0x01 }, { { 19, 35, 36 }, 4, 1, 0x01 },
	{ { 19, 36, 20 }, 1, 1, 0x01 }, { { 20, 36, 37 }, 4, 1, 0x01 }, { { 20, 37, 21 }, 1, 1, 0x01 },
	{ { 21, 37, 38 }, 4, 1, 0x01 }, { { 21, 38, 22 }, 1, 1, 0x01 }, { { 22, 38, 39 }, 4, 1, 0x01 },
	{ { 22, 39, 23 }, 1, 1, 0x01 }, { { 23, 39, 40 }, 4, 1, 0x01 }, { { 23, 40, 24 }, 1, 1, 0x01 },
	{ { 24, 40, 41 }, 4, 1, 0x01 }, { { 24, 41, 25 }, 1, 1, 0x01 }, { { 25, 41, 42 }, 4, 1, 0x01 },
	{ { 25, 42, 26 }, 1, 1, 0x01 }, { { 26, 42, 43 }, 4, 1, 0x01 }, { { 26, 43, 27 }, 1, 1, 0x01 },
	{ { 27, 43, 44 }, 4, 1, 0x01 }, { { 27, 44, 28 }, 1, 1, 0x01 }, { { 28, 44, 45 }, 4, 1, 0x01 },
	{ { 28, 45, 29 }, 1, 1, 0x01 }, { { 29, 45, 46 }, 4, 1, 0x01 }, { { 29, 46, 30 }, 1, 1, 0x01 },
	{ { 30, 46, 47 }, 4, 1, 0x01 }, { { 30, 47, 31 }, 1, 1, 0x01 }, { { 31, 47, 48 }, 4, 1, 0x01 },
	{ { 31, 48, 32 }, 1, 1, 0x01 }, { { 32, 48, 33 }, 4, 1, 0x01 }, { { 32, 33, 17 }, 1, 1, 0x01 },
	{ { 33, 49, 50 }, 4, 1, 0x01 }, { { 33, 50, 34 }, 1, 1, 0x01 }, { { 34, 50, 51 }, 4, 1, 0x01 },
	{ { 34, 51, 35 }, 1, 1, 0x01 }, { { 35, 51, 52 }, 4, 1, 0x01 }, { { 35, 52, 36 }, 1, 1, 0x01 },
	{ { 36, 52, 53 }, 4, 1, 0x01 }, { { 36, 53, 37 }, 1, 1, 0x01 }, { { 37, 53, 54 }, 4, 1, 0x01 },
	{ { 37, 54, 38 }, 1, 1, 0x01 }, { { 38, 54, 55 }, 4, 1, 0x01 }, { { 38, 55, 39 }, 1, 1, 0x01 },
	{ { 39, 55, 56 }, 4, 1, 0x01 }, { { 39, 56, 40 }, 1, 1, 0x01 }, { { 40, 56, 57 }, 4, 1, 0x01 },
	{ { 40, 57, 41 }, 1, 1, 0x01 }, { { 41, 57, 58 }, 4, 1, 0x01 }, { { 41, 58, 42 }, 1, 1, 0x01 },
	{ { 42, 58, 59 }, 4, 1, 0x01 }, { { 42, 59, 43 }, 1, 1, 0x01 }, { { 43, 59, 60 }, 4, 1, 0x01 },
	{ { 43, 60, 44 }, 1, 1, 0x01 }, { { 44, 60, 61 }, 4, 1, 0x01 }, { { 44, 61, 45 }, 1, 1, 0x01 },
	{ { 45, 61, 62 }, 4, 1, 0x01 }, { { 45, 62, 46 }, 1, 1, 0x01 }, { { 46, 62, 63 }, 4, 1, 0x01 },
	{ { 46, 63, 47 }, 1, 1, 0x01 }, { { 47, 63, 64 }, 4, 1, 0x01 }, { { 47, 64, 48 }, 1, 1, 0x01 },
	{ { 48, 64, 49 }, 4, 1, 0x01 }, { { 48, 49, 33 }, 1, 1, 0x01 }, { { 49, 65, 66 }, 4, 1, 0x01 },
	{ { 49, 66, 50 }, 1, 1, 0x01 }, { { 50, 66, 67 }, 4, 1, 0x01 }, { { 50, 67, 51 }, 1, 1, 0x01 },
	{ { 51, 67, 68 }, 4, 1, 0x01 }, { { 51, 68, 52 }, 1, 1, 0x01 }, { { 52, 68, 69 }, 4, 1, 0x01 },
	{ { 52, 69, 53 }, 1, 1, 0x01 }, { { 53, 69, 70 }, 4, 1, 0x01 }, { { 53, 70, 54 }, 1, 1, 0x01 },
	{ { 54, 70, 71 }, 4, 1, 0x01 }, { { 54, 71, 55 }, 1, 1, 0x01 }, { { 55, 71, 72 }, 4, 1, 0x01 },
	{ { 55, 72, 56 }, 1, 1, 0x01 }, { { 56, 72, 73 }, 4, 1, 0x01 }, { { 56, 73, 57 }, 1, 1, 0x01 },
	{ { 57, 73, 74 }, 4, 1, 0x01 }, { { 57, 74, 58 }, 1, 1, 0x01 }, { { 58, 74, 75 }, 4, 1, 0x01 },
	{ { 58, 75, 59 }, 1, 1, 0x01 }, { { 59, 75, 76 }, 4, 1, 0x01 }, { { 59, 76, 60 }, 1, 1, 0x01 },
	{ { 60, 76, 77 }, 4, 1, 0x01 }, { { 60, 77, 61 }, 1, 1, 0x01 }, { { 61, 77, 78 }, 4, 1, 0x01 },
	{ { 61, 78, 62 }, 1, 1, 0x01 }, { { 62, 78, 79 }, 4, 1, 0x01 }, { { 62, 79, 63 }, 1, 1, 0x01 },
	{ { 63, 79, 80 }, 4, 1, 0x01 }, { { 63, 80, 64 }, 1, 1, 0x01 }, { { 64, 80, 65 }, 4, 1, 0x01 },
	{ { 64, 65, 49 }, 1, 1, 0x01 }, { { 65, 81, 82 }, 4, 1, 0x01 }, { { 65, 82, 66 }, 1, 1, 0x01 },
	{ { 66, 82, 83 }, 4, 1, 0x01 }, { { 66, 83, 67 }, 1, 1, 0x01 }, { { 67, 83, 84 }, 4, 1, 0x01 },
	{ { 67, 84, 68 }, 1, 1, 0x01 }, { { 68, 84, 85 }, 4, 1, 0x01 }, { { 68, 85, 69 }, 1, 1, 0x01 },
	{ { 69, 85, 86 }, 4, 1, 0x01 }, { { 69, 86, 70 }, 1, 1, 0x01 }, { { 70, 86, 87 }, 4, 1, 0x01 },
	{ { 70, 87, 71 }, 1, 1, 0x01 }, { { 71, 87, 88 }, 4, 1, 0x01 }, { { 71, 88, 72 }, 1, 1, 0x01 },
	{ { 72, 88, 89 }, 4, 1, 0x01 }, { { 72, 89, 73 }, 1, 1, 0x01 }, { { 73, 89, 90 }, 4, 1, 0x01 },
	{ { 73, 90, 74 }, 1, 1, 0x01 }, { { 74, 90, 91 }, 4, 1, 0x01 }, { { 74, 91, 75 }, 1, 1, 0x01 },
	{ { 75, 91, 92 }, 4, 1, 0x01 }, { { 75, 92, 76 }, 1, 1, 0x01 }, { { 76, 92, 93 }, 4, 1, 0x01 },
	{ { 76, 93, 77 }, 1, 1, 0x01 }, { { 77, 93, 94 }, 4, 1, 0x01 }, { { 77, 94, 78 }, 1, 1, 0x01 },
	{ { 78, 94, 95 }, 4, 1, 0x01 }, { { 78, 95, 79 }, 1, 1, 0x01 }, { { 79, 95, 96 }, 4, 1, 0x01 },
	{ { 79, 96, 80 }, 1, 1, 0x01 }, { { 80, 96, 81 }, 4, 1, 0x01 }, { { 80, 81, 65 }, 1, 1, 0x01 },
	{ { 81, 97, 98 }, 4, 1, 0x01 }, { { 81, 98, 82 }, 1, 1, 0x01 }, { { 82, 98, 99 }, 4, 1, 0x01 },
	{ { 82, 99, 83 }, 1, 1, 0x01 }, { { 83, 99, 100 }, 4, 1, 0x01 }, { { 83, 100, 84 }, 1, 1, 0x01 },
	{ { 84, 100, 101 }, 4, 1, 0x01 }, { { 84, 101, 85 }, 1, 1, 0x01 }, { { 85, 101, 102 }, 4, 1, 0x01 },
	{ { 85, 102, 86 }, 1, 1, 0x01 }, { { 86, 102, 103 }, 4, 1, 0x01 }, { { 86, 103, 87 }, 1, 1, 0x01 },
	{ { 87, 103, 104 }, 4, 1, 0x01 }, { { 87, 104, 88 }, 1, 1, 0x01 }, { { 88, 104, 105 }, 4, 1, 0x01 },
	{ { 88, 105, 89 }, 1, 1, 0x01 }, { { 89, 105, 106 }, 4, 1, 0x01 }, { { 89, 106, 90 }, 1, 1, 0x01 },
	{ { 90, 106, 107 }, 4, 1, 0x01 }, { { 90, 107, 91 }, 1, 1, 0x01 }, { { 91, 107, 108 }, 4, 1, 0x01 },
	{ { 91, 108, 92 }, 1, 1, 0x01 }, { { 92, 108, 109 }, 4, 1, 0x01 }, { { 92, 109, 93 }, 1, 1, 0x01 },
	{ { 93, 109, 110 }, 4, 1, 0x01 }, { { 93, 110, 94 }, 1, 1, 0x01 }, { { 94, 110, 111 }, 4, 1, 0x01 },
	{ { 94, 111, 95 }, 1, 1, 0x01 }, { { 95, 111, 112 }, 4, 1, 0x01 }, { { 95, 112, 96 }, 1, 1, 0x01 },
	{ { 96, 112, 97 }, 4, 1, 0x01 }, { { 96, 97, 81 }, 1, 1, 0x01 }, { { 113, 98, 97 }, 0, 1, 0x01 },
	{ { 113, 99, 98 }, 0, 1, 0x01 }, { { 113, 100, 99 }, 0, 1, 0x01 }, { { 113, 101, 100 }, 0, 1, 0x01 },
	{ { 113, 102, 101 }, 0, 1, 0x01 }, { { 113, 103, 102 }, 0, 1, 0x01 }, { { 113, 104, 103 }, 0, 1, 0x01 },
	{ { 113, 105, 104 }, 0, 1, 0x01 }, { { 113, 106, 105 }, 0, 1, 0x01 }, { { 113, 107, 106 }, 0, 1, 0x01 },
	{ { 113, 108, 107 }, 0, 1, 0x01 }, { { 113, 109, 108 }, 0, 1, 0x01 }, { { 113, 110, 109 }, 0, 1, 0x01 },
	{ { 113, 111, 110 }, 0, 1, 0x01 }, { { 113, 112, 111 }, 0, 1, 0x01 }, { { 113, 97, 112 }, 0, 1, 0x01 },
};

// A Box of length 2, width 3 and height 1, 2 by 3 by 2 segments: 34 vertices, 64 faces, no map channel
const uint32 s_Box232Verts[][3] = {
	{ 0xbfc00000u, 0xbf800000u, 0x00000000u }, { 0xbf000000u, 0xbf800000u, 0x00000000u },
	{ 0x3f000000u, 0xbf800000u, 0x00000000u }, { 0x3fc00000u, 0xbf800000u, 0x00000000u },
	{ 0xbfc00000u, 0x00000000u, 0x00000000u }, { 0xbf000000u, 0x00000000u, 0x00000000u },
	{ 0x3f000000u, 0x00000000u, 0x00000000u }, { 0x3fc00000u, 0x00000000u, 0x00000000u },
	{ 0xbfc00000u, 0x3f800000u, 0x00000000u }, { 0xbf000000u, 0x3f800000u, 0x00000000u },
	{ 0x3f000000u, 0x3f800000u, 0x00000000u }, { 0x3fc00000u, 0x3f800000u, 0x00000000u },
	{ 0xbfc00000u, 0xbf800000u, 0x3f800000u }, { 0xbf000000u, 0xbf800000u, 0x3f800000u },
	{ 0x3f000000u, 0xbf800000u, 0x3f800000u }, { 0x3fc00000u, 0xbf800000u, 0x3f800000u },
	{ 0xbfc00000u, 0x00000000u, 0x3f800000u }, { 0xbf000000u, 0x00000000u, 0x3f800000u },
	{ 0x3f000000u, 0x00000000u, 0x3f800000u }, { 0x3fc00000u, 0x00000000u, 0x3f800000u },
	{ 0xbfc00000u, 0x3f800000u, 0x3f800000u }, { 0xbf000000u, 0x3f800000u, 0x3f800000u },
	{ 0x3f000000u, 0x3f800000u, 0x3f800000u }, { 0x3fc00000u, 0x3f800000u, 0x3f800000u },
	{ 0xbfc00000u, 0xbf800000u, 0x3f000000u }, { 0xbf000000u, 0xbf800000u, 0x3f000000u },
	{ 0x3f000000u, 0xbf800000u, 0x3f000000u }, { 0x3fc00000u, 0xbf800000u, 0x3f000000u },
	{ 0x3fc00000u, 0x00000000u, 0x3f000000u }, { 0x3fc00000u, 0x3f800000u, 0x3f000000u },
	{ 0x3f000000u, 0x3f800000u, 0x3f000000u }, { 0xbf000000u, 0x3f800000u, 0x3f000000u },
	{ 0xbfc00000u, 0x3f800000u, 0x3f000000u }, { 0xbfc00000u, 0x00000000u, 0x3f000000u },
};
const SFace s_Box232Faces[] = {
	{ { 0, 4, 5 }, 4, 1, 0x02 }, { { 5, 1, 0 }, 4, 1, 0x02 }, { { 1, 5, 6 }, 4, 1, 0x02 }, { { 6, 2, 1 }, 4, 1, 0x02 },
	{ { 2, 6, 7 }, 4, 1, 0x02 }, { { 7, 3, 2 }, 4, 1, 0x02 }, { { 4, 8, 9 }, 4, 1, 0x02 }, { { 9, 5, 4 }, 4, 1, 0x02 },
	{ { 5, 9, 10 }, 4, 1, 0x02 }, { { 10, 6, 5 }, 4, 1, 0x02 }, { { 6, 10, 11 }, 4, 1, 0x02 }, { { 11, 7, 6 }, 4, 1, 0x02 },
	{ { 12, 13, 17 }, 4, 0, 0x04 }, { { 17, 16, 12 }, 4, 0, 0x04 }, { { 13, 14, 18 }, 4, 0, 0x04 },
	{ { 18, 17, 13 }, 4, 0, 0x04 }, { { 14, 15, 19 }, 4, 0, 0x04 }, { { 19, 18, 14 }, 4, 0, 0x04 },
	{ { 16, 17, 21 }, 4, 0, 0x04 }, { { 21, 20, 16 }, 4, 0, 0x04 }, { { 17, 18, 22 }, 4, 0, 0x04 },
	{ { 22, 21, 17 }, 4, 0, 0x04 }, { { 18, 19, 23 }, 4, 0, 0x04 }, { { 23, 22, 18 }, 4, 0, 0x04 },
	{ { 0, 1, 25 }, 4, 4, 0x08 }, { { 25, 24, 0 }, 4, 4, 0x08 }, { { 1, 2, 26 }, 4, 4, 0x08 }, { { 26, 25, 1 }, 4, 4, 0x08 },
	{ { 2, 3, 27 }, 4, 4, 0x08 }, { { 27, 26, 2 }, 4, 4, 0x08 }, { { 24, 25, 13 }, 4, 4, 0x08 },
	{ { 13, 12, 24 }, 4, 4, 0x08 }, { { 25, 26, 14 }, 4, 4, 0x08 }, { { 14, 13, 25 }, 4, 4, 0x08 },
	{ { 26, 27, 15 }, 4, 4, 0x08 }, { { 15, 14, 26 }, 4, 4, 0x08 }, { { 3, 7, 28 }, 4, 3, 0x10 },
	{ { 28, 27, 3 }, 4, 3, 0x10 }, { { 7, 11, 29 }, 4, 3, 0x10 }, { { 29, 28, 7 }, 4, 3, 0x10 },
	{ { 27, 28, 19 }, 4, 3, 0x10 }, { { 19, 15, 27 }, 4, 3, 0x10 }, { { 28, 29, 23 }, 4, 3, 0x10 },
	{ { 23, 19, 28 }, 4, 3, 0x10 }, { { 11, 10, 30 }, 4, 5, 0x20 }, { { 30, 29, 11 }, 4, 5, 0x20 },
	{ { 10, 9, 31 }, 4, 5, 0x20 }, { { 31, 30, 10 }, 4, 5, 0x20 }, { { 9, 8, 32 }, 4, 5, 0x20 }, { { 32, 31, 9 }, 4, 5, 0x20 },
	{ { 29, 30, 22 }, 4, 5, 0x20 }, { { 22, 23, 29 }, 4, 5, 0x20 }, { { 30, 31, 21 }, 4, 5, 0x20 },
	{ { 21, 22, 30 }, 4, 5, 0x20 }, { { 31, 32, 20 }, 4, 5, 0x20 }, { { 20, 21, 31 }, 4, 5, 0x20 },
	{ { 8, 4, 33 }, 4, 2, 0x40 }, { { 33, 32, 8 }, 4, 2, 0x40 }, { { 4, 0, 24 }, 4, 2, 0x40 }, { { 24, 33, 4 }, 4, 2, 0x40 },
	{ { 32, 33, 16 }, 4, 2, 0x40 }, { { 16, 20, 32 }, 4, 2, 0x40 }, { { 33, 24, 12 }, 4, 2, 0x40 },
	{ { 12, 16, 33 }, 4, 2, 0x40 },
};

// A Box of 1 by 1 and height -1: 8 vertices, 12 faces, no map channel
const uint32 s_BoxNegativeVerts[][3] = {
	{ 0xbf000000u, 0xbf000000u, 0x00000000u }, { 0x3f000000u, 0xbf000000u, 0x00000000u },
	{ 0xbf000000u, 0x3f000000u, 0x00000000u }, { 0x3f000000u, 0x3f000000u, 0x00000000u },
	{ 0xbf000000u, 0xbf000000u, 0xbf800000u }, { 0x3f000000u, 0xbf000000u, 0xbf800000u },
	{ 0xbf000000u, 0x3f000000u, 0xbf800000u }, { 0x3f000000u, 0x3f000000u, 0xbf800000u },
};
const SFace s_BoxNegativeFaces[] = {
	{ { 2, 0, 3 }, 2, 0, 0x02 }, { { 1, 3, 0 }, 2, 0, 0x02 }, { { 5, 4, 7 }, 2, 1, 0x04 }, { { 6, 7, 4 }, 2, 1, 0x04 },
	{ { 1, 0, 5 }, 2, 4, 0x08 }, { { 4, 5, 0 }, 2, 4, 0x08 }, { { 3, 1, 7 }, 2, 3, 0x10 }, { { 5, 7, 1 }, 2, 3, 0x10 },
	{ { 2, 3, 6 }, 2, 5, 0x20 }, { { 7, 6, 3 }, 2, 5, 0x20 }, { { 0, 2, 4 }, 2, 2, 0x40 }, { { 6, 4, 2 }, 2, 2, 0x40 },
};

// A Plane of 2 by 2, one segment each way: 4 vertices, 2 faces, 8 map vertices
const uint32 s_Plane11Verts[][3] = {
	{ 0xbf800000u, 0xbf800000u, 0x00000000u }, { 0x3f800000u, 0xbf800000u, 0x00000000u },
	{ 0xbf800000u, 0x3f800000u, 0x00000000u }, { 0x3f800000u, 0x3f800000u, 0x00000000u },
};
const SFace s_Plane11Faces[] = {
	{ { 2, 0, 3 }, 2, 0, 0x01 }, { { 1, 3, 0 }, 2, 0, 0x01 },
};
const uint32 s_Plane11MapVerts[][3] = {
	{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0x00000000u },
	{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0x00000000u },
	{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0x00000000u },
	{ 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f800000u, 0x3f800000u, 0x00000000u },
};
const uint32 s_Plane11MapFaces[][3] = {
	{ 6, 4, 7 }, { 5, 7, 4 },
};

// The same of two segments each way: 9 vertices, 8 faces, 15 map vertices
const uint32 s_Plane22Verts[][3] = {
	{ 0xbf800000u, 0xbf800000u, 0x00000000u }, { 0x00000000u, 0xbf800000u, 0x00000000u },
	{ 0x3f800000u, 0xbf800000u, 0x00000000u }, { 0xbf800000u, 0x00000000u, 0x00000000u },
	{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0x00000000u },
	{ 0xbf800000u, 0x3f800000u, 0x00000000u }, { 0x00000000u, 0x3f800000u, 0x00000000u },
	{ 0x3f800000u, 0x3f800000u, 0x00000000u },
};
const SFace s_Plane22Faces[] = {
	{ { 3, 0, 4 }, 2, 0, 0x01 }, { { 1, 4, 0 }, 2, 0, 0x01 }, { { 4, 1, 5 }, 2, 0, 0x01 }, { { 2, 5, 1 }, 2, 0, 0x01 },
	{ { 6, 3, 7 }, 2, 0, 0x01 }, { { 4, 7, 3 }, 2, 0, 0x01 }, { { 7, 4, 8 }, 2, 0, 0x01 }, { { 5, 8, 4 }, 2, 0, 0x01 },
};
const uint32 s_Plane22MapVerts[][3] = {
	{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x3f000000u, 0x00000000u, 0x00000000u },
	{ 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x00000000u, 0x00000000u },
	{ 0x3f000000u, 0x00000000u, 0x00000000u }, { 0x3f800000u, 0x00000000u, 0x00000000u },
	{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x3f000000u, 0x00000000u, 0x00000000u },
	{ 0x3f800000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x3f000000u, 0x00000000u },
	{ 0x3f000000u, 0x3f000000u, 0x00000000u }, { 0x3f800000u, 0x3f000000u, 0x00000000u },
	{ 0x00000000u, 0x3f800000u, 0x00000000u }, { 0x3f000000u, 0x3f800000u, 0x00000000u },
	{ 0x3f800000u, 0x3f800000u, 0x00000000u },
};
const uint32 s_Plane22MapFaces[][3] = {
	{ 9, 6, 10 }, { 7, 10, 6 }, { 10, 7, 11 }, { 8, 11, 7 }, { 12, 9, 13 }, { 10, 13, 9 }, { 13, 10, 14 }, { 11, 14, 10 },
};
// clang-format on

void setFloat(std::map<sint32, OLDPBLOCK::SParam> &params, sint32 index, float value)
{
	OLDPBLOCK::SParam p;
	p.IsPoint3 = p.IsInt = false;
	p.V[0] = value;
	p.V[1] = p.V[2] = 0.f;
	p.I = (sint32)toBits(value);
	params[index] = p;
}

void setInt(std::map<sint32, OLDPBLOCK::SParam> &params, sint32 index, sint32 value)
{
	OLDPBLOCK::SParam p;
	p.IsPoint3 = false;
	p.IsInt = true;
	p.V[0] = p.V[1] = p.V[2] = 0.f;
	p.I = value;
	params[index] = p;
}

std::map<sint32, OLDPBLOCK::SParam> cylinder(float radius, float height, sint32 sides, bool mapping)
{
	std::map<sint32, OLDPBLOCK::SParam> params;
	setFloat(params, 0, radius);
	setFloat(params, 1, height);
	setInt(params, 2, 1);
	setInt(params, 3, 1);
	setInt(params, 4, sides);
	setInt(params, 5, 1);
	setInt(params, 6, 0);
	setInt(params, 9, mapping);
	return params;
}

std::map<sint32, OLDPBLOCK::SParam> sphere(float radius, sint32 segments)
{
	std::map<sint32, OLDPBLOCK::SParam> params;
	setFloat(params, 0, radius);
	setInt(params, 1, segments);
	setInt(params, 2, 1);
	setFloat(params, 3, 0.f);
	setInt(params, 4, 0);
	setInt(params, 5, 0);
	setInt(params, 6, 0);
	return params;
}

std::map<sint32, OLDPBLOCK::SParam> box(float length, float width, float height, sint32 lengthSegs, sint32 widthSegs, sint32 heightSegs)
{
	std::map<sint32, OLDPBLOCK::SParam> params;
	setFloat(params, 0, length);
	setFloat(params, 1, width);
	setFloat(params, 2, height);
	setInt(params, 3, widthSegs);
	setInt(params, 4, lengthSegs);
	setInt(params, 5, heightSegs);
	setInt(params, 6, 0);
	return params;
}

std::map<sint32, OLDPBLOCK::SParam> plane(float length, float width, sint32 lengthSegs, sint32 widthSegs)
{
	std::map<sint32, OLDPBLOCK::SParam> params;
	setFloat(params, 0, length);
	setFloat(params, 1, width);
	setInt(params, 2, lengthSegs);
	setInt(params, 3, widthSegs);
	setInt(params, 6, 1);
	return params;
}

// The mesh the generator makes, against the rows the program printed (mapVerts NULL: the program's mesh has no map channel)
void expectMesh(const NLMISC::CClassId &cid, const std::map<sint32, OLDPBLOCK::SParam> &params, const uint32 (*verts)[3], size_t vertCount,
    const SFace *faces, size_t faceCount, const uint32 (*mapVerts)[3], size_t mapVertCount, const uint32 (*mapFaces)[3])
{
	std::vector<NLMISC::CVector> v, uv;
	std::vector<PRIMMESH::SPrimTri> tris;
	std::vector<uint32> uvFaces;
	ASSERT_TRUE(PRIMMESH::buildParametricMesh(cid, params, v, tris, &uv, &uvFaces));
	ASSERT_EQ(vertCount, v.size());
	ASSERT_EQ(faceCount, tris.size());
	for (size_t i = 0; i < vertCount; ++i)
	{
		// (by value: a zero of either sign)
		EXPECT_EQ(fromBits(verts[i][0]), v[i].x) << "vertex " << i << " x";
		EXPECT_EQ(fromBits(verts[i][1]), v[i].y) << "vertex " << i << " y";
		EXPECT_EQ(fromBits(verts[i][2]), v[i].z) << "vertex " << i << " z";
	}
	for (size_t f = 0; f < faceCount; ++f)
	{
		SCOPED_TRACE(testing::Message() << "face " << f);
		for (uint c = 0; c < 3; ++c)
			EXPECT_EQ(faces[f].V[c], tris[f].V[c]);
		EXPECT_EQ(faces[f].HiddenEdges, tris[f].HiddenEdges);
		EXPECT_EQ(faces[f].MatId, tris[f].MatId);
		EXPECT_EQ(faces[f].SmGroup, tris[f].SmGroup);
	}
	ASSERT_EQ(mapVertCount, uv.size());
	if (!mapVerts)
		return;
	ASSERT_EQ(faceCount * 3, uvFaces.size());
	for (size_t i = 0; i < mapVertCount; ++i)
	{
		EXPECT_EQ(fromBits(mapVerts[i][0]), uv[i].x) << "map vertex " << i << " u";
		EXPECT_EQ(fromBits(mapVerts[i][1]), uv[i].y) << "map vertex " << i << " v";
		EXPECT_EQ(fromBits(mapVerts[i][2]), uv[i].z) << "map vertex " << i << " w";
	}
	for (size_t f = 0; f < faceCount; ++f)
		for (uint c = 0; c < 3; ++c)
			EXPECT_EQ(mapFaces[f][c], uvFaces[f * 3 + c]) << "face " << f << " corner " << c;
}

#define ROWS(rows) rows, sizeof(rows) / sizeof(rows[0])

} /* anonymous namespace */

TEST(CUTMaxPrimitiveMesh, ACylinderAndItsMappingAreTheProgramsToTheBit)
{
	expectMesh(PRIMMESH::CLASSID_CYLINDER, cylinder(1.f, 2.f, 18, true), ROWS(s_Cylinder18Verts), ROWS(s_Cylinder18Faces),
	    ROWS(s_Cylinder18MapVerts), s_Cylinder18MapFaces);
	expectMesh(PRIMMESH::CLASSID_CYLINDER, cylinder(1.f, 2.f, 7, true), ROWS(s_Cylinder7Verts), ROWS(s_Cylinder7Faces), ROWS(s_Cylinder7MapVerts),
	    s_Cylinder7MapFaces);
}

TEST(CUTMaxPrimitiveMesh, ASphereIsTheProgramsToTheBit)
{
	expectMesh(PRIMMESH::CLASSID_SPHERE, sphere(1.5f, 16), ROWS(s_Sphere16Verts), ROWS(s_Sphere16Faces), NULL, 0, NULL);
}

TEST(CUTMaxPrimitiveMesh, ABoxIsTheProgramsToTheBit)
{
	expectMesh(PRIMMESH::CLASSID_BOX, box(2.f, 3.f, 1.f, 2, 3, 2), ROWS(s_Box232Verts), ROWS(s_Box232Faces), NULL, 0, NULL);
	expectMesh(PRIMMESH::CLASSID_BOX, box(1.f, 1.f, -1.f, 1, 1, 1), ROWS(s_BoxNegativeVerts), ROWS(s_BoxNegativeFaces), NULL, 0, NULL);
}

TEST(CUTMaxPrimitiveMesh, APlaneAndItsMappingAreTheProgramsToTheBit)
{
	expectMesh(PRIMMESH::CLASSID_PLANE, plane(2.f, 2.f, 1, 1), ROWS(s_Plane11Verts), ROWS(s_Plane11Faces), ROWS(s_Plane11MapVerts), s_Plane11MapFaces);
	expectMesh(PRIMMESH::CLASSID_PLANE, plane(2.f, 2.f, 2, 2), ROWS(s_Plane22Verts), ROWS(s_Plane22Faces), ROWS(s_Plane22MapVerts), s_Plane22MapFaces);
}

// The faces of a box of a negative length or width look inwards, and their material ids go by the way they face
TEST(CUTMaxPrimitiveMesh, TheMaterialIdOfABoxFaceGoesByTheWayItFaces)
{
	const uint32 negativeLength[6] = { 0, 1, 4, 2, 5, 3 }, negativeWidth[6] = { 0, 1, 5, 3, 4, 2 };
	const uint32 smoothing[6] = { 0x02, 0x04, 0x08, 0x10, 0x20, 0x40 };
	for (int side = 0; side < 2; ++side)
	{
		std::vector<NLMISC::CVector> v;
		std::vector<PRIMMESH::SPrimTri> tris;
		ASSERT_TRUE(PRIMMESH::buildParametricMesh(PRIMMESH::CLASSID_BOX, side ? box(0.4f, -2.f, 2.8f, 1, 1, 1) : box(-0.4f, 2.f, 2.8f, 1, 1, 1), v, tris));
		ASSERT_EQ(12u, tris.size());
		for (size_t f = 0; f < tris.size(); ++f)
		{
			EXPECT_EQ((side ? negativeWidth : negativeLength)[f / 2], tris[f].MatId) << "side " << side << " face " << f;
			EXPECT_EQ(smoothing[f / 2], tris[f].SmGroup) << "side " << side << " face " << f;
		}
	}
}

// The generated mapping of a Sphere of 20 segments: the U of its 21 columns and the V of its 11 rows as the reference export
// has them, V from the top (ge_mission_ringate_teleport_sphere)
TEST(CUTMaxPrimitiveMesh, TheMappingOfASphereIsTheReferencesToTheBit)
{
	const uint32 columns[21] = { 0x00000000u, 0x3d4ccccdu, 0x3dcccccdu, 0x3e199999u, 0x3e4ccccdu, 0x3e800000u, 0x3e999999u, 0x3eb33332u, 0x3ecccccdu,
		0x3ee66667u, 0x3f000001u, 0x3f0cccceu, 0x3f19999bu, 0x3f266668u, 0x3f333335u, 0x3f400002u, 0x3f4ccccfu, 0x3f59999cu, 0x3f666669u, 0x3f733337u,
		0x3f800002u };
	const uint32 rows[11] = { 0x00000000u, 0x3dccccd0u, 0x3e4cccccu, 0x3e999998u, 0x3eccccccu, 0x3f000000u, 0x3f199999u, 0x3f333332u, 0x3f4ccccdu,
		0x3f666667u, 0x3f800001u };
	std::map<sint32, OLDPBLOCK::SParam> params = sphere(1.f, 20);
	setInt(params, 6, 1);
	std::vector<NLMISC::CVector> v, uv;
	std::vector<PRIMMESH::SPrimTri> tris;
	std::vector<uint32> uvFaces;
	ASSERT_TRUE(PRIMMESH::buildParametricMesh(PRIMMESH::CLASSID_SPHERE, params, v, tris, &uv, &uvFaces));
	ASSERT_EQ(231u, uv.size());
	ASSERT_EQ(tris.size() * 3, uvFaces.size());
	for (uint row = 0; row < 11; ++row)
	{
		for (uint column = 0; column < 21; ++column)
		{
			EXPECT_EQ(columns[column], toBits(uv[row * 21 + column].x)) << "row " << row << " column " << column;
			EXPECT_EQ(fromBits(rows[row]), 1.f - uv[row * 21 + column].y) << "row " << row << " column " << column;
		}
	}
	// the last quad around takes the seam's column, its vertices the first of their rings
	EXPECT_EQ(20u, uvFaces[19 * 3 + 2] - 21u);
	EXPECT_EQ(1u, tris[19].V[2]);
}

// A switch is on for any value but zero, one stored in the bool kind of a parameter block too (its value 1 is no float: read
// as one it is 1.4e-45), and the angles of a slice are needed only when it is on
TEST(CUTMaxPrimitiveMesh, ASwitchInTheBoolKindOfABlockIsRead)
{
	std::map<sint32, OLDPBLOCK::SParam> params = cylinder(1.f, 2.f, 8, false);
	EXPECT_FALSE(OLDPBLOCK::paramOn(params, 6));
	EXPECT_FALSE(OLDPBLOCK::paramOn(params, 7));
	EXPECT_EQ("", PRIMMESH::parametersNotGiven(PRIMMESH::CLASSID_CYLINDER, params));
	setFloat(params, 6, fromBits(1));
	EXPECT_TRUE(OLDPBLOCK::paramOn(params, 6));
	EXPECT_EQ("slice from (7), slice to (8)", PRIMMESH::parametersNotGiven(PRIMMESH::CLASSID_CYLINDER, params));
	params = sphere(1.f, 8);
	EXPECT_EQ("", PRIMMESH::parametersNotGiven(PRIMMESH::CLASSID_SPHERE, params));
	setFloat(params, 7, fromBits(1));
	EXPECT_EQ("slice from (8), slice to (9)", PRIMMESH::parametersNotGiven(PRIMMESH::CLASSID_SPHERE, params));
}

// A plane whose generated mapping is off has no map channel, as any other primitive
TEST(CUTMaxPrimitiveMesh, APlaneWithoutGeneratedMappingHasNoMapChannel)
{
	std::map<sint32, OLDPBLOCK::SParam> params = plane(2.f, 2.f, 1, 1);
	setInt(params, 6, 0);
	std::vector<NLMISC::CVector> v, uv;
	std::vector<PRIMMESH::SPrimTri> tris;
	std::vector<uint32> uvFaces;
	ASSERT_TRUE(PRIMMESH::buildParametricMesh(PRIMMESH::CLASSID_PLANE, params, v, tris, &uv, &uvFaces));
	EXPECT_EQ(2u, tris.size());
	EXPECT_TRUE(uv.empty());
	EXPECT_TRUE(uvFaces.empty());
}

/* end of file */
