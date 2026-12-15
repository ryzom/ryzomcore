/**
 * \file ut_max_object_matrix.test.cpp
 * \brief The matrices of nodes of the graphics folder to the bit, against the values the modelling program (version 9)
 * printed for them, each float as its 32 bits: the rotation matrix of a quaternion (MAXMATH::quatToMatrix3). The
 * values as constants; no file is read. Always run.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <cstring>

#include "../3d/pipeline_max_export_common/max_math.h"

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

MAXMATH::QuatM quat(const uint32 *v)
{
	MAXMATH::QuatM q;
	q.x = fromBits(v[0]);
	q.y = fromBits(v[1]);
	q.z = fromBits(v[2]);
	q.w = fromBits(v[3]);
	return q;
}

// The nodes the values come from (each at the top of its scene, without a modifier):
//   ZO_chaise_02            stuff/zorai/decors/constructions/appart_joueur/zo_bt_appart.max (at x 20354, scale 0.3)
//   Zo_Wea_Pistolet         stuff/zorai/agents/accessories/zo_wea_pistolet.max
//   FY_acc_ascenseur_porte  stuff/fyros/decors/constructions/fy_acc_ascenseur.max (a scale along a turned axis; an
//                           object offset whose stored quaternion has a squared length of 1.00044)
//   GE_Mission_borne        stuff/generique/agents/accessories/ge_mission_borne.max
//   GE_Mission_3_Caisses    stuff/generique/agents/accessories/ge_mission_3_caisses.max
//   ma_fx_rat00             sfx/meshtoparticle/ma_fx_rats.max
//   MA_appart_banniere_00   stuff/matis/decors/constructions/appart_joueur/ma_appart_joueur.max (a turned scale axis)
//   MA_appart_coffre        the same file
//   ZO_Hall_Conseil         stuff/zorai/decors/constructions/hall_conseil/zo_bt_hall_conseil.max (a turned scale axis)
//   ma_imm_ext-NB_01        landscape/ligo/jungle/max/zonematerial-foret-village_nb_01.max

// The rotation of each node and of its object offset, and the rows of the matrix the program made of it (its own
// conversion of a quaternion to a matrix)
struct SQuatCase
{
	const char *Name;
	uint32 Q[4];
	uint32 M[9];
};

// clang-format off
const SQuatCase s_QuatCases[] = {
	{ "ZO_chaise_02 node", { 0x00000000u, 0x00000000u, 0xbf7cabcbu, 0xbe2499b0u }, { 0xbf72c55au, 0xbea275c0u, 0x80000000u, 0x3ea275c0u, 0xbf72c55au, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u } },
	{ "ZO_chaise_02 offset", { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "Zo_Wea_Pistolet node", { 0xbf3504f3u, 0xb284c062u, 0xb31ce2abu, 0x3f3504f3u }, { 0x3f800000u, 0x339dde98u, 0x33000001u, 0xb3000001u, 0x00000000u, 0x3f800000u, 0x339dde98u, 0xbf800000u, 0x00000000u } },
	{ "Zo_Wea_Pistolet offset", { 0x3f000000u, 0x3f000000u, 0x3f000001u, 0x3effffffu }, { 0xb4000000u, 0x00000000u, 0x3f800000u, 0x3f800000u, 0xb4000000u, 0x33c00000u, 0x33c00000u, 0x3f800000u, 0x00000000u } },
	{ "FY_acc_ascenseur_porte node", { 0x00000000u, 0x00000000u, 0xba64c65cu, 0x3f7ffffau }, { 0x3f7fffe6u, 0x3ae4c657u, 0x00000000u, 0xbae4c657u, 0x3f7fffe6u, 0x80000000u, 0x80000000u, 0x00000000u, 0x3f800000u } },
	{ "FY_acc_ascenseur_porte offset", { 0x00000000u, 0x00000000u, 0x3f35926bu, 0x3f348b77u }, { 0xbbb9e500u, 0xbf7ffef2u, 0x00000000u, 0x3f7ffef2u, 0xbbb9e500u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "GE_Mission_borne node", { 0x80000000u, 0x80000000u, 0x80000000u, 0x3f800000u }, { 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "GE_Mission_borne offset", { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "GE_Mission_3_Caisses node", { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "GE_Mission_3_Caisses offset", { 0x00000000u, 0x00000000u, 0x3f279d18u, 0x3f417f9du }, { 0x3e120d54u, 0xbf7d61fau, 0x00000000u, 0x3f7d61fau, 0x3e120d54u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "ma_fx_rat00 node", { 0x00000000u, 0x00000000u, 0xbf3504f3u, 0x3f3504f3u }, { 0x00000000u, 0x3f800000u, 0x00000000u, 0xbf800000u, 0x00000000u, 0x80000000u, 0x80000000u, 0x00000000u, 0x3f800000u } },
	{ "ma_fx_rat00 offset", { 0x00000000u, 0x00000000u, 0x3f3504f3u, 0x3f3504f3u }, { 0x00000000u, 0xbf800000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "MA_appart_banniere_00 node", { 0x00000000u, 0x00000000u, 0xbf51d4bcu, 0x3f12a70eu }, { 0xbeaff424u, 0x3f70687eu, 0x00000000u, 0xbf70687eu, 0xbeaff424u, 0x80000000u, 0x80000000u, 0x00000000u, 0x3f800000u } },
	{ "MA_appart_banniere_00 offset", { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "MA_appart_coffre node", { 0x00000000u, 0x00000000u, 0xbf480375u, 0xbf1fc872u }, { 0xbe622b28u, 0xbf79ad80u, 0x80000000u, 0x3f79ad80u, 0xbe622b28u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u } },
	{ "MA_appart_coffre offset", { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "ZO_Hall_Conseil node", { 0x80000000u, 0xbf3504f3u, 0xb304c063u, 0x3f3504f4u }, { 0x33800000u, 0x333bbd2fu, 0xbf800000u, 0xb33bbd2fu, 0x3f800000u, 0x333bbd2eu, 0x3f800000u, 0x333bbd2eu, 0x33800000u } },
	{ "ZO_Hall_Conseil offset", { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "ma_imm_ext-NB_01 node", { 0x00000000u, 0x00000000u, 0x3e8788adu, 0x3f76de1fu }, { 0x3f5c1f48u, 0xbf02b2efu, 0x00000000u, 0x3f02b2efu, 0x3f5c1f48u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
	{ "ma_imm_ext-NB_01 offset", { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u } },
};
// clang-format on

} // namespace

// The rotation matrix of a quaternion is the program's to the bit, the signs of zero included, also for a stored
// quaternion that is not of unit length (the door's object offset): the program divides its length out
TEST(CUTMaxObjectMatrix, TheMatrixOfAQuaternionIsTheProgramsToTheBit)
{
	for (const SQuatCase &c : s_QuatCases)
	{
		const MAXMATH::Matrix3M m = MAXMATH::quatToMatrix3(quat(c.Q));
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				EXPECT_EQ(c.M[i * 3 + j], toBits(m.m[i][j])) << c.Name << ", row " << i << ", column " << j;
		for (int j = 0; j < 3; ++j)
			EXPECT_EQ(0u, toBits(m.m[3][j])) << c.Name << ", translation " << j;
	}
}
