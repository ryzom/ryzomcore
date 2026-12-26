/**
 * \file ut_max_object_matrix.test.cpp
 * \brief The matrices of nodes of the graphics folder to the bit, against the values the modelling program (version 9)
 * printed for them, each float as its 32 bits: the rotation matrix of a quaternion (MAXMATH::quatToMatrix3), the
 * node matrix and the object matrix (MAXMATH::applyPRS, MAXMATH::objectMatrix), the inverse (MAXMATH::inverseM3); and,
 * against the reference shapes, the plugin's vertex and normal transforms (MAXSCENE::pluginTransformPoint,
 * pluginTransformNormal) and the face normal. The values as constants; no file is read, but for the collision mesh the
 * collision export makes of a file of the graphics folder (NEL_GRAPHICS_DIR, skipped without it).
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
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/matrix.h>
#include <nel/misc/vector.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "ut_pipeline_scratch.h"
#include "../3d/pipeline_max_export_common/max_math.h"
#include "../3d/pipeline_max_export_common/max_scene.h"
#include "../3d/pipeline_max_export_shape/mesh_build.h"
#include "../3d/pipeline_max_export_shape/mesh_eval.h"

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

// The stored position, rotation, scale and scale axis of each node, its stored object offset (the same four), and the
// node matrix and object matrix the program printed, rows 1 to 4
struct SNodeCase
{
	const char *Name;
	uint32 Pos[3];
	uint32 Rot[4];
	uint32 Scale[3];
	uint32 Axis[4];
	uint32 OffPos[3];
	uint32 OffRot[4];
	uint32 OffScale[3];
	uint32 OffAxis[4];
	uint32 Node[12];
	uint32 Object[12];
};

// clang-format off
const SNodeCase s_NodeCases[] = {
	{ "ZO_chaise_02", { 0x469f03dcu, 0xc3d97267u, 0x3e7ff2a4u }, { 0x00000000u, 0x00000000u, 0xbf7cabcbu, 0xbe2499b0u }, { 0x3e9916f9u, 0x3e9916f9u, 0x3eea3a30u }, { 0x80000000u, 0x80000000u, 0x80000000u, 0x3f800000u },
		{ 0xb5c9d1cau, 0x4189999du, 0x3f0ccccdu }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0xbe912dbcu, 0xbdc24de8u, 0x80000000u, 0x3dc24de8u, 0xbe912dbcu, 0x00000000u, 0x00000000u, 0x00000000u, 0x3eea3a30u, 0x469f03dcu, 0xc3d97267u, 0x3e7ff2a4u },
		{ 0xbe912dbcu, 0xbdc24de8u, 0x80000000u, 0x3dc24de8u, 0xbe912dbcu, 0x00000000u, 0x00000000u, 0x00000000u, 0x3eea3a30u, 0x469f0720u, 0xc3dbe2acu, 0x3f006643u } },
	{ "Zo_Wea_Pistolet", { 0x00000000u, 0x00000000u, 0x00000000u }, { 0xbf3504f3u, 0xb284c062u, 0xb31ce2abu, 0x3f3504f3u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x80000000u, 0x80000000u, 0x80000000u, 0x3f800000u },
		{ 0xbe10509fu, 0x3e508a8eu, 0x3d99e5cfu }, { 0x3f000000u, 0x3f000000u, 0x3f000001u, 0x3effffffu }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0x3f800000u, 0x339dde98u, 0x33000001u, 0xb3000001u, 0x00000000u, 0x3f800000u, 0x339dde98u, 0xbf800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u },
		{ 0xb34442d0u, 0xbf800000u, 0xa7800001u, 0x3f800000u, 0xb28885a0u, 0xb3c00000u, 0x337fffffu, 0x27eccde4u, 0x3f800000u, 0xbe10509fu, 0xbd99e5d0u, 0x3e508a8eu } },
	{ "FY_acc_ascenseur_porte", { 0xbd3bb2dcu, 0xbf5ec60cu, 0x3fa7da81u }, { 0x00000000u, 0x00000000u, 0xba64c65cu, 0x3f7ffffau }, { 0x3f800000u, 0x3f83d70bu, 0x3f800000u }, { 0x80000000u, 0x80000000u, 0xbb2b93dfu, 0x3f7fffc5u },
		{ 0x3fc8eb5cu, 0xbf4859e2u, 0x4118a747u }, { 0x00000000u, 0x00000000u, 0x3f35926bu, 0x3f348b77u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0x3f7ffff9u, 0x3ad02f9cu, 0x00000000u, 0xbb001d08u, 0x3f83d6f5u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xbd3bb2dcu, 0xbf5ec60cu, 0x3fa7da81u },
		{ 0xbb73ad75u, 0xbf83d6b6u, 0x00000000u, 0x3f7fffa5u, 0xbb8b6cddu, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x3fc33fe2u, 0xbfd63f8du, 0x412da297u } },
	{ "GE_Mission_borne", { 0x00000000u, 0x00000000u, 0x00000000u }, { 0x80000000u, 0x80000000u, 0x80000000u, 0x3f800000u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x80000000u, 0x80000000u, 0x80000000u, 0x3f800000u },
		{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u },
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u } },
	{ "GE_Mission_3_Caisses", { 0x00000000u, 0xb216f1b9u, 0x00000000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x80000000u, 0x80000000u, 0x80000000u, 0x3f800000u },
		{ 0xbf849ac0u, 0xc0227b63u, 0x3c454e00u }, { 0x00000000u, 0x00000000u, 0x3f279d18u, 0x3f417f9du }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0xb216f1b9u, 0x00000000u },
		{ 0x3e120d54u, 0xbf7d61fau, 0x00000000u, 0x3f7d61fau, 0x3e120d54u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xbf849ac0u, 0xc0227b63u, 0x3c454e00u } },
	{ "ma_fx_rat00", { 0xb6980000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x00000000u, 0xbf3504f3u, 0x3f3504f3u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0x00000000u, 0x00000000u, 0x00000000u }, { 0x00000000u, 0x00000000u, 0x3f3504f3u, 0x3f3504f3u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0x00000000u, 0x3f800000u, 0x00000000u, 0xbf800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xb6980000u, 0x00000000u, 0x00000000u },
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xb6980000u, 0x00000000u, 0x00000000u } },
	{ "MA_appart_banniere_00", { 0x469c7765u, 0xc3d546c0u, 0x4069b279u }, { 0x00000000u, 0x00000000u, 0xbf51d4bcu, 0x3f12a70eu }, { 0x3ca09701u, 0x3cd0c44fu, 0x3ca09701u }, { 0x00000000u, 0x00000000u, 0xbeb34e6eu, 0x3f6fc9bdu },
		{ 0xc3990fcbu, 0x42d8d395u, 0xc403999au }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0xbb9fa716u, 0x3cb27ad6u, 0x00000000u, 0xbca86188u, 0xbc2e0a24u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3ca09701u, 0x469c7765u, 0xc3d546c0u, 0x4069b279u },
		{ 0xbb9fa716u, 0x3cb27ad6u, 0x00000000u, 0xbca86188u, 0xbc2e0a24u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3ca09701u, 0x469c75ecu, 0xc3d92fdcu, 0xc0d55d46u } },
	{ "MA_appart_coffre", { 0x469c601fu, 0xc3dbabe6u, 0x40096c74u }, { 0x00000000u, 0x00000000u, 0xbf480375u, 0xbf1fc872u }, { 0x3cd2008cu, 0x3cd2008cu, 0x3cd2008cu }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0xc413c4ebu, 0x42a1138bu, 0xc223f361u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0xbbb987e2u, 0xbcccd0dcu, 0x80000000u, 0x3cccd0dcu, 0xbbb987e2u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3cd2008cu, 0x469c601fu, 0xc3dbabe6u, 0x40096c74u },
		{ 0xbbb987e2u, 0xbcccd0dcu, 0x80000000u, 0x3cccd0dcu, 0xbbb987e2u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3cd2008cu, 0x469c6ad7u, 0xc3d482adu, 0x3f8c5ae9u } },
	{ "ZO_Hall_Conseil", { 0x469fbe36u, 0xc3d9d2dbu, 0x3e62db70u }, { 0x80000000u, 0xbf3504f3u, 0xb304c063u, 0x3f3504f4u }, { 0x3f7ffffeu, 0x3f9eb852u, 0x3f9eb850u }, { 0xb290637au, 0xb3000000u, 0x32bbbd26u, 0x3f800000u },
		{ 0xc1d756a4u, 0xc11d572eu, 0xb5800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0x337ffffeu, 0x333bbd2eu, 0xbf7ffffeu, 0xb368cbdeu, 0x3f9eb852u, 0x3368cbddu, 0x3f9eb850u, 0x3368cbdau, 0x339eb850u, 0x469fbe36u, 0xc3d9d2dbu, 0x3e62db70u },
		{ 0x337ffffeu, 0x333bbd2eu, 0xbf7ffffeu, 0xb368cbdeu, 0x3f9eb852u, 0x3368cbddu, 0x3f9eb850u, 0x3368cbdau, 0x339eb850u, 0x469fbe36u, 0xc3dfebacu, 0x41d91c59u } },
	{ "ma_imm_ext-NB_01", { 0x422f7047u, 0x42bc7717u, 0xc032683cu }, { 0x00000000u, 0x00000000u, 0x3e8788adu, 0x3f76de1fu }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x80000000u, 0x80000000u, 0x80000000u, 0x3f800000u },
		{ 0x400c79c7u, 0x3e36acfbu, 0x00000000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u }, { 0x3f800000u, 0x3f800000u, 0x3f800000u }, { 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u },
		{ 0x3f5c1f48u, 0xbf02b2efu, 0x00000000u, 0x3f02b2efu, 0x3f5c1f48u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x422f7047u, 0x42bc7717u, 0xc032683cu },
		{ 0x3f5c1f48u, 0xbf02b2efu, 0x00000000u, 0x3f02b2efu, 0x3f5c1f48u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x42375a28u, 0x42ba87e0u, 0xc032683cu } },
};
// clang-format on

MAXMATH::Point3M point(const uint32 *v)
{
	MAXMATH::Point3M p;
	p.x = fromBits(v[0]);
	p.y = fromBits(v[1]);
	p.z = fromBits(v[2]);
	return p;
}

MAXMATH::ScaleValueM scaleValue(const uint32 *scale, const uint32 *axis)
{
	MAXMATH::ScaleValueM s;
	s.s = point(scale);
	s.q = quat(axis);
	return s;
}

MAXMATH::Matrix3M matrix(const uint32 *rows)
{
	MAXMATH::Matrix3M m;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 3; ++j)
			m.m[i][j] = fromBits(rows[i * 3 + j]);
	return m;
}

// Each node matrix and the inverse the program made of it, and that inverse and the inverse the program made of it in
// turn, rows 1 to 4
struct SInverseCase
{
	const char *Name;
	uint32 M[12];
	uint32 Inverse[12];
};

// clang-format off
const SInverseCase s_InverseCases[] = {
	{ "ZO_chaise_02 node matrix",
		{ 0xbe912dbcu, 0xbdc24de8u, 0x80000000u, 0x3dc24de8u, 0xbe912dbcu, 0x00000000u, 0x00000000u, 0x00000000u, 0x3eea3a30u, 0x469f03dcu, 0xc3d97267u, 0x3e7ff2a4u },
		{ 0xc04afbbcu, 0x3f87d5a2u, 0x80000000u, 0xbf87d5a2u, 0xc04afbbcu, 0x00000000u, 0x00000000u, 0x00000000u, 0x400be5f7u, 0x477a5d4fu, 0xc6b3861au, 0xbf0bdeaau } },
	{ "ZO_chaise_02 its inverse",
		{ 0xc04afbbcu, 0x3f87d5a2u, 0x80000000u, 0xbf87d5a2u, 0xc04afbbcu, 0x00000000u, 0x00000000u, 0x00000000u, 0x400be5f7u, 0x477a5d4fu, 0xc6b3861au, 0xbf0bdeaau },
		{ 0xbe912dbcu, 0xbdc24de7u, 0x00000000u, 0x3dc24de7u, 0xbe912dbcu, 0x00000000u, 0x00000000u, 0x00000000u, 0x3eea3a30u, 0x469f03dcu, 0xc3d97280u, 0x3e7ff2a4u } },
	{ "Zo_Wea_Pistolet node matrix",
		{ 0x3f800000u, 0x339dde98u, 0x33000001u, 0xb3000001u, 0x00000000u, 0x3f800000u, 0x339dde98u, 0xbf800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u },
		{ 0x3f800000u, 0xb3000001u, 0x339dde98u, 0x339dde98u, 0xa71dde99u, 0xbf800000u, 0x33000001u, 0x3f800000u, 0x271dde99u, 0x80000000u, 0x80000000u, 0x80000000u } },
	{ "Zo_Wea_Pistolet its inverse",
		{ 0x3f800000u, 0xb3000001u, 0x339dde98u, 0x339dde98u, 0xa71dde99u, 0xbf800000u, 0x33000001u, 0x3f800000u, 0x271dde99u, 0x80000000u, 0x80000000u, 0x80000000u },
		{ 0x3f800000u, 0x339dde98u, 0x33000001u, 0xb3000001u, 0x00000000u, 0x3f800000u, 0x339dde98u, 0xbf800000u, 0x00000000u, 0x80000000u, 0x80000000u, 0x00000000u } },
	{ "FY_acc_ascenseur_porte node matrix",
		{ 0x3f7ffff9u, 0x3ad02f9cu, 0x00000000u, 0xbb001d08u, 0x3f83d6f5u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xbd3bb2dcu, 0xbf5ec60cu, 0x3fa7da81u },
		{ 0x3f7fffd5u, 0xbaca1f4eu, 0x00000000u, 0x3af8c38du, 0x3f788b27u, 0x80000000u, 0x80000000u, 0x00000000u, 0x3f800000u, 0x3d42768cu, 0x3f584451u, 0xbfa7da81u } },
	{ "FY_acc_ascenseur_porte its inverse",
		{ 0x3f7fffd5u, 0xbaca1f4eu, 0x00000000u, 0x3af8c38du, 0x3f788b27u, 0x80000000u, 0x80000000u, 0x00000000u, 0x3f800000u, 0x3d42768cu, 0x3f584451u, 0xbfa7da81u },
		{ 0x3f7ffff9u, 0x3ad02f9cu, 0x00000000u, 0xbb001d08u, 0x3f83d6f5u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xbd3bb2dcu, 0xbf5ec60cu, 0x3fa7da81u } },
	{ "GE_Mission_borne node matrix",
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u },
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x80000000u, 0x80000000u, 0x80000000u } },
	{ "GE_Mission_borne its inverse",
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x80000000u, 0x80000000u, 0x80000000u },
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u } },
	{ "GE_Mission_3_Caisses node matrix",
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0xb216f1b9u, 0x00000000u },
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x80000000u, 0x3216f1b9u, 0x80000000u } },
	{ "GE_Mission_3_Caisses its inverse",
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x80000000u, 0x3216f1b9u, 0x80000000u },
		{ 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x80000000u, 0xb216f1b9u, 0x80000000u } },
	{ "ma_fx_rat00 node matrix",
		{ 0x00000000u, 0x3f800000u, 0x00000000u, 0xbf800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xb6980000u, 0x00000000u, 0x00000000u },
		{ 0x00000000u, 0xbf800000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x80000000u, 0x80000000u, 0x00000000u, 0x3f800000u, 0x80000000u, 0xb6980000u, 0x80000000u } },
	{ "ma_fx_rat00 its inverse",
		{ 0x00000000u, 0xbf800000u, 0x00000000u, 0x3f800000u, 0x00000000u, 0x80000000u, 0x80000000u, 0x00000000u, 0x3f800000u, 0x80000000u, 0xb6980000u, 0x80000000u },
		{ 0x00000000u, 0x3f800000u, 0x00000000u, 0xbf800000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xb6980000u, 0x00000000u, 0x00000000u } },
	{ "MA_appart_banniere_00 node matrix",
		{ 0xbb9fa716u, 0x3cb27ad6u, 0x00000000u, 0xbca86188u, 0xbc2e0a24u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3ca09701u, 0x469c7765u, 0xc3d546c0u, 0x4069b279u },
		{ 0xc1aa1b01u, 0xc22e7202u, 0x00000000u, 0x42249324u, 0xc11c0b35u, 0x00000000u, 0x00000000u, 0x00000000u, 0x424c0c3au, 0x48d88154u, 0x495439a9u, 0xc33a4562u } },
	{ "MA_appart_banniere_00 its inverse",
		{ 0xc1aa1b01u, 0xc22e7202u, 0x00000000u, 0x42249324u, 0xc11c0b35u, 0x00000000u, 0x00000000u, 0x00000000u, 0x424c0c3au, 0x48d88154u, 0x495439a9u, 0xc33a4562u },
		{ 0xbb9fa716u, 0x3cb27ad5u, 0x00000000u, 0xbca86187u, 0xbc2e0a24u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3ca09701u, 0x469c7765u, 0xc3d546a0u, 0x4069b27au } },
	{ "MA_appart_coffre node matrix",
		{ 0xbbb987e2u, 0xbcccd0dcu, 0x80000000u, 0x3cccd0dcu, 0xbbb987e2u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3cd2008cu, 0x469c601fu, 0xc3dbabe6u, 0x40096c74u },
		{ 0xc109da90u, 0x42182ed9u, 0x80000000u, 0xc2182ed9u, 0xc109da90u, 0x00000000u, 0x00000000u, 0x00000000u, 0x421c0959u, 0x4818171cu, 0xc93ad7f5u, 0xc2a78637u } },
	{ "MA_appart_coffre its inverse",
		{ 0xc109da90u, 0x42182ed9u, 0x80000000u, 0xc2182ed9u, 0xc109da90u, 0x00000000u, 0x00000000u, 0x00000000u, 0x421c0959u, 0x4818171cu, 0xc93ad7f5u, 0xc2a78637u },
		{ 0xbbb987e4u, 0xbcccd0dcu, 0x00000000u, 0x3cccd0dcu, 0xbbb987e4u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3cd2008bu, 0x469c601eu, 0xc3dbabe0u, 0x40096c74u } },
	{ "ZO_Hall_Conseil node matrix",
		{ 0x337ffffeu, 0x333bbd2eu, 0xbf7ffffeu, 0xb368cbdeu, 0x3f9eb852u, 0x3368cbddu, 0x3f9eb850u, 0x3368cbdau, 0x339eb850u, 0x469fbe36u, 0xc3d9d2dbu, 0x3e62db70u },
		{ 0x33800001u, 0xb3176705u, 0x3f4e73a0u, 0x333bbd31u, 0x3f4e739du, 0x33176706u, 0xbf800001u, 0x33176705u, 0x334e73a0u, 0x3e61a0f4u, 0x43afaa24u, 0xc680d336u } },
	{ "ZO_Hall_Conseil its inverse",
		{ 0x33800001u, 0xb3176705u, 0x3f4e73a0u, 0x333bbd31u, 0x3f4e739du, 0x33176706u, 0xbf800001u, 0x33176705u, 0x334e73a0u, 0x3e61a0f4u, 0x43afaa24u, 0xc680d336u },
		{ 0x337fffffu, 0x333bbd2fu, 0xbf7fffffu, 0xb368cbdfu, 0x3f9eb853u, 0x3368cbdfu, 0x3f9eb851u, 0x3368cbdau, 0x339eb851u, 0x469fbe38u, 0xc3d9d2deu, 0x3e62db71u } },
	{ "ma_imm_ext-NB_01 node matrix",
		{ 0x3f5c1f48u, 0xbf02b2efu, 0x00000000u, 0x3f02b2efu, 0x3f5c1f48u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x422f7047u, 0x42bc7717u, 0xc032683cu },
		{ 0x3f5c1f48u, 0x3f02b2efu, 0x80000000u, 0xbf02b2efu, 0x3f5c1f48u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u, 0x412659f0u, 0xc2ced631u, 0x4032683cu } },
	{ "ma_imm_ext-NB_01 its inverse",
		{ 0x3f5c1f48u, 0x3f02b2efu, 0x80000000u, 0xbf02b2efu, 0x3f5c1f48u, 0x00000000u, 0x00000000u, 0x80000000u, 0x3f800000u, 0x412659f0u, 0xc2ced631u, 0x4032683cu },
		{ 0x3f5c1f48u, 0xbf02b2efu, 0x00000000u, 0x3f02b2efu, 0x3f5c1f48u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x422f7046u, 0x42bc7716u, 0xc032683cu } },
};
// clang-format on

// Vertices of three nodes in their object space, the object-to-local matrix the program printed (rows 1 to 4), and the
// vertex in the reference shape: positions the plugin's transform (each dot product in double, rounded, then the
// translation added) gives and a transform rounding every operation does not
struct SPointCase
{
	const char *Name;
	uint32 M[12];
	uint32 V[3];
	uint32 Expected[3];
};

// clang-format off
const SPointCase s_PointCases[] = {
	{ "Zo_Wea_Pistolet vertex 7", { 0xb4000000u, 0x00000000u, 0x3f800000u, 0x3f800000u, 0xb4000000u, 0x33c00000u, 0x33c00000u, 0x3f800000u, 0x9b800000u, 0xbe10509fu, 0x3e508a8eu, 0x3d99e5cfu }, { 0xbd1d66ccu, 0x3cb053a6u, 0xbdf77f34u }, { 0xbdf48c55u, 0x3da995e8u, 0x3d1664d3u } },
	{ "Zo_Wea_Pistolet vertex 20", { 0xb4000000u, 0x00000000u, 0x3f800000u, 0x3f800000u, 0xb4000000u, 0x33c00000u, 0x33c00000u, 0x3f800000u, 0x9b800000u, 0xbe10509fu, 0x3e508a8eu, 0x3d99e5cfu }, { 0xbdad1201u, 0x3dc5948fu, 0xbe14e6e1u }, { 0xbd36195eu, 0x3d6e8eb0u, 0xbc196188u } },
	{ "Zo_Wea_Pistolet vertex 29", { 0xb4000000u, 0x00000000u, 0x3f800000u, 0x3f800000u, 0xb4000000u, 0x33c00000u, 0x33c00000u, 0x3f800000u, 0x9b800000u, 0xbe10509fu, 0x3e508a8eu, 0x3d99e5cfu }, { 0xbd3107ceu, 0x3e2a182au, 0xbdcb3998u }, { 0x3cce3c58u, 0x3dd5db81u, 0x3d02c3d4u } },
	{ "FY_acc_ascenseur_porte vertex 2", { 0xbbb9e500u, 0xbf7ffef4u, 0x00000000u, 0x3f7ffef3u, 0xbbb9e500u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x3fc8eb5cu, 0xbf4859e3u, 0x4118a747u }, { 0xbf403a5fu, 0xbf108a6au, 0xc12dab82u }, { 0x3f813209u, 0xbce9cc60u, 0xbfa821d8u } },
	{ "FY_acc_ascenseur_porte vertex 6", { 0xbbb9e500u, 0xbf7ffef4u, 0x00000000u, 0x3f7ffef3u, 0xbbb9e500u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x3fc8eb5cu, 0xbf4859e3u, 0x4118a747u }, { 0xbf403a60u, 0xbf108a69u, 0xc10358dfu }, { 0x3f81320au, 0xbce9cc40u, 0x3faa7340u } },
	{ "GE_Mission_3_Caisses vertex 1", { 0x3e120d54u, 0xbf7d61fau, 0x00000000u, 0x3f7d61fau, 0x3e120d54u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xbf849ac0u, 0xc0227b63u, 0x3c454e00u }, { 0xc02bb0f0u, 0x402899c0u, 0xbc307f00u }, { 0x3f982c46u, 0x3efc0270u, 0x3aa67800u } },
	{ "GE_Mission_3_Caisses vertex 5", { 0x3e120d54u, 0xbf7d61fau, 0x00000000u, 0x3f7d61fau, 0x3e120d54u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xbf849ac0u, 0xc0227b63u, 0x3c454e00u }, { 0xc02bb0f0u, 0x402899beu, 0x3f7d3e02u }, { 0x3f982c42u, 0x3efc0268u, 0x3f80299du } },
	{ "GE_Mission_3_Caisses vertex 9", { 0x3e120d54u, 0xbf7d61fau, 0x00000000u, 0x3f7d61fau, 0x3e120d54u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0xbf849ac0u, 0xc0227b63u, 0x3c454e00u }, { 0xc02bb0f0u, 0x402899c0u, 0x3eb7d8dau }, { 0x3f982c46u, 0x3efc0270u, 0x3ebe034au } },
};
// clang-format on

// Corners of faces without a smoothing group: the object-to-local matrix, the face normal the program printed, and the
// corner's normal in the reference shape, which the plugin's turn of a normal gives and NeL's float operations do not
struct SNormalCase
{
	const char *Name;
	uint32 M[12];
	uint32 N[3];
	uint32 Expected[3];
};

// clang-format off
const SNormalCase s_NormalCases[] = {
	{ "Zo_Wea_Pistolet face 27", { 0xb4000000u, 0x00000000u, 0x3f800000u, 0x3f800000u, 0xb4000000u, 0x33c00000u, 0x33c00000u, 0x3f800000u, 0x9b800000u, 0xbe10509fu, 0x3e508a8eu, 0x3d99e5cfu }, { 0x3f7d51c0u, 0x3e13ccf1u, 0x00000000u }, { 0x3e13ccecu, 0xb25db363u, 0x3f7d51c2u } },
	{ "Zo_Wea_Pistolet face 31", { 0xb4000000u, 0x00000000u, 0x3f800000u, 0x3f800000u, 0xb4000000u, 0x33c00000u, 0x33c00000u, 0x3f800000u, 0x9b800000u, 0xbe10509fu, 0x3e508a8eu, 0x3d99e5cfu }, { 0x33e696b3u, 0x3411c202u, 0xbf800000u }, { 0x328e100bu, 0xbf800000u, 0x33e696b3u } },
	{ "Zo_Wea_Pistolet face 36", { 0xb4000000u, 0x00000000u, 0x3f800000u, 0x3f800000u, 0xb4000000u, 0x33c00000u, 0x33c00000u, 0x3f800000u, 0x9b800000u, 0xbe10509fu, 0x3e508a8eu, 0x3d99e5cfu }, { 0xb4a30ef7u, 0xb4ce2472u, 0xbf800000u }, { 0xb5071239u, 0xbf800000u, 0xb4a30ef9u } },
	{ "FY_acc_ascenseur_porte face 1", { 0xbbb9e500u, 0xbf7ffef4u, 0x00000000u, 0x3f7ffef3u, 0xbbb9e500u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x3fc8eb5cu, 0xbf4859e3u, 0x4118a747u }, { 0x3f7fff71u, 0x3b8763d7u, 0x32c0c232u }, { 0xbaca053cu, 0xbf7fffecu, 0x32c0c233u } },
	{ "FY_acc_ascenseur_porte face 2", { 0xbbb9e500u, 0xbf7ffef4u, 0x00000000u, 0x3f7ffef3u, 0xbbb9e500u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x3fc8eb5cu, 0xbf4859e3u, 0x4118a747u }, { 0x3f7fff70u, 0x3b876419u, 0x00000000u }, { 0xbaca0432u, 0xbf7fffedu, 0x00000000u } },
	{ "FY_acc_ascenseur_porte face 3", { 0xbbb9e500u, 0xbf7ffef4u, 0x00000000u, 0x3f7ffef3u, 0xbbb9e500u, 0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u, 0x3fc8eb5cu, 0xbf4859e3u, 0x4118a747u }, { 0xbf7fff70u, 0xbb87d29cu, 0x2fcd63fau }, { 0x3ac84a27u, 0x3f7fffedu, 0x2fcd63fbu } },
};
// clang-format on

// Faces of the chair (object space vertices) and the face normal the program printed: the signs of its zeros follow
// the edges v2 - v1 and v0 - v1
struct SFaceCase
{
	const char *Name;
	uint32 V[9];
	uint32 Expected[3];
};

// clang-format off
const SFaceCase s_FaceCases[] = {
	{ "ZO_chaise_02 face 1", { 0xbf800000u, 0xc191999fu, 0xbf8cccccu, 0x3f7ffffeu, 0xc181999fu, 0xbf8cccccu, 0x3f800001u, 0xc191999fu, 0xbf8cccccu }, { 0x00000000u, 0x80000000u, 0xbf800000u } },
	{ "ZO_chaise_02 face 2", { 0x3f7ffffeu, 0xc181999fu, 0xbf8cccccu, 0xbf800000u, 0xc191999fu, 0xbf8cccccu, 0xbf800001u, 0xc181999fu, 0xbf8cccccu }, { 0x00000000u, 0x00000000u, 0xbf800000u } },
};
// clang-format on

void expectBits(const uint32 *expected, const MAXMATH::Matrix3M &m, const std::string &what)
{
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 3; ++j)
			EXPECT_EQ(expected[i * 3 + j], toBits(m.m[i][j])) << what << ", row " << i << ", column " << j;
}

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

// The node matrix of a node at the top of its scene is the program's to the bit, the signs of zero included: the
// position moves the translation of the identity, the rotation matrix multiplies it from the left, the scale multiplies
// the rows, the three nodes whose scale's axis system is turned among them (MAXMATH::applyScale)
TEST(CUTMaxObjectMatrix, TheNodeMatrixIsTheProgramsToTheBit)
{
	for (const SNodeCase &c : s_NodeCases)
		expectBits(c.Node, MAXMATH::applyPRS(MAXMATH::Matrix3M::identity(), point(c.Pos), quat(c.Rot), scaleValue(c.Scale, c.Axis)), c.Name);
}

// The object matrix is the object offset applied to the program's node matrix the same way, without the rotation's
// product for an offset that turns nothing: the program's to the bit on all ten nodes
TEST(CUTMaxObjectMatrix, TheObjectMatrixIsTheProgramsToTheBit)
{
	for (const SNodeCase &c : s_NodeCases)
		expectBits(c.Object,
		    MAXMATH::objectMatrix(matrix(c.Node), point(c.OffPos), quat(c.OffRot), scaleValue(c.OffScale, c.OffAxis)),
		    c.Name);
}

// The inverse of a matrix is the program's to the bit: the cofactors in single precision, the determinant along the
// first column, its reciprocal multiplied in, the translation -T * inv3x3; on twenty matrices, among them the turned
// and scaled matrix of the zorai council hall, where the determinant along the first row is off
TEST(CUTMaxObjectMatrix, TheInverseIsTheProgramsToTheBit)
{
	for (const SInverseCase &c : s_InverseCases)
		expectBits(c.Inverse, MAXMATH::inverseM3(matrix(c.M)), c.Name);
}

// A vertex goes to the local space as the plugin's 32-bit build sends it: each coordinate the dot product of the
// vertex with the matrix in double precision, rounded, then the translation added, rounded; to the bit of the
// reference shapes
TEST(CUTMaxObjectMatrix, AVertexIsTransformedAsThePluginTransformsIt)
{
	for (const SPointCase &c : s_PointCases)
	{
		const NLMISC::CVector v(fromBits(c.V[0]), fromBits(c.V[1]), fromBits(c.V[2]));
		const NLMISC::CVector r = MAXSCENE::pluginTransformPoint(MAXSCENE::pluginMatrix(matrix(c.M)), v);
		EXPECT_EQ(c.Expected[0], toBits(r.x)) << c.Name;
		EXPECT_EQ(c.Expected[1], toBits(r.y)) << c.Name;
		EXPECT_EQ(c.Expected[2], toBits(r.z)) << c.Name;
	}
}

// The normal of a corner turns through the inverse of the matrix as the plugin's 32-bit build turns it (its inverse,
// the plane product, the normalisation); to the bit of the reference shapes
TEST(CUTMaxObjectMatrix, ANormalIsTurnedAsThePluginTurnsIt)
{
	for (const SNormalCase &c : s_NormalCases)
	{
		MAXSCENE::SPluginInverse33 inv;
		MAXSCENE::pluginRows33(MAXSCENE::pluginInverted(MAXSCENE::pluginMatrix(matrix(c.M))), inv);
		const float n[3] = { fromBits(c.N[0]), fromBits(c.N[1]), fromBits(c.N[2]) };
		const NLMISC::CVector r = MAXSCENE::pluginTransformNormal(inv, n);
		EXPECT_EQ(c.Expected[0], toBits(r.x)) << c.Name;
		EXPECT_EQ(c.Expected[1], toBits(r.y)) << c.Name;
		EXPECT_EQ(c.Expected[2], toBits(r.z)) << c.Name;
	}
}

// A matrix whose 3x3 has no inverse (a node flattened to nothing along an axis) gives the identity, without a translation, as
// the matrix class of the plugin does
TEST(CUTMaxObjectMatrix, TheInverseOfAMatrixWithoutOneIsTheIdentity)
{
	MAXMATH::Matrix3M flat = MAXMATH::Matrix3M::identity();
	flat.m[0][1] = 2.f;
	flat.m[1][0] = 0.5f;
	flat.m[3][0] = 3.f;
	const MAXSCENE::SPluginMatrix inverse = MAXSCENE::pluginInverted(MAXSCENE::pluginMatrix(flat));
	EXPECT_FALSE(inverse.hasRot());
	EXPECT_FALSE(inverse.hasTrans());
	NLMISC::CMatrix m;
	MAXSCENE::convertMatrix(m, flat);
	m = m.inverted();
	const NLMISC::CVector columns[4] = { m.getI(), m.getJ(), m.getK(), m.getPos() };
	for (int r = 0; r < 3; ++r)
		for (int c = 0; c < 4; ++c)
		{
			EXPECT_EQ(r == c ? 1.f : 0.f, inverse.a[r][c]) << "row " << r << ", column " << c;
			EXPECT_EQ((&columns[c].x)[r], inverse.a[r][c]) << "row " << r << ", column " << c << ", of NLMISC::CMatrix";
		}
}

// The normal of a face is the program's to the bit, the signs of its zeros included
TEST(CUTMaxObjectMatrix, TheNormalOfAFaceIsTheProgramsToTheBit)
{
	for (const SFaceCase &c : s_FaceCases)
	{
		MESHEVAL::SEvalMesh mesh;
		for (int k = 0; k < 3; ++k)
			mesh.Verts.push_back(MAXMATH::Point3M { fromBits(c.V[k * 3]), fromBits(c.V[k * 3 + 1]), fromBits(c.V[k * 3 + 2]) });
		MESHEVAL::SEvalFace face;
		face.V[0] = 0;
		face.V[1] = 1;
		face.V[2] = 2;
		face.SmGroup = 0;
		face.Flags = 0;
		mesh.Faces.push_back(face);
		std::vector<float> normals;
		MESHBUILD::localCornerNormals(mesh, normals);
		ASSERT_EQ(9u, normals.size());
		for (int k = 0; k < 3; ++k)
			EXPECT_EQ(c.Expected[k], toBits(normals[k])) << c.Name << ", coordinate " << k;
	}
}

#ifdef PMB_CMB_EXPORTER
// The vertices of the collision mesh zo_comm_2_village_c of the brick landscape/ligo/jungle/max/
// zonematerial-jungle-19_village_c.max as the reference holds them, bit for bit
// clang-format off
const uint32 s_CollisionVerts[][3] = {
	{ 0x432108e0u, 0x438802e5u, 0xc095e14bu },
	{ 0x432139f4u, 0x43881f20u, 0xc0891480u },
	{ 0x4321ae99u, 0x43886237u, 0xc0891482u },
	{ 0x431fad1bu, 0x43889a0du, 0xc095e14cu },
	{ 0x431fde2fu, 0x4388b648u, 0xc0891480u },
	{ 0x432052d4u, 0x4388f95fu, 0xc0891480u },
	{ 0x4321d822u, 0x43887a1bu, 0xc0891482u },
	{ 0x43207c5du, 0x43891143u, 0xc0891480u },
	{ 0x431f2149u, 0x4389a81eu, 0xc0891461u },
	{ 0x432333e7u, 0x4387e2f3u, 0xc0891466u },
	{ 0x432272b3u, 0x438b90b0u, 0xc0891462u },
	{ 0x43268551u, 0x4389cb85u, 0xc0891466u },
	{ 0x4325f96fu, 0x43897b10u, 0xc0891466u },
	{ 0x43253522u, 0x43890a27u, 0xc0891466u },
	{ 0x43212303u, 0x438acf9bu, 0xc0891461u },
	{ 0x4321e6d5u, 0x438b403du, 0xc0891461u },
	{ 0x4325a4d3u, 0x4389a029u, 0xc089146bu },
	{ 0x43223d2au, 0x438b1a8fu, 0xc0891468u },
	{ 0x4324e003u, 0x43892f1au, 0xc0891468u },
	{ 0x43217988u, 0x438aaa13u, 0xc0891463u },
	{ 0x4323843cu, 0x438ba8b0u, 0xc0891462u },
	{ 0x43268e16u, 0x438a5699u, 0xc0891464u },
	{ 0x43277938u, 0x438addd7u, 0xc0891464u },
	{ 0x43246f5du, 0x438c2feeu, 0xc0891463u },
	{ 0x431ddb50u, 0x438979ccu, 0xc095e12eu },
	{ 0x431fc231u, 0x4388a62eu, 0xc095e14cu },
	{ 0x43211df6u, 0x43880f06u, 0xc095e14bu },
	{ 0x432304d7u, 0x43873b68u, 0xc095e12eu },
	{ 0x4323f6afu, 0x438cfd06u, 0xc095e12eu },
	{ 0x43292036u, 0x438abea2u, 0xc095e12eu },
};
// clang-format on

// A collision mesh has the vertices of the reference to the bit: the export takes each to the world as the plugin's
// 32-bit build does (MAXSCENE::pluginTransformPoint), where NeL's own float arithmetic puts the y of the vertex 17 a
// float step off (278.20752 for 278.207489). A file of the graphics folder (NEL_GRAPHICS_DIR)
TEST(CUTMaxObjectMatrix, TheVerticesOfACollisionMeshAreTheReferences)
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	if (!graphics || !*graphics)
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const std::string file = NLMISC::CPath::standardizePath(graphics, true) + "landscape/ligo/jungle/max/zonematerial-jungle-19_village_c.max";
	ASSERT_TRUE(NLMISC::CFile::fileExists(file)) << file;
	NLUTPIPELINE::CScratchDir scratch("max_object_matrix_cmb");
	std::string output;
	const int rc = NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, "--ligo \"" + file + "\" \"" + scratch.dir() + "\"", output);
	ASSERT_TRUE(rc == 0 || rc == 3) << output;
	NLMISC::CIFile f;
	ASSERT_TRUE(f.open(scratch.dir() + "zo_comm_2_village_c.cmb")) << output;
	std::vector<NLMISC::CVector> vertices;
	f.serialCont(vertices);
	ASSERT_EQ(sizeof(s_CollisionVerts) / sizeof(s_CollisionVerts[0]), vertices.size());
	for (size_t i = 0; i < vertices.size(); ++i)
	{
		EXPECT_EQ(s_CollisionVerts[i][0], toBits(vertices[i].x)) << "vertex " << i;
		EXPECT_EQ(s_CollisionVerts[i][1], toBits(vertices[i].y)) << "vertex " << i;
		EXPECT_EQ(s_CollisionVerts[i][2], toBits(vertices[i].z)) << "vertex " << i;
	}
}
#endif
