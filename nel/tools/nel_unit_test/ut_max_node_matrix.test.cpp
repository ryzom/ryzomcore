/**
 * \file ut_max_node_matrix.test.cpp
 * \brief The matrix of a node of a .max scene as the modelling program composes it (MAXMATH::composePRS: the scale
 * with its axis system, then the rotation, then the position) and its decomposition (MAXMATH::decompAffine,
 * MAXSCENE::decompMatrix), the two as a pair: against the matrices and their parts the modelling program printed for
 * ten nodes made for it (the values as constants), on the same nodes of the test scene of the .max tools, through the
 * shape build (an object offset, an XForm gizmo, a UVW Map gizmo), and on nodes of the graphics folder against the
 * default transforms of the reference shapes (the values as constants). Always run.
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
#include <nel/misc/quat.h>
#include <nel/misc/uv.h>
#include <nel/misc/vector.h>

#include <nel/3d/mesh.h>
#include <nel/3d/vertex_buffer.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "../3d/pipeline_max_export_shape/max_shape_build.h"
#include "../3d/pipeline_max_export_shape/scene_lib.h"
#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/max_math.h"
#include "../3d/pipeline_max_export_common/max_scene.h"
#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/builtin/i_node.h"
#include "../3d/pipeline_max/builtin/node_impl.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

// ---------------------------------------------------------------------------------------------
// The values the modelling program (version 9) printed for ten nodes a script built, each float as its 32 bits, and
// the values the file it saved stores for them. Every node is a box of 2 x 2 x 2 with its pivot at the middle of its
// floor; its transform has keyframe controllers without a key, so the stored values are their default values.
//   A  turned 120 degrees about (1, 1, 1), scaled (0.6, 1, 1)
//   B  turned the same, then scaled (0.6, 1, 1) along the world axes: stored as the scale (1, 0.6, 1) along axes turned
//      about y, a turned stretch
//   B2 turned 40 degrees about (0.2, -0.1, 0.97), scaled (0.68, 0.679, 1.247) along the world axes, then its rotation
//      set to 5 degrees about (0.3, 0.3, 0.9): a stretch along axes turned about a general axis, two factors close
//   C  turned 90 degrees about z, scaled (-1, 1, 1): a mirror
//   D  a parent turned 30 degrees about x and scaled (1, 2, 0.5); its child at (1, 1, 1), turned 45 degrees about y
//   E  an object offset at (0.5, 0.25, 0.1), turned 40 degrees about z, scaled (2, 1, 0.5)
//   F  an XForm whose gizmo is at (0.2, 0.1, 0.3) (stored with its centre), turned 30 degrees about y, scaled
//      (0.5, 0.4, 0.3)
//   G0, G90  turned 0.3 degrees about z, scaled (1, 1.03, 1) along the world axes, then the rotation set to 0.1 and to
//      90.1 degrees: the doors of the instance groups of the fyros council halls

struct SProgramNode
{
	const char *Name;
	const char *Parent;
	// stored: position, rotation, scale, the rotation of the scale's axis system
	uint32 Pos[3];
	uint32 Rot[4];
	uint32 Scale[3];
	uint32 Axis[4];
	// the transform controller's value (the matrix relative to the parent) and the node matrix, rows 1 to 4
	uint32 Local[12];
	uint32 World[12];
	// the program's parts of its node matrix: rotation, scale, scale rotation, the sign of the determinant
	uint32 PartRot[4];
	uint32 PartScale[3];
	uint32 PartScaleRot[4];
	int Sign;
};

// clang-format off
const SProgramNode s_ProgramNodes[] = {
	{ "case_A_rot_scale", NULL,
		{ 0x41200000, 0x00000000, 0x00000000 }, { 0x3f000000, 0x3f000000, 0x3f000000, 0x3effffff }, { 0x3f19999a, 0x3f800000, 0x3f800000 }, { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 },
		{ 0x00000000, 0x3299999a, 0x3f19999a, 0x3f800000, 0x00000000, 0x33000000, 0x33000000, 0x3f800000, 0x00000000, 0x41200000, 0x00000000, 0x00000000 },
		{ 0x00000000, 0x3299999a, 0x3f19999a, 0x3f800000, 0x00000000, 0x33000000, 0x33000000, 0x3f800000, 0x00000000, 0x41200000, 0x00000000, 0x00000000 },
		{ 0xbf000000, 0xbf000000, 0xbf000000, 0xbf000000 }, { 0x3f19999a, 0x3f800000, 0x3f800000 }, { 0xb3000000, 0xb26ffffe, 0x326fffff, 0x3f7ffffe }, 1 },
	{ "case_B_world_scale", NULL,
		{ 0x41a00000, 0x00000000, 0x00000000 }, { 0x3f000000, 0x3f000000, 0x3f000000, 0x3effffff }, { 0x3f800000, 0x3f19999a, 0x3f800000 }, { 0xb215a900, 0xbeb3ff3c, 0xb2a4d41d, 0x3f6fa89d },
		{ 0x324ccccb, 0xb3000000, 0x3f800000, 0x3f19999a, 0xb24cccca, 0x32fffffe, 0x3299999a, 0x3f800000, 0x33000000, 0x41a00000, 0x00000000, 0x00000000 },
		{ 0x324ccccb, 0xb3000000, 0x3f800000, 0x3f19999a, 0xb24cccca, 0x32fffffe, 0x3299999a, 0x3f800000, 0x33000000, 0x41a00000, 0x00000000, 0x00000000 },
		{ 0x3f000000, 0x3f000000, 0x3f000000, 0x3f000000 }, { 0x3f800000, 0x3f19999a, 0x3f800000 }, { 0xb07fffc2, 0xb2400000, 0xb2f7fffd, 0x3f7fffff }, 1 },
	{ "case_B2_general_axis", NULL,
		{ 0x41c80000, 0x00000000, 0x00000000 }, { 0x3c577a65, 0x3c577a65, 0x3d219bcc, 0x3f7fc1a0 }, { 0x3f2dd2f2, 0x3f2e147b, 0x3f9f9db2 }, { 0xbd9544e5, 0xbcc70a25, 0x3edb8e09, 0x3f666e23 },
		{ 0x3f2d898d, 0xbd5322d3, 0x3c044a94, 0x3d7200a5, 0x3f30085f, 0xbdd23432, 0xbd45dabc, 0xbd4eaff0, 0x3f9e0a74, 0x41c80000, 0x00000000, 0x00000000 },
		{ 0x3f2d898d, 0xbd5322d3, 0x3c044a94, 0x3d7200a5, 0x3f30085f, 0xbdd23432, 0xbd45dabc, 0xbd4eaff0, 0x3f9e0a74, 0x41c80000, 0x00000000, 0x00000000 },
		{ 0x3c577a6b, 0x3c577a63, 0x3d219bce, 0x3f7fc1a0 }, { 0x3f2e147c, 0x3f2dd2f1, 0x3f9f9db2 }, { 0xbd8cbc06, 0x3d0cba83, 0xbeaaa18d, 0x3f709010 }, 1 },
	{ "case_C_mirror", NULL,
		{ 0x41f00000, 0x00000000, 0x00000000 }, { 0x00000000, 0x00000000, 0x3f3504f3, 0x3f3504f3 }, { 0xbf800000, 0x3f800000, 0x3f800000 }, { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 },
		{ 0x80000000, 0x3f800000, 0x80000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x41f00000, 0x00000000, 0x00000000 },
		{ 0x80000000, 0x3f800000, 0x80000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x41f00000, 0x00000000, 0x00000000 },
		{ 0xbf3504f3, 0x3f3504f3, 0x80000000, 0x00000000 }, { 0x3f800000, 0x3f800000, 0x3f800000 }, { 0x80000000, 0x80000000, 0x80000000, 0x3f800000 }, -1 },
	{ "case_D_parent", NULL,
		{ 0x42200000, 0x00000000, 0x00000000 }, { 0x3e8483ee, 0x00000000, 0x00000000, 0x3f7746ea }, { 0x3f800000, 0x40000000, 0x3f000000 }, { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 },
		{ 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3fddb3d7, 0xbf800001, 0x00000000, 0x3e800001, 0x3eddb3d7, 0x42200000, 0x00000000, 0x00000000 },
		{ 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3fddb3d7, 0xbf800001, 0x00000000, 0x3e800001, 0x3eddb3d7, 0x42200000, 0x00000000, 0x00000000 },
		{ 0x3e8483ee, 0x80000000, 0x80000000, 0x3f7746ea }, { 0x3f800000, 0x40000000, 0x3f000000 }, { 0x32800000, 0x80000000, 0x80000000, 0x3f800000 }, 1 },
	{ "case_D_child", "case_D_parent",
		{ 0x3f800000, 0x3f800000, 0x3f800000 }, { 0x00000000, 0x3ec3ef16, 0x00000000, 0x3f6c835e }, { 0x3f800000, 0x3f800000, 0x3f800000 }, { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 },
		{ 0x3f3504f2, 0x00000000, 0x3f3504f4, 0x00000000, 0x3f800000, 0x00000000, 0xbf3504f4, 0x00000000, 0x3f3504f2, 0x3f800000, 0x3f800000, 0x3f800000 },
		{ 0x3f3504f2, 0x3e3504f5, 0x3e9cc471, 0x00000000, 0x3fddb3d7, 0xbf800001, 0xbf3504f4, 0x3e3504f3, 0x3e9cc46f, 0x42240000, 0x3ffdb3d7, 0xbf112616 },
		{ 0x3e74db40, 0x3ebd41f5, 0xbdcad884, 0x3f647444 }, { 0x3effffff, 0x40000000, 0x3f800000 }, { 0xb189d3bd, 0x3ec3ef14, 0x32810079, 0x3f6c835f }, 1 },
	{ "case_E_offset", NULL,
		{ 0x42480000, 0x00000000, 0x00000000 }, { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 }, { 0x3f800000, 0x3f800000, 0x3f800000 }, { 0x80000000, 0x80000000, 0x80000000, 0x3f800000 },
		{ 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42480000, 0x00000000, 0x00000000 },
		{ 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42480000, 0x00000000, 0x00000000 },
		{ 0x80000000, 0x80000000, 0x80000000, 0x3f800000 }, { 0x3f800000, 0x3f800000, 0x3f800000 }, { 0x80000000, 0x80000000, 0x80000000, 0x3f800000 }, 1 },
	{ "case_F_xform", NULL,
		{ 0x42700000, 0x00000000, 0x00000000 }, { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 }, { 0x3f800000, 0x3f800000, 0x3f800000 }, { 0x80000000, 0x80000000, 0x80000000, 0x3f800000 },
		{ 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42700000, 0x00000000, 0x00000000 },
		{ 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42700000, 0x00000000, 0x00000000 },
		{ 0x80000000, 0x80000000, 0x80000000, 0x3f800000 }, { 0x3f800000, 0x3f800000, 0x3f800000 }, { 0x80000000, 0x80000000, 0x80000000, 0x3f800000 }, 1 },
	{ "case_G_door_0", NULL,
		{ 0x428c0000, 0x00000000, 0x00000000 }, { 0x00000000, 0x00000000, 0x3a64c386, 0x3f7ffffa }, { 0x3f800000, 0x3f83d70b, 0x3f800000 }, { 0x00000000, 0x00000000, 0xbb2b9288, 0x3f7fffc6 },
		{ 0x3f7fffef, 0xbaf95a30, 0x00000000, 0x3ad709c2, 0x3f83d6f9, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x428c0000, 0x00000000, 0x00000000 },
		{ 0x3f7fffef, 0xbaf95a30, 0x00000000, 0x3ad709c2, 0x3f83d6f9, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x428c0000, 0x00000000, 0x00000000 },
		{ 0x80000000, 0x80000000, 0x3a64c38c, 0x3f7ffff9 }, { 0x3f7ffffe, 0x3f83d70b, 0x3f800000 }, { 0x80000000, 0x80000000, 0xbb2b9268, 0x3f7fffc6 }, 1 },
	{ "case_G_door_90", NULL,
		{ 0x42a00000, 0x00000000, 0x00000000 }, { 0x00000000, 0x00000000, 0x3f352d5f, 0x3f34dc7e }, { 0x3f800000, 0x3f83d70b, 0x3f800000 }, { 0x00000000, 0x00000000, 0xbb2b9288, 0x3f7fffc6 },
		{ 0xbaf95aae, 0xbf7ffff0, 0x00000000, 0x3f83d6f9, 0xbad70a48, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42a00000, 0x00000000, 0x00000000 },
		{ 0xbaf95aae, 0xbf7ffff0, 0x00000000, 0x3f83d6f9, 0xbad70a48, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42a00000, 0x00000000, 0x00000000 },
		{ 0x80000000, 0x80000000, 0x3f352d5f, 0x3f34dc7e }, { 0x3f800000, 0x3f83d70b, 0x3f800000 }, { 0x80000000, 0x80000000, 0xbb2b927f, 0x3f7fffc5 }, 1 },
};

// E: the stored object offset (position, rotation, scale, axis), the offset matrix the program printed (its object
// matrix times the inverse of its node matrix) and its object matrix
const uint32 s_OffsetPos[3] = { 0x3f000000, 0x3e800000, 0x3dcccccd };
const uint32 s_OffsetRot[4] = { 0x00000000, 0x00000000, 0x3eaf1d43, 0x3f708fb2 };
const uint32 s_OffsetScale[3] = { 0x40000000, 0x3f800000, 0x3f000000 };
const uint32 s_OffsetAxis[4] = { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 };
const uint32 s_OffsetMatrix[12] = { 0x3fc41b7d, 0xbfa48dbb, 0x00000000, 0x3f248dbb, 0x3f441b7d, 0x00000000, 0x00000000, 0x00000000, 0x3f000000, 0x3f000000, 0x3e800000, 0x3dcccccd };
const uint32 s_ObjectMatrix[12] = { 0x3fc41b7d, 0xbfa48dbb, 0x00000000, 0x3f248dbb, 0x3f441b7d, 0x00000000, 0x00000000, 0x00000000, 0x3f000000, 0x424a0000, 0x3e800000, 0x3dcccccd };
// F: the stored values of the XForm's gizmo (its rotation controller is an Euler one: the quat as the library makes
// it of the angles) and the value of the gizmo's controller the program printed
const uint32 s_GizmoPos[3] = { 0x3ea57b24, 0x3dcccccd, 0x3e23a49a };
const uint32 s_GizmoRot[4] = { 0x00000000, 0xbe8483ef, 0x00000000, 0x3f7746ea };
const uint32 s_GizmoScale[3] = { 0x3f000000, 0x3ecccccd, 0x3e99999a };
const uint32 s_GizmoAxis[4] = { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 };
const uint32 s_GizmoMatrix[12] = { 0x3eddb3d7, 0x00000000, 0xbe800001, 0x00000000, 0x3ecccccd, 0x00000000, 0x3e19999b, 0x00000000, 0x3e850581, 0x3ea57b24, 0x3dcccccd, 0x3e23a49a };
// E and F: the vertices of the box after the offset and after the XForm, in the world, as the program printed them
// (the node of E is at (50, 0, 0), that of F at (60, 0, 0), neither turned nor scaled)
const uint32 s_OffsetWorldVertices[24] = { 0x42414ced, 0x3f44fff9, 0x3dcccccd, 0x424d8ea5, 0xbfe69b7a, 0x3dcccccd, 0x4246715b, 0x40134dbd, 0x3dcccccd, 0x4252b313, 0xbe89fff2, 0x3dcccccd, 0x42414ced, 0x3f44fff9, 0x3f8ccccd, 0x424d8ea5, 0xbfe69b7a, 0x3f8ccccd, 0x4246715b, 0x40134dbd, 0x3f8ccccd, 0x4252b313, 0xbe89fff2, 0x3f8ccccd };
const uint32 s_XFormWorldVertices[24] = { 0x426f8f8f, 0xbe99999a, 0x3ed1d24e, 0x4273065e, 0xbe99999a, 0xbdb8b6d0, 0x426f8f8f, 0x3f000000, 0x3ed1d24e, 0x4273065e, 0x3f000000, 0xbdb8b6d0, 0x4270c2c2, 0xbe99999a, 0x3f6deea8, 0x42743991, 0xbe99999a, 0x3edbdd4e, 0x4270c2c2, 0x3f000000, 0x3f6deea8, 0x42743991, 0x3f000000, 0x3edbdd4e };

// The test scene of the .max tools (nel/tools/3d/pipeline_max/test_scene) holds the same ten nodes, at other places,
// and a few more: a UVW Map whose gizmo is turned 30 degrees about z and scaled (2, 1, 1) (xf_uvwmap), a collision
// mesh turned 90 degrees about y and scaled (1, 1.24, 1.24) as the collision mesh of the zorai council hall
// (col_rs), a PACS box turned 30 degrees about z and scaled (1.5, 1, 1) (pacs_box_rs). The node matrices the program
// printed for them in the listing of the scene's script (rows 1 to 4):
struct SSceneNodeMatrix
{
	const char *Name;
	uint32 World[12];
};
const SSceneNodeMatrix s_SceneNodeMatrices[] = {
	{ "case_A_rot_scale", { 0x00000000, 0x3299999a, 0x3f19999a, 0x3f800000, 0x00000000, 0x33000000, 0x33000000, 0x3f800000, 0x00000000, 0x41200000, 0xc1a00000, 0x00000000 } },
	{ "case_B_world_scale", { 0x324ccccb, 0xb3000000, 0x3f800000, 0x3f19999a, 0xb24cccca, 0x32fffffe, 0x3299999a, 0x3f800000, 0x33000000, 0x41a00000, 0xc1a00000, 0x00000000 } },
	{ "case_B2_general_axis", { 0x3f2d898d, 0xbd5322d3, 0x3c044a94, 0x3d7200a5, 0x3f30085f, 0xbdd23432, 0xbd45dabc, 0xbd4eaff0, 0x3f9e0a74, 0x41c80000, 0xc1a00000, 0x00000000 } },
	{ "case_C_mirror", { 0x80000000, 0x3f800000, 0x80000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x41f00000, 0xc1a00000, 0x00000000 } },
	{ "case_D_parent", { 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3fddb3d7, 0xbf800001, 0x00000000, 0x3e800001, 0x3eddb3d7, 0x42200000, 0xc1a00000, 0x00000000 } },
	{ "case_D_child", { 0x3f3504f2, 0x3e3504f5, 0x3e9cc471, 0x00000000, 0x3fddb3d7, 0xbf800001, 0xbf3504f4, 0x3e3504f3, 0x3e9cc46f, 0x42240000, 0xc19024c3, 0xbf112616 } },
	{ "case_E_offset", { 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42480000, 0xc1a00000, 0x00000000 } },
	{ "case_F_xform", { 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42700000, 0xc1a00000, 0x00000000 } },
	{ "case_G_door_0", { 0x3f7fffef, 0xbaf95a30, 0x00000000, 0x3ad709c2, 0x3f83d6f9, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x428c0000, 0xc1a00000, 0x00000000 } },
	{ "case_G_door_90", { 0xbaf95aae, 0xbf7ffff0, 0x00000000, 0x3f83d6f9, 0xbad70a48, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42a00000, 0xc1a00000, 0x00000000 } },
	{ "xf_uvwmap", { 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42740000, 0x41200000, 0x00000000 } },
	{ "col_rs", { 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x3f9eb852, 0x00000000, 0xbf9eb852, 0x00000000, 0x00000000, 0x42800000, 0x41200000, 0x00000000 } },
	{ "pacs_box_rs", { 0x3fa646e1, 0xbf400002, 0x00000000, 0x3f000001, 0x3f5db3d7, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x42880000, 0x41200000, 0x00000000 } },
};

// The default transform (position, rotation, scale) of the shape of each of the ten nodes, as the reference exporter
// plugin wrote it in the program from the test scene (the reference export the scene's script makes beside the file;
// it is not in the repository)
struct SDefaultTransform
{
	const char *Name;
	uint32 Pos[3];
	uint32 Rot[4];
	uint32 Scale[3];
};
const SDefaultTransform s_SceneReferenceDefaults[] = {
	{ "case_A_rot_scale", { 0x41200000, 0xc1a00000, 0x00000000 }, { 0xbf000000, 0xbf000000, 0xbf000000, 0x3f000000 }, { 0x3f19999a, 0x3f800000, 0x3f800000 } },
	{ "case_B_world_scale", { 0x41a00000, 0xc1a00000, 0x00000000 }, { 0x3f000000, 0x3f000000, 0x3f000000, 0xbf000000 }, { 0x3f800000, 0x3f19999a, 0x3f800000 } },
	{ "case_B2_general_axis", { 0x41c80000, 0xc1a00000, 0x00000000 }, { 0x3c577a6b, 0x3c577a63, 0x3d219bce, 0xbf7fc1a0 }, { 0x3f2e0778, 0x3f3148da, 0x3f9de93f } },
	{ "case_C_mirror", { 0x41f00000, 0xc1a00000, 0x00000000 }, { 0xbf3504f3, 0x3f3504f3, 0x80000000, 0x80000000 }, { 0xbf800000, 0xbf800000, 0xbf800000 } },
	{ "case_D_parent", { 0x42200000, 0xc1a00000, 0x00000000 }, { 0x3e8483ee, 0x80000000, 0x80000000, 0xbf7746ea }, { 0x3f800000, 0x40000000, 0x3f000000 } },
	{ "case_D_child", { 0x3f800000, 0x3f7ffff8, 0x3f7fffe0 }, { 0x80000000, 0x3ec3ef16, 0x80000000, 0xbf6c835e }, { 0x3f800000, 0x3f800000, 0x3f800000 } },
	{ "case_E_offset", { 0x42480000, 0xc1a00000, 0x00000000 }, { 0x80000000, 0x80000000, 0x80000000, 0xbf800000 }, { 0x3f800000, 0x3f800000, 0x3f800000 } },
	{ "case_F_xform", { 0x42700000, 0xc1a00000, 0x00000000 }, { 0x80000000, 0x80000000, 0x80000000, 0xbf800000 }, { 0x3f800000, 0x3f800000, 0x3f800000 } },
	{ "case_G_door_0", { 0x428c0000, 0xc1a00000, 0x00000000 }, { 0x80000000, 0x80000000, 0x3a64c38c, 0xbf7ffff9 }, { 0x3f800006, 0x3f83d705, 0x3f800000 } },
	{ "case_G_door_90", { 0x42a00000, 0xc1a00000, 0x00000000 }, { 0x80000000, 0x80000000, 0x3f352d5f, 0xbf34dc7e }, { 0x3f800007, 0x3f83d705, 0x3f800000 } },
};

// The texture coordinates the reference exporter plugin wrote for the box of xf_uvwmap (1 x 1 x 1, its pivot at the
// middle of its floor; the map is planar along z, so a corner's coordinates follow its x and y): x, y, u, v
const float s_UvwMapReference[4][4] = {
	{ -0.5f, -0.5f, 0.841165f, 0.31717f },
	{ -0.5f, 0.5f, 0.591415f, 1.18233f },
	{ 0.5f, 0.5f, 0.158835f, 0.68283f },
	{ 0.5f, -0.5f, 0.408585f, -0.18233f },
};

// Nodes of the graphics folder (all at the top of their scene) whose scale's axis system is turned about a general
// axis, where the pair the modelling program has and the composition with the rotation first paired with the rows of
// the matrix copied into the decomposition give different decomposed scales: the stored values, and the default
// transform of the node's shape in the shapes of the client (two sets: an older client, the current one)
struct SCorpusNode
{
	const char *File;
	const char *Name;
	uint32 Pos[3];
	uint32 Rot[4];
	uint32 Scale[3];
	uint32 Axis[4];
	SDefaultTransform Reference[2];
};
const SCorpusNode s_CorpusNodes[] = {
	{ "stuff/matis/decors/constructions/ma_serre.max", "MA_serre_PalmA07",
		{ 0xc0d8a454, 0x4229b410, 0x405ba2de }, { 0xbd0cc5fe, 0x3cc18072, 0xbdb256ea, 0x3f7ecdd3 }, { 0x3f2e2651, 0x3f2dea36, 0x3f9fac42 }, { 0xbc1b4e51, 0x3b5f0731, 0x3ead0395, 0x3f70ed5a },
		{ { "older client", { 0xc0d8a454, 0x4229b410, 0x405ba2de }, { 0xbd0cc5fc, 0x3cc18071, 0xbdb256eb, 0xbf7ecdd2 }, { 0x3f2e141d, 0x3f2e0b87, 0x3f9fa4b3 } },
		  { "current client", { 0xc0d8a454, 0x4229b410, 0x405ba2de }, { 0xbd0cc5fc, 0x3cc1806f, 0xbdb256e8, 0xbf7ecdd2 }, { 0x3f2e141c, 0x3f2e0b85, 0x3f9fa4b3 } } } },
	{ "stuff/fyros/decors/constructions/fy_cn_hall_reunion_vitrine/fy_hall_reunion.max", "appart_Feu02",
		{ 0x46a54bf5, 0xc3d85dbf, 0xc042acf8 }, { 0xbe12288a, 0x3e4f073b, 0xbec2a6dc, 0x3f6424e6 }, { 0x3f7b55d8, 0x3f8dec1a, 0x3f21bbea }, { 0x3b698e25, 0xbcb649e8, 0xbc109592, 0x3f7fecce },
		{ { "older client", { 0x46a54bf5, 0xc3d85dbf, 0xc042acf8 }, { 0xbe122889, 0x3e4f073c, 0xbec2a6dc, 0xbf6424e4 }, { 0x3f7b2b35, 0x3f8de9f4, 0x3f21eadd } },
		  { "current client", { 0x46a54bf5, 0xc3d85dbf, 0xc042acf8 }, { 0xbe122889, 0x3e4f073a, 0xbec2a6dc, 0xbf6424e5 }, { 0x3f7b2b33, 0x3f8de9f2, 0x3f21eade } } } },
	{ "stuff/fyros/decors/constructions/fy_cn_taverne_clusterized.max", "palme_type_C3",
		{ 0x40628780, 0xc0dc1d94, 0xc124dc0d }, { 0x3a40e4bd, 0xbd078434, 0xbf78ec28, 0x3e6cb474 }, { 0x3e8e06a6, 0x3e8e06ac, 0x3ea3cb37 }, { 0x3cfa947e, 0x3c4eed45, 0x3e0ab1fa, 0x3f7d7fda },
		{ { "older client", { 0x40628780, 0xc0dc1d94, 0xc124dc0d }, { 0x3a40e4d2, 0xbd078434, 0xbf78ec28, 0xbe6cb477 }, { 0x3e8e0836, 0x3e8e1d80, 0x3ea3b2d2 } },
		  { "current client", { 0x40628780, 0xc0dc1d94, 0xc124dc0d }, { 0x3a40e4b5, 0xbd078434, 0xbf78ec28, 0xbe6cb474 }, { 0x3e8e0836, 0x3e8e1d7f, 0x3ea3b2d4 } } } },
};
// clang-format on

float fromBits(uint32 bits)
{
	float f;
	memcpy(&f, &bits, sizeof(f));
	return f;
}

MAXMATH::Point3M point(const uint32 *v)
{
	MAXMATH::Point3M p;
	p.x = fromBits(v[0]);
	p.y = fromBits(v[1]);
	p.z = fromBits(v[2]);
	return p;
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

const SProgramNode *programNode(const char *name)
{
	for (const SProgramNode &n : s_ProgramNodes)
		if (std::string(n.Name) == name)
			return &n;
	return NULL;
}

MAXMATH::Matrix3M composedLocal(const SProgramNode &n)
{
	return MAXMATH::composePRS(point(n.Pos), quat(n.Rot), scaleValue(n.Scale, n.Axis));
}

/// The largest difference of two matrices in units in the last place of a float: of the largest entry of b's 3x3 for
/// the 3x3, of the largest entry of b's translation for the translation
double ulps(const MAXMATH::Matrix3M &a, const MAXMATH::Matrix3M &b)
{
	double worst = 0.0;
	for (int part = 0; part < 2; ++part)
	{
		const int first = part ? 3 : 0;
		const int last = part ? 4 : 3;
		double big = 0.0, diff = 0.0;
		for (int i = first; i < last; ++i)
		{
			for (int j = 0; j < 3; ++j)
			{
				big = std::max(big, (double)fabs(b.m[i][j]));
				diff = std::max(diff, fabs((double)a.m[i][j] - (double)b.m[i][j]));
			}
		}
		if (diff > 0.0)
			worst = std::max(worst, diff / (std::max(big, 1.0e-30) * FLT_EPSILON));
	}
	return worst;
}

/// The rows of the rotation matrix quatToMatrix3 makes of a quat, in double precision, of the quat normalised
void rotationRows(const MAXMATH::QuatM &q, double r[3][3])
{
	double x = q.x, y = q.y, z = q.z, w = q.w;
	const double n = sqrt(x * x + y * y + z * z + w * w);
	x /= n;
	y /= n;
	z /= n;
	w /= n;
	r[0][0] = 1.0 - 2.0 * (y * y + z * z);
	r[0][1] = 2.0 * (x * y - w * z);
	r[0][2] = 2.0 * (x * z + w * y);
	r[1][0] = 2.0 * (x * y + w * z);
	r[1][1] = 1.0 - 2.0 * (x * x + z * z);
	r[1][2] = 2.0 * (y * z - w * x);
	r[2][0] = 2.0 * (x * z - w * y);
	r[2][1] = 2.0 * (y * z + w * x);
	r[2][2] = 1.0 - 2.0 * (x * x + y * y);
}

/// sign * the diagonal of Inverse(srtm) * stm * srtm: the scale decompMatrix makes of a stretch k along the axes of u
/// (the scale a stored scale value stands for, its axis system turned or not)
NLMISC::CVectorD stretchDiagonal(const MAXMATH::QuatM &u, const MAXMATH::Point3M &k, double sign)
{
	double r[3][3];
	rotationRows(u, r);
	const double kk[3] = { k.x, k.y, k.z };
	double d[3];
	for (int i = 0; i < 3; ++i)
		d[i] = sign * (kk[0] * r[0][i] * r[0][i] + kk[1] * r[1][i] * r[1][i] + kk[2] * r[2][i] * r[2][i]);
	return NLMISC::CVectorD(d[0], d[1], d[2]);
}

/// The largest difference of the parts recomposed scale first (Inverse(srtm) * stm * srtm * rtm * ftm, in double
/// precision) and the 3x3 of a matrix, relative to the largest entry of that 3x3
double recomposedDistance(const MAXMATH::AffinePartsM &parts, const MAXMATH::Matrix3M &m)
{
	double u[3][3], q[3][3], s[3][3];
	rotationRows(parts.u, u);
	rotationRows(parts.q, q);
	const double k[3] = { parts.k.x, parts.k.y, parts.k.z };
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			s[i][j] = u[0][i] * k[0] * u[0][j] + u[1][i] * k[1] * u[1][j] + u[2][i] * k[2] * u[2][j];
	double big = 0.0, diff = 0.0;
	for (int i = 0; i < 3; ++i)
	{
		for (int j = 0; j < 3; ++j)
		{
			const double r = parts.f * (s[i][0] * q[0][j] + s[i][1] * q[1][j] + s[i][2] * q[2][j]);
			big = std::max(big, (double)fabs(m.m[i][j]));
			diff = std::max(diff, fabs(r - m.m[i][j]));
		}
	}
	return diff / std::max(big, 1.0e-30);
}

/// The largest difference of the components of two quats, whichever of their signs (q and -q are one rotation)
double quatDistance(double ax, double ay, double az, double aw, double bx, double by, double bz, double bw)
{
	const double same = std::max(std::max(fabs(ax - bx), fabs(ay - by)), std::max(fabs(az - bz), fabs(aw - bw)));
	const double other = std::max(std::max(fabs(ax + bx), fabs(ay + by)), std::max(fabs(az + bz), fabs(aw + bw)));
	return std::min(same, other);
}

double quatDistance(const MAXMATH::QuatM &a, const MAXMATH::QuatM &b)
{
	return quatDistance(a.x, a.y, a.z, a.w, b.x, b.y, b.z, b.w);
}

/// The largest difference of the components of two vectors relative to the components of b
double relativeDistance(const NLMISC::CVector &a, const NLMISC::CVectorD &b)
{
	return std::max(std::max(fabs(a.x - b.x) / fabs(b.x), fabs(a.y - b.y) / fabs(b.y)), fabs(a.z - b.z) / fabs(b.z));
}

/// Whether no two of three scale factors are within 1e-4 of each other (relative): else the matrix does not fix the
/// axes of the stretch in the plane of the two that are equal, and their rotation is whatever the rounding gives
bool distinctFactors(const MAXMATH::Point3M &k)
{
	const double f[3] = { k.x, k.y, k.z };
	for (int i = 0; i < 3; ++i)
		for (int j = i + 1; j < 3; ++j)
			if (fabs(f[i] - f[j]) <= 1.0e-4 * std::max(fabs(f[i]), fabs(f[j])))
				return false;
	return true;
}

void freeLoaded(PMAXLOAD::SLoadedMax &lm)
{
	delete lm.Scene;
	delete lm.Cd;
	delete lm.Dll;
	lm = PMAXLOAD::SLoadedMax();
}

INode *findNode(const PMAXLOAD::SLoadedMax &lm, const std::string &name)
{
	CSceneClassContainer *container = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (node && SCENELIB::nodeName(*node) == name)
			return node;
	}
	return NULL;
}

/// The positions and the first texture coordinates of the vertex buffer of a built mesh
bool meshVertices(const MAXSHAPE::SBuiltShape &shape, std::vector<NLMISC::CVector> &positions, std::vector<NLMISC::CUV> &uvs)
{
	const NL3D::CMesh *mesh = dynamic_cast<const NL3D::CMesh *>((const NL3D::IShape *)shape.Shape);
	if (!mesh)
		return false;
	const NL3D::CVertexBuffer &vb = mesh->getMeshGeom().getVertexBuffer();
	NL3D::CVertexBufferRead vba;
	vb.lock(vba);
	const bool hasUv = (vb.getVertexFormat() & NL3D::CVertexBuffer::TexCoord0Flag) != 0;
	for (uint32 i = 0; i < vb.getNumVertices(); ++i)
	{
		positions.push_back(*vba.getVertexCoordPointer(i));
		if (hasUv)
			uvs.push_back(*vba.getTexCoordPointer(i, 0));
	}
	return true;
}

/// Whether each position of a has one of b within tolerance, and each of b one of a; the largest such distance
float setDistance(const std::vector<NLMISC::CVector> &a, const std::vector<NLMISC::CVector> &b)
{
	float worst = 0.f;
	for (int pass = 0; pass < 2; ++pass)
	{
		const std::vector<NLMISC::CVector> &from = pass ? b : a;
		const std::vector<NLMISC::CVector> &to = pass ? a : b;
		for (size_t i = 0; i < from.size(); ++i)
		{
			float best = 1e30f;
			for (size_t k = 0; k < to.size(); ++k)
				best = std::min(best, (from[i] - to[k]).norm());
			worst = std::max(worst, best);
		}
	}
	return worst;
}

/// The vertices the program printed in the world, moved into the space of their node (which is not turned or scaled)
std::vector<NLMISC::CVector> nodeSpaceVertices(const uint32 *world, const NLMISC::CVector &nodePos)
{
	std::vector<NLMISC::CVector> res;
	for (uint v = 0; v < 8; ++v)
		res.push_back(NLMISC::CVector(fromBits(world[v * 3]), fromBits(world[v * 3 + 1]), fromBits(world[v * 3 + 2])) - nodePos);
	return res;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The pair against the program's own values

// composePRS gives the matrices the program gives, to a few units in the last place: the matrix of a node relative to
// its parent, its node matrix (that of a child through its parent's), an object offset and the object matrix through
// it, and the value of an XForm gizmo's controller. Composed the other way (the rotation first), each case whose
// rotation and scale do not commute is off by 0.00005 (G0) to 2 (C).
TEST(CUTMaxNodeMatrix, TheMatricesAreComposedAsTheModellingProgramComposesThem)
{
	for (const SProgramNode &n : s_ProgramNodes)
	{
		SCOPED_TRACE(n.Name);
		const MAXMATH::Matrix3M local = composedLocal(n);
		EXPECT_LE(ulps(local, matrix(n.Local)), 4.0) << "the matrix relative to the parent";
		MAXMATH::Matrix3M world = local;
		if (n.Parent)
		{
			const SProgramNode *parent = programNode(n.Parent);
			ASSERT_TRUE(parent);
			world = local * composedLocal(*parent);
		}
		EXPECT_LE(ulps(world, matrix(n.World)), 4.0) << "the node matrix";
	}
	const MAXMATH::Matrix3M offset = MAXMATH::composePRS(point(s_OffsetPos), quat(s_OffsetRot), scaleValue(s_OffsetScale, s_OffsetAxis));
	EXPECT_LE(ulps(offset, matrix(s_OffsetMatrix)), 4.0) << "the object offset";
	EXPECT_LE(ulps(offset * composedLocal(*programNode("case_E_offset")), matrix(s_ObjectMatrix)), 4.0) << "the object matrix";
	const MAXMATH::Matrix3M gizmo = MAXMATH::composePRS(point(s_GizmoPos), quat(s_GizmoRot), scaleValue(s_GizmoScale, s_GizmoAxis));
	EXPECT_LE(ulps(gizmo, matrix(s_GizmoMatrix)), 4.0) << "the XForm gizmo";
}

// decompAffine gives the parts the program gives of its own node matrices: the rotation, the sign, the parts
// recomposing the matrix scale first, and decompMatrix the scale the program's parts stand for. Where the three scale
// factors differ, the factors and the rotation of the scale's axis system are the program's too. Where two of them are
// equal, the matrix does not fix that rotation in their plane (the program gives the identity, a port in double
// precision a turn of 45 degrees on the rounding): there the decomposed scale and the recomposed matrix are compared,
// never the rotation of the axis system. No output stores it: it only turns the stretch whose diagonal decompMatrix
// takes (and the instance group export likewise).
TEST(CUTMaxNodeMatrix, TheDecompositionGivesThePartsTheModellingProgramGivesOfItsMatrices)
{
	for (const SProgramNode &n : s_ProgramNodes)
	{
		SCOPED_TRACE(n.Name);
		const MAXMATH::Matrix3M m = matrix(n.World);
		MAXMATH::AffinePartsM parts;
		MAXMATH::decompAffine(m, parts);
		EXPECT_EQ(m.m[3][0], parts.t.x);
		EXPECT_EQ(m.m[3][1], parts.t.y);
		EXPECT_EQ(m.m[3][2], parts.t.z);
		EXPECT_EQ((float)n.Sign, parts.f) << "the sign of the determinant";
		EXPECT_LE(quatDistance(parts.q, quat(n.PartRot)), 1.0e-6) << "the rotation";
		EXPECT_LE(recomposedDistance(parts, m), 1.0e-6) << "the parts recompose the matrix, the scale first";
		NLMISC::CVector scale, pos;
		NLMISC::CQuat rot;
		MAXSCENE::decompMatrix(scale, rot, pos, m);
		const MAXMATH::QuatM pr = quat(n.PartRot);
		EXPECT_LE(relativeDistance(scale, stretchDiagonal(quat(n.PartScaleRot), point(n.PartScale), n.Sign)), 1.0e-6) << "the decomposed scale";
		EXPECT_LE(quatDistance(rot.x, rot.y, rot.z, rot.w, pr.x, pr.y, pr.z, -pr.w), 1.0e-6) << "the decomposed rotation";
		if (!distinctFactors(point(n.PartScale)))
			continue;
		const MAXMATH::Point3M k = point(n.PartScale);
		EXPECT_LE(relativeDistance(NLMISC::CVector(parts.k.x, parts.k.y, parts.k.z), NLMISC::CVectorD(k.x, k.y, k.z)), 1.0e-6) << "the scale factors";
		EXPECT_LE(quatDistance(parts.u, quat(n.PartScaleRot)), 1.0e-3) << "the rotation of the scale's axis system";
	}
}

namespace {

/// A position, rotation and scale with its axis system: decompMatrix(composePRS(...)) must give back the position, the
/// rotation and the diagonal of the stretch
struct SStored
{
	MAXMATH::Point3M Pos;
	MAXMATH::QuatM Rot;
	MAXMATH::ScaleValueM Scale;
};

MAXMATH::QuatM axisAngle(double x, double y, double z, double degrees)
{
	const double n = sqrt(x * x + y * y + z * z);
	const double h = degrees * 3.14159265358979323846 / 360.0;
	MAXMATH::QuatM q;
	q.x = (float)(x / n * sin(h));
	q.y = (float)(y / n * sin(h));
	q.z = (float)(z / n * sin(h));
	q.w = (float)cos(h);
	return q;
}

void expectStoredValuesBack(const SStored &s)
{
	NLMISC::CVector scale, pos;
	NLMISC::CQuat rot;
	MAXSCENE::decompMatrix(scale, rot, pos, MAXMATH::composePRS(s.Pos, s.Rot, s.Scale));
	EXPECT_EQ(s.Pos.x, pos.x);
	EXPECT_EQ(s.Pos.y, pos.y);
	EXPECT_EQ(s.Pos.z, pos.z);
	const double n = sqrt((double)s.Rot.x * s.Rot.x + (double)s.Rot.y * s.Rot.y + (double)s.Rot.z * s.Rot.z + (double)s.Rot.w * s.Rot.w);
	EXPECT_LE(quatDistance(rot.x, rot.y, rot.z, rot.w, s.Rot.x / n, s.Rot.y / n, s.Rot.z / n, -s.Rot.w / n), 2.0e-6) << "the rotation";
	EXPECT_LE(relativeDistance(scale, stretchDiagonal(s.Scale.q, s.Scale.s, 1.0)), 2.0e-6) << "the scale";
}

} // namespace

// The decomposition of a composed matrix gives back what it was composed of, for a scale with positive factors: the
// position, the rotation (as a NeL rotation: x, y, z, -w) and the diagonal of the stretch (the scale itself where its
// axis system is not turned). So the default transform of a node (decompMatrix of its local matrix) stands for its
// matrix wherever the stretch is along the node's axes, as the basis of the levels of a LOD list takes it
// (MESHBUILD::lodNodeBasis). The nodes of the program, then 64 made of a fixed sequence of numbers: turned about any
// axis, scaled 0.3 to 3, half of them with a turned axis system. Composed with the rotation first and decomposed with
// the rows of the matrix copied, a stretch along axes turned about a general axis comes back with another diagonal
// (B2 and half of the made ones); with one of the pair alone, every case whose rotation and scale do not commute does.
TEST(CUTMaxNodeMatrix, TheDecompositionOfAComposedMatrixGivesItsStoredValuesBack)
{
	for (const SProgramNode &n : s_ProgramNodes)
	{
		if (n.Sign < 0)
			continue; // the mirror: below
		SCOPED_TRACE(n.Name);
		SStored s;
		s.Pos = point(n.Pos);
		s.Rot = quat(n.Rot);
		s.Scale = scaleValue(n.Scale, n.Axis);
		expectStoredValuesBack(s);
	}
	uint32 seed = 12345;
	auto next = [&seed]() {
		seed = seed * 1664525u + 1013904223u;
		return (double)(seed >> 8) / (double)(1u << 24);
	};
	for (int c = 0; c < 64; ++c)
	{
		SCOPED_TRACE(c);
		SStored s;
		s.Pos.x = (float)(next() * 200.0 - 100.0);
		s.Pos.y = (float)(next() * 200.0 - 100.0);
		s.Pos.z = (float)(next() * 200.0 - 100.0);
		double v[8];
		for (int i = 0; i < 8; ++i)
			v[i] = next();
		s.Rot = axisAngle(v[0] - 0.5, v[1] - 0.5, v[2] - 0.5, v[3] * 180.0);
		s.Scale.s.x = (float)(0.3 + v[4] * 2.7);
		s.Scale.s.y = (float)(0.3 + v[5] * 2.7);
		s.Scale.s.z = (float)(0.3 + v[6] * 2.7);
		if (c % 2)
		{
			const double a = next(), b = next(), d = next();
			s.Scale.q = axisAngle(a - 0.5, b - 0.5, d - 0.5, v[7] * 90.0);
		}
		else
		{
			s.Scale.q = axisAngle(0, 0, 1, 0);
		}
		expectStoredValuesBack(s);
	}
	// a mirror decomposes as the reference shape of the program's node C has it: the three factors negative and the
	// rotation turned 180 degrees
	const SProgramNode &c = *programNode("case_C_mirror");
	NLMISC::CVector scale, pos;
	NLMISC::CQuat rot;
	MAXSCENE::decompMatrix(scale, rot, pos, composedLocal(c));
	EXPECT_LE(relativeDistance(scale, NLMISC::CVectorD(-1, -1, -1)), 1.0e-6);
	EXPECT_LE(quatDistance(rot.x, rot.y, rot.z, rot.w, -0.70710677, 0.70710677, 0, 0), 1.0e-6);
}

// ---------------------------------------------------------------------------------------------
// The test scene of the .max tools

// The ten nodes, the UVW Map node, the turned and scaled collision mesh and PACS box of the test scene, read and
// composed as the exports read them (getNodeTM): the node matrices the program printed for them, that of the child
// through its parent; and the default transform of each shape of the ten (decompMatrix of the node's local matrix)
// is the one the reference exporter plugin wrote of the same scene.
TEST(CUTMaxNodeMatrix, TheNodesOfTheTestSceneAreWhereTheModellingProgramHasThem)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	SCENELIB::SNodeTMCache cache;
	for (const SSceneNodeMatrix &n : s_SceneNodeMatrices)
	{
		SCOPED_TRACE(n.Name);
		INode *node = findNode(lm, n.Name);
		ASSERT_TRUE(node) << n.Name << ": not in the test scene";
		EXPECT_LE(ulps(MAXSCENE::getNodeTM(node, cache), matrix(n.World)), 4.0) << "the node matrix";
	}
	for (const SDefaultTransform &d : s_SceneReferenceDefaults)
	{
		SCOPED_TRACE(d.Name);
		INode *node = findNode(lm, d.Name);
		ASSERT_TRUE(node) << d.Name << ": not in the test scene";
		NLMISC::CVector scale, pos;
		NLMISC::CQuat rot;
		MAXSCENE::decompMatrix(scale, rot, pos, MAXSCENE::getLocalMatrix(*node, cache));
		const MAXMATH::Point3M rp = point(d.Pos);
		const MAXMATH::QuatM rr = quat(d.Rot);
		const MAXMATH::Point3M rs = point(d.Scale);
		EXPECT_LE((pos - NLMISC::CVector(rp.x, rp.y, rp.z)).norm(), 1.0e-5f) << "the position";
		EXPECT_LE(quatDistance(rot.x, rot.y, rot.z, rot.w, rr.x, rr.y, rr.z, rr.w), 2.0e-6) << "the rotation";
		EXPECT_LE(relativeDistance(scale, NLMISC::CVectorD(rs.x, rs.y, rs.z)), 2.0e-6) << "the scale";
	}
	freeLoaded(lm);
}

// Through the shape build: the box of E after its object offset and the box of F after its XForm, in the space of
// their nodes, are where the program put them; the texture coordinates of the box of xf_uvwmap after its UVW Map are
// those the reference exporter plugin wrote. With the offset, the gizmo or the map's gizmo composed with the rotation
// first, the boxes are off by up to 0.9 and the coordinates by up to 0.6.
TEST(CUTMaxNodeMatrix, AnObjectOffsetAnXFormAndAUvwMapPlaceTheMeshAsTheModellingProgramDoes)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	MAXSHAPE::SSceneBuildOptions options;
	const char *names[3] = { "case_E_offset", "case_F_xform", "xf_uvwmap" };
	for (uint i = 0; i < 3; ++i)
	{
		INode *node = findNode(lm, names[i]);
		ASSERT_TRUE(node) << names[i] << ": not in the test scene";
		options.OnlyNodes.push_back(node);
	}
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, options, shapes);
	const MAXSHAPE::SBuiltShape *built[3] = { NULL, NULL, NULL };
	for (size_t s = 0; s < shapes.Shapes.size(); ++s)
		for (uint i = 0; i < 3; ++i)
			if (shapes.Shapes[s].NodeName == names[i])
				built[i] = &shapes.Shapes[s];
	for (uint i = 0; i < 3; ++i)
	{
		SCOPED_TRACE(names[i]);
		ASSERT_TRUE(built[i]) << "no shape built";
		std::vector<NLMISC::CVector> positions;
		std::vector<NLMISC::CUV> uvs;
		ASSERT_TRUE(meshVertices(*built[i], positions, uvs)) << "not a mesh";
		if (i < 2)
		{
			// (the program's world coordinates are within one unit in the last place of 61, 3.8e-6)
			const std::vector<NLMISC::CVector> expected = i == 0 ? nodeSpaceVertices(s_OffsetWorldVertices, NLMISC::CVector(50, 0, 0))
			                                                     : nodeSpaceVertices(s_XFormWorldVertices, NLMISC::CVector(60, 0, 0));
			EXPECT_LT(setDistance(positions, expected), 2.0e-5f) << "the mesh is not where the program has it";
			continue;
		}
		ASSERT_EQ(positions.size(), uvs.size()) << "no texture coordinates";
		ASSERT_FALSE(uvs.empty());
		float worst = 0.f;
		for (size_t v = 0; v < positions.size(); ++v)
		{
			const float *ref = NULL;
			for (uint r = 0; r < 4; ++r)
				if (fabs(positions[v].x - s_UvwMapReference[r][0]) < 1.0e-4f && fabs(positions[v].y - s_UvwMapReference[r][1]) < 1.0e-4f)
					ref = s_UvwMapReference[r];
			ASSERT_TRUE(ref) << "a vertex at (" << positions[v].x << ", " << positions[v].y << ") is no corner of the box";
			worst = std::max(worst, std::max((float)fabs(uvs[v].U - ref[2]), (float)fabs(uvs[v].V - ref[3])));
		}
		// (the reference's coordinates are known to 6 digits)
		EXPECT_LT(worst, 2.0e-5f) << "the texture coordinates are not the reference's";
	}
	freeLoaded(lm);
}

// ---------------------------------------------------------------------------------------------
// Nodes of the graphics folder (the values as constants)

// The default transform of a node whose scale's axis system is turned about a general axis is that of the reference
// shapes: the pair gives the reference's scale within 2e-7, the rotation first with the rows of the matrix copied
// misses it by 5e-6 (appart_Feu02) to 9e-5 (MA_serre_PalmA07), either half alone by 0.006 to 0.14.
TEST(CUTMaxNodeMatrix, TheDefaultTransformsOfNodesOfTheGraphicsFolderAreThoseOfTheReferenceShapes)
{
	for (const SCorpusNode &n : s_CorpusNodes)
	{
		SCOPED_TRACE(std::string(n.File) + ", " + n.Name);
		NLMISC::CVector scale, pos;
		NLMISC::CQuat rot;
		MAXSCENE::decompMatrix(scale, rot, pos, MAXMATH::composePRS(point(n.Pos), quat(n.Rot), scaleValue(n.Scale, n.Axis)));
		for (uint r = 0; r < 2; ++r)
		{
			SCOPED_TRACE(n.Reference[r].Name);
			const MAXMATH::Point3M rp = point(n.Reference[r].Pos);
			const MAXMATH::QuatM rr = quat(n.Reference[r].Rot);
			const MAXMATH::Point3M rs = point(n.Reference[r].Scale);
			EXPECT_EQ(NLMISC::CVector(rp.x, rp.y, rp.z), pos) << "the position";
			EXPECT_LE(quatDistance(rot.x, rot.y, rot.z, rot.w, rr.x, rr.y, rr.z, rr.w), 1.0e-6) << "the rotation";
			EXPECT_LE(std::max(std::max(fabs(scale.x - rs.x), fabs(scale.y - rs.y)), fabs(scale.z - rs.z)), 1.0e-6) << "the scale";
		}
	}
}

/* end of file */
