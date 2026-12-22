/**
 * \file ut_max_noise.test.cpp
 * \brief The noise of the modelling program and its Noise modifier, to the bit, each float as its 32 bits: the noise at the
 * 343 points of a grid (MAXNOISE::noise3), the 36 vertices of a mesh of the graphics folder and nine points under a Noise of
 * other seeds and strengths, fractal, animated, and with its gizmo moved (MAXNOISE::displaced), as the program printed them. The values as constants; and the
 * modifier in the evaluation of that mesh, on its file (left out without the graphics folder).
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
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/max_noise.h"
#include "../3d/pipeline_max_export_shape/mesh_eval.h"
#include "../3d/pipeline_max/builtin/derived_object.h"
#include "../3d/pipeline_max/builtin/node_impl.h"
#include "../3d/pipeline_max/builtin/param_block.h"
#include "../3d/pipeline_max/scene.h"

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

// The noise at the points whose three coordinates are each one of s_GridAxis, the last one running fastest
const float s_GridAxis[7] = { -1.5f, -0.6f, 0.f, 0.25f, 0.5f, 1.f, 2.7f };

// clang-format off
const uint32 s_Grid[343] = {
	0xbcd7a5cau, 0xbe229e65u, 0xbeaf9aa0u, 0xbe79cff6u, 0x3d5a0434u, 0x3eefc8aeu, 0x3e0540c3u, 0x3d94db0bu,
	0x3b7fb96bu, 0xbdc3c5aeu, 0xbe332c67u, 0xbe469784u, 0xbe047e36u, 0xbdee8b21u, 0x3ec2d5efu, 0xbdec5c55u,
	0xbea45856u, 0xbeb6f5aau, 0xbe9c0158u, 0xbe798d3cu, 0xbe03aa90u, 0x3ecaf921u, 0xbdfd54b1u, 0xbe9e1ae4u,
	0xbe9f7802u, 0xbe57854cu, 0xbdaaf80cu, 0xbe620dfbu, 0x3ebe3507u, 0xbe3cf30du, 0xbe8f8242u, 0xbe7c09b4u,
	0xbdf77896u, 0x3d02f810u, 0xbe4d4940u, 0x3e3881b8u, 0xbe99612bu, 0x3d0075c0u, 0x3d57adefu, 0x3d898b23u,
	0x3d382994u, 0x3bc64a7bu, 0xbe9a0a49u, 0x3e9b8bc8u, 0x3e5ec6d2u, 0x3c7ed333u, 0xbe4072bau, 0xbe617d54u,
	0xbe8ce255u, 0x3e3e7b2cu, 0xbb5a4766u, 0xbe37fdb0u, 0xbe78d5d8u, 0xbe33ee92u, 0x3e32e08eu, 0x3df3e238u,
	0x3e39f677u, 0x3e1b4c96u, 0x3d1f4aa5u, 0xbe0f1275u, 0xbe982dd9u, 0xbe6657bfu, 0xbe40a51du, 0x3e0452efu,
	0x3d3904d2u, 0xbd4e190cu, 0xbe2dcf32u, 0xbe6da3fau, 0xbdcea79fu, 0x3c66dba5u, 0x3e03ff86u, 0xbd979012u,
	0xbe0d5d58u, 0xbe4814efu, 0xbe0a6647u, 0x3ddcb152u, 0xbdc1f211u, 0x3e633d10u, 0xbe22837eu, 0xbe22f088u,
	0xbe1d5c2eu, 0x3c63c83cu, 0x3e887bb4u, 0xbe14119fu, 0x3eb9e966u, 0xbcabd065u, 0x3e45adf2u, 0x3e2c7738u,
	0x3e66716bu, 0x3dd3c56bu, 0xbd057a80u, 0xbe07406eu, 0x3e24f376u, 0xbeb2f89eu, 0xbec696eeu, 0xbea68a4eu,
	0x3d0ad7ccu, 0xbdd72c2cu, 0xbd3bef94u, 0x3da53dd8u, 0xbda0f1dcu, 0xbe445e32u, 0xbe6b1034u, 0x3d766ab8u,
	0xbd10fa46u, 0xbd960d1cu, 0x3e3300c5u, 0x3cee47e0u, 0xbddf1b78u, 0xbe3d1b86u, 0x3daa815cu, 0xbd0df248u,
	0xbddea197u, 0x3d7d3800u, 0x00000000u, 0x3cecd74bu, 0xbd1cf24au, 0x00000000u, 0x3ddc4e87u, 0xbdb87367u,
	0xbd49f427u, 0xbe18dabfu, 0xbde551a9u, 0xbdde1d7bu, 0xbc449dd8u, 0xbd3bd820u, 0x3cfac09cu, 0xbe2d6976u,
	0xbe734d82u, 0xbe57acf8u, 0xbdeb0b44u, 0x3c8f6d98u, 0xbe39e62fu, 0x3ed2d0a6u, 0xbccfc7b4u, 0x00000000u,
	0xbd5ff158u, 0x3cec88d8u, 0x00000000u, 0xbd9efb5du, 0xbea568e6u, 0x3e1ad928u, 0xbe811cd1u, 0xbe893282u,
	0xbe863c75u, 0xbe4c7560u, 0x3de49cd0u, 0x3c966f01u, 0x3d87c075u, 0xb9e6b900u, 0xbdb367a5u, 0xbe11a99fu,
	0x3c3f8220u, 0xbcb00380u, 0x3db48f52u, 0x3e3ca299u, 0x3dc36106u, 0xbce782f6u, 0xbe11f0f8u, 0xbd580ee0u,
	0x3e41eeaau, 0xbd24ad98u, 0x3dc433afu, 0x3e809131u, 0x3e951b6fu, 0x3e671214u, 0x3e2284a9u, 0x3e98454cu,
	0xbd46d127u, 0xba9b71f6u, 0x3dba7d2fu, 0x3e0bf802u, 0x3e0442ceu, 0x3df6105au, 0x3dbdb39bu, 0x3cc7b7fbu,
	0xbe099bfeu, 0xbdd9d01au, 0xbd846dd3u, 0x3ca52d34u, 0x3db294a4u, 0xbe2301dau, 0x3ea0a2a7u, 0xbddf796eu,
	0xbe1dba7cu, 0xbe23a6adu, 0xbd052164u, 0x3c3d4db0u, 0xbe712e6fu, 0xbe8998feu, 0x3e1d6324u, 0xbe401e46u,
	0xbe816a72u, 0xbeb3884bu, 0xbecd8da3u, 0x3c6f6db2u, 0x3e3d356bu, 0x3bb6b2feu, 0x3db1fb29u, 0x3daa1ff0u,
	0x3d4780f6u, 0xbc4e82e0u, 0x3cd84774u, 0x3e8bbf09u, 0x3e0952b9u, 0x3e235cdcu, 0x3ddd92c8u, 0xbaa47f0au,
	0xbe314e12u, 0x3ec16fa0u, 0x3bc68740u, 0x3e46e806u, 0x3ec3d8d5u, 0x3eed8917u, 0x3ee096ccu, 0x3e460ea3u,
	0x3eb8b15du, 0xbd0dfc44u, 0x3e0fab96u, 0x3e9b3b82u, 0x3ec1107fu, 0x3ebbf667u, 0x3e21a92du, 0x3e18892eu,
	0xbbf55dacu, 0x3b9148e0u, 0x3dc3aa50u, 0x3e28b67au, 0x3e5bd4feu, 0x3dfb4a35u, 0xbe003a3eu, 0x3e2a3b42u,
	0xbe45e7dbu, 0xbe7b75f4u, 0xbe2e34b7u, 0xbb91d300u, 0x3ded287cu, 0xbe84a0c4u, 0xbe085fd5u, 0x3df97136u,
	0xbd4242ccu, 0xbe21a81fu, 0xbeb06a6du, 0xbee26362u, 0xbda8c094u, 0x3ec618b3u, 0xbdc52669u, 0x3dce47d4u,
	0x3e8e725fu, 0x3ecfb17eu, 0x3e6509beu, 0xbdb13de6u, 0x3eb42ce0u, 0xbdb1d5b8u, 0xbdf54428u, 0x3d2b2004u,
	0x3e347e11u, 0xbd0183cau, 0x3ea945beu, 0xbe3676abu, 0x3e1cec3du, 0x00000000u, 0x3e45a915u, 0x3eadebbcu,
	0x00000000u, 0x3e8b3309u, 0xbe4a5006u, 0x3e74d1c1u, 0x3e3f61d9u, 0x3ea8c06du, 0x3ec108aeu, 0xbd0eab3eu,
	0x3dc7826eu, 0xbdb0d344u, 0x3e89c646u, 0x3e955e10u, 0x3ec0a70cu, 0x3ea4602au, 0xbda68cb9u, 0xbdd6ba0du,
	0x3e0d8dbau, 0xbbc47c33u, 0x00000000u, 0x3dbdb746u, 0x3dbc66dau, 0x00000000u, 0xbe2e6abcu, 0xbe190105u,
	0x3c0c740bu, 0x3e9f7752u, 0x3e3fffd2u, 0xbc57eb5bu, 0xbc38a660u, 0x3d644c0bu, 0x3e6d6d76u, 0xbdb1848cu,
	0x3e1402eau, 0x3e4871b8u, 0x3ea7dbf9u, 0x3ec2d20eu, 0xbe7fd3cfu, 0x3d167b0au, 0xbe02e2f4u, 0xbdf66285u,
	0xbe54bfffu, 0xbe35d09du, 0xbcf91875u, 0x3dee27d3u, 0x3e8b6452u, 0x3e8551c8u, 0x3e1d02fcu, 0x3c06d499u,
	0xbe2581d5u, 0xbdbcf4deu, 0x3e2e8c15u, 0x3e2721b8u, 0x3ea43f41u, 0x3e61b5a1u, 0x3d70a3b6u, 0xbdec7169u,
	0xbd413be0u, 0x3e1af2ecu, 0xbd68b9a4u, 0x3ea07fccu, 0x3e42ca35u, 0x3c80fe91u, 0xbded9296u, 0x3cd11100u,
	0x3d92bd70u, 0xbe5cd77cu, 0x3eb22c26u, 0x3dd53861u, 0xbdebda99u, 0xbe788dbbu, 0xbda08bf0u, 0x3dac1d9fu,
	0x3de5d29fu, 0x3de1820au, 0x3e911a38u, 0x3e6839ccu, 0x3dbb0594u, 0x3cdd8940u, 0xbe954d2du,
};

// The vertices of the node Lightning of sfx/meshtoparticle/lightning.max, without and with its Noise: seed 0, scale 20,
// strength (0, 25, 25)
const uint32 s_Lightning[36][2][3] = {
	{ { 0xc310d3ddu, 0xc1102f14u, 0xb4ca515du }, { 0xc310d3ddu, 0xc1820d40u, 0xc0175f25u } },
	{ { 0xc2ff93feu, 0xc1102f14u, 0xb4ca515du }, { 0xc2ff93feu, 0xc16abba2u, 0x3fc0d2cfu } },
	{ { 0xc2dd8042u, 0xc1102f14u, 0xb4ca515du }, { 0xc2dd8042u, 0xc176f1f0u, 0xbf3d6fbau } },
	{ { 0xc2bb6c86u, 0xc1102f14u, 0xb4ca515du }, { 0xc2bb6c86u, 0xc185f2f6u, 0xbf0d5890u } },
	{ { 0xc29958cau, 0xc1102f14u, 0xb4ca515du }, { 0xc29958cau, 0xc1223c75u, 0xc0b9c205u } },
	{ { 0xc26e8a1cu, 0xc1102f14u, 0xb4ca515du }, { 0xc26e8a1cu, 0xc0265308u, 0x40f5a8b4u } },
	{ { 0xc22a62a6u, 0xc1102f14u, 0xb4ca515du }, { 0xc22a62a6u, 0xc13c9980u, 0xbe39287cu } },
	{ { 0xc1cc765eu, 0xc1102f14u, 0xb4ca515du }, { 0xc1cc765eu, 0xc1976717u, 0xc0857f55u } },
	{ { 0xc1084ee0u, 0xc1102f14u, 0xb4ca515du }, { 0xc1084ee0u, 0xc10e7fd0u, 0x3f197268u } },
	{ { 0x41084efcu, 0xc1102f14u, 0xb4ca515du }, { 0x41084efcu, 0xc1121a31u, 0xbf314437u } },
	{ { 0x41cc766cu, 0xc1102f14u, 0xb4ca515du }, { 0x41cc766cu, 0xc113e016u, 0x3f1428a6u } },
	{ { 0x422a62aeu, 0xc1102f14u, 0xb4ca515du }, { 0x422a62aeu, 0xc141ccc1u, 0x408711e8u } },
	{ { 0x426e8a24u, 0xc1102f14u, 0xb4ca515du }, { 0x426e8a24u, 0xc11e16c6u, 0xc05389d6u } },
	{ { 0x429958ceu, 0xc1102f14u, 0xb4ca515du }, { 0x429958ceu, 0xc0fd8e72u, 0xc054e2aau } },
	{ { 0x42bb6c8au, 0xc1102f14u, 0xb4ca515du }, { 0x42bb6c8au, 0xbfd84f6cu, 0x40945a1du } },
	{ { 0x42dd8046u, 0xc1102f14u, 0xb4ca515du }, { 0x42dd8046u, 0xc12c5548u, 0xbee89745u } },
	{ { 0x42ff9402u, 0xc1102f14u, 0xb4ca515du }, { 0x42ff9402u, 0xc12093ddu, 0xbfcfadb9u } },
	{ { 0x4310d3dfu, 0xc1102f14u, 0xb4ca515du }, { 0x4310d3dfu, 0xc1530347u, 0xbc444a98u } },
	{ { 0xc310d3ddu, 0x41102f13u, 0x34ca515au }, { 0xc310d3ddu, 0x3fe21d48u, 0x40a29b85u } },
	{ { 0xc2ff93feu, 0x41102f13u, 0x34ca515au }, { 0xc2ff93feu, 0x40568a12u, 0xc01698d9u } },
	{ { 0xc2dd8042u, 0x41102f13u, 0x34ca515au }, { 0xc2dd8042u, 0x4025b0dcu, 0xbe1b43f3u } },
	{ { 0xc2bb6c86u, 0x41102f13u, 0x34ca515au }, { 0xc2bb6c86u, 0x3fa3c1d8u, 0xbff3ce45u } },
	{ { 0xc29958cau, 0x41102f13u, 0x34ca515au }, { 0xc29958cau, 0x40fc4366u, 0x40a0b916u } },
	{ { 0xc26e8a1cu, 0x41102f13u, 0x34ca515au }, { 0xc26e8a1cu, 0x4176c965u, 0x3f906c21u } },
	{ { 0xc22a62a6u, 0x41102f13u, 0x34ca515au }, { 0xc22a62a6u, 0x40c7894cu, 0xc08de9c2u } },
	{ { 0xc1cc765eu, 0x41102f13u, 0x34ca515au }, { 0xc1cc765eu, 0xbf670060u, 0xc028c3e0u } },
	{ { 0xc1084ee0u, 0x41102f13u, 0x34ca515au }, { 0xc1084ee0u, 0x4111de58u, 0x3e59486au } },
	{ { 0x41084efcu, 0x41102f13u, 0x34ca515au }, { 0x41084efcu, 0x410e43f6u, 0xbe947be9u } },
	{ { 0x41cc766cu, 0x41102f13u, 0x34ca515au }, { 0x41cc766cu, 0x410c7e11u, 0x4072ba6cu } },
	{ { 0x422a62aeu, 0x41102f13u, 0x34ca515au }, { 0x422a62aeu, 0x40bd22cbu, 0xc09e6bceu } },
	{ { 0x426e8a24u, 0x41102f13u, 0x34ca515au }, { 0x426e8a24u, 0x41024761u, 0x3ff9d74fu } },
	{ { 0x429958ceu, 0x41102f13u, 0x34ca515au }, { 0x429958ceu, 0x412196eeu, 0xbf6dfb83u } },
	{ { 0x42bb6c8au, 0x41102f13u, 0x34ca515au }, { 0x42bb6c8au, 0x4182aa1du, 0x3f98d0bdu } },
	{ { 0x42dd8046u, 0x41102f13u, 0x34ca515au }, { 0x42dd8046u, 0x40e811beu, 0xbf48458au } },
	{ { 0x42ff9402u, 0x41102f13u, 0x34ca515au }, { 0x42ff9402u, 0x40ff9494u, 0xc00d42b0u } },
	{ { 0x4310d3dfu, 0x41102f13u, 0x34ca515au }, { 0x4310d3dfu, 0x409ab5c1u, 0x409c6e00u } },
};

// Nine points under a Noise of scale 1: the seed, the strength, and where the points are
const float s_Points[9][3] = { { 0.f, 0.f, 0.f }, { 0.25f, 0.5f, 0.75f }, { -0.25f, -0.5f, -0.75f }, { 1.f, 0.f, 0.f }, { -1.f, 0.f, 0.f },
	{ 0.f, 1.5f, 0.f }, { 0.f, -1.5f, 0.f }, { 0.3f, -0.7f, 0.2f }, { -0.3f, 0.7f, -0.2f } };

struct SPointsCase
{
	uint Seed;
	float Strength[3];
	uint32 To[9][3];
};

const SPointsCase s_PointsCases[] = {
	{ 0, { 1.f, 1.f, 1.f },
	    { { 0xbc16d0b8u, 0xbc16d0b8u, 0xbc16d0b8u },
	      { 0x3e466176u, 0x3eceae2eu, 0x3f3450e6u },
	      { 0xbe9f478au, 0xbef12ebcu, 0xbf2ff200u },
	      { 0x3f7da4bdu, 0x3df0d6aeu, 0x3df0d6aeu },
	      { 0xbf812da1u, 0xbeb11134u, 0xbeb11134u },
	      { 0xbe020729u, 0x3fbed25fu, 0xbe44d161u },
	      { 0xbeaaae01u, 0xbfc12da1u, 0x3e708e76u },
	      { 0x3e5cc0b5u, 0xbf38108eu, 0x3e633739u },
	      { 0xbe63e2c3u, 0x3f39091eu, 0xbe5cc3c9u } } },
	{ 0, { 1.f, 0.f, 0.f },
	    { { 0xbc16d0b8u, 0x00000000u, 0x00000000u },
	      { 0x3e466176u, 0x3f000000u, 0x3f400000u },
	      { 0xbe9f478au, 0xbf000000u, 0xbf400000u },
	      { 0x3f7da4bdu, 0x00000000u, 0x00000000u },
	      { 0xbf812da1u, 0x00000000u, 0x00000000u },
	      { 0xbe020729u, 0x3fc00000u, 0x00000000u },
	      { 0xbeaaae01u, 0xbfc00000u, 0x00000000u },
	      { 0x3e5cc0b5u, 0xbf333333u, 0x3e4ccccdu },
	      { 0xbe63e2c3u, 0x3f333333u, 0xbe4ccccdu } } },
	{ 0, { 0.f, 1.f, 0.f },
	    { { 0x00000000u, 0xbc16d0b8u, 0x00000000u },
	      { 0x3e800000u, 0x3eceae2eu, 0x3f400000u },
	      { 0xbe800000u, 0xbef12ebcu, 0xbf400000u },
	      { 0x3f800000u, 0x3df0d6aeu, 0x00000000u },
	      { 0xbf800000u, 0xbeb11134u, 0x00000000u },
	      { 0x00000000u, 0x3fbed25fu, 0x00000000u },
	      { 0x00000000u, 0xbfc12da1u, 0x00000000u },
	      { 0x3e99999au, 0xbf38108eu, 0x3e4ccccdu },
	      { 0xbe99999au, 0x3f39091eu, 0xbe4ccccdu } } },
	{ 0, { 0.f, 0.f, 1.f },
	    { { 0x00000000u, 0x00000000u, 0xbc16d0b8u },
	      { 0x3e800000u, 0x3f000000u, 0x3f3450e6u },
	      { 0xbe800000u, 0xbf000000u, 0xbf2ff200u },
	      { 0x3f800000u, 0x00000000u, 0x3df0d6aeu },
	      { 0xbf800000u, 0x00000000u, 0xbeb11134u },
	      { 0x00000000u, 0x3fc00000u, 0xbe44d161u },
	      { 0x00000000u, 0xbfc00000u, 0x3e708e76u },
	      { 0x3e99999au, 0xbf333333u, 0x3e633739u },
	      { 0xbe99999au, 0x3f333333u, 0xbe5cc3c9u } } },
	{ 1, { 1.f, 1.f, 1.f },
	    { { 0xbe464bb0u, 0xbe464bb0u, 0xbe464bb0u },
	      { 0x3e9deda6u, 0x3f095d8fu, 0x3f257418u },
	      { 0xbe3a4d27u, 0xbf1484fau, 0xbf67002eu },
	      { 0x3f4e6d14u, 0x3e8d2538u, 0x3e8d2538u },
	      { 0xbf98c976u, 0xbd040d0cu, 0xbd040d0cu },
	      { 0x3e9dab22u, 0x3fa7368au, 0x3e43b6c8u },
	      { 0xbd5ce770u, 0xbfd8c976u, 0xbd958018u },
	      { 0x3d9fa650u, 0xbf42b66cu, 0x3e2ca1fdu },
	      { 0xbe2a9589u, 0x3ee6d047u, 0x3cf69f58u } } },
	{ 1, { 1.f, 0.f, 0.f },
	    { { 0xbe464bb0u, 0x00000000u, 0x00000000u },
	      { 0x3e9deda6u, 0x3f000000u, 0x3f400000u },
	      { 0xbe3a4d27u, 0xbf000000u, 0xbf400000u },
	      { 0x3f4e6d14u, 0x00000000u, 0x00000000u },
	      { 0xbf98c976u, 0x00000000u, 0x00000000u },
	      { 0x3e9dab22u, 0x3fc00000u, 0x00000000u },
	      { 0xbd5ce770u, 0xbfc00000u, 0x00000000u },
	      { 0x3d9fa650u, 0xbf333333u, 0x3e4ccccdu },
	      { 0xbe2a9589u, 0x3f333333u, 0xbe4ccccdu } } },
	{ 1, { 0.f, 1.f, 0.f },
	    { { 0x00000000u, 0xbe464bb0u, 0x00000000u },
	      { 0x3e800000u, 0x3f095d8fu, 0x3f400000u },
	      { 0xbe800000u, 0xbf1484fau, 0xbf400000u },
	      { 0x3f800000u, 0x3e8d2538u, 0x00000000u },
	      { 0xbf800000u, 0xbd040d0cu, 0x00000000u },
	      { 0x00000000u, 0x3fa7368au, 0x00000000u },
	      { 0x00000000u, 0xbfd8c976u, 0x00000000u },
	      { 0x3e99999au, 0xbf42b66cu, 0x3e4ccccdu },
	      { 0xbe99999au, 0x3ee6d047u, 0xbe4ccccdu } } },
	{ 1, { 0.f, 0.f, 1.f },
	    { { 0x00000000u, 0x00000000u, 0xbe464bb0u },
	      { 0x3e800000u, 0x3f000000u, 0x3f257418u },
	      { 0xbe800000u, 0xbf000000u, 0xbf67002eu },
	      { 0x3f800000u, 0x00000000u, 0x3e8d2538u },
	      { 0xbf800000u, 0x00000000u, 0xbd040d0cu },
	      { 0x00000000u, 0x3fc00000u, 0x3e43b6c8u },
	      { 0x00000000u, 0xbfc00000u, 0xbd958018u },
	      { 0x3e99999au, 0xbf333333u, 0x3e2ca1fdu },
	      { 0xbe99999au, 0x3f333333u, 0x3cf69f58u } } },
	{ 2, { 1.f, 1.f, 1.f },
	    { { 0x3e40d29bu, 0x3e40d29bu, 0x3e40d29bu },
	      { 0x3d4c3584u, 0x3ee0f326u, 0x3f55ba6cu },
	      { 0xbd99afb0u, 0xbe841f06u, 0xbf220e44u },
	      { 0x3f981a53u, 0xbddc4105u, 0xbddc4105u },
	      { 0xbf4fcb59u, 0xbeed4899u, 0xbeed4899u },
	      { 0xbe415d98u, 0x3fd81a53u, 0x3eabaf70u },
	      { 0xbeb650bcu, 0xbfa7e5adu, 0xbdb76798u },
	      { 0x3d44d8b8u, 0xbedafb1fu, 0x3e9d1c06u },
	      { 0xbe5774e2u, 0x3f20fad0u, 0xbe05e310u } } },
	{ 2, { 1.f, 0.f, 0.f },
	    { { 0x3e40d29bu, 0x00000000u, 0x00000000u },
	      { 0x3d4c3584u, 0x3f000000u, 0x3f400000u },
	      { 0xbd99afb0u, 0xbf000000u, 0xbf400000u },
	      { 0x3f981a53u, 0x00000000u, 0x00000000u },
	      { 0xbf4fcb59u, 0x00000000u, 0x00000000u },
	      { 0xbe415d98u, 0x3fc00000u, 0x00000000u },
	      { 0xbeb650bcu, 0xbfc00000u, 0x00000000u },
	      { 0x3d44d8b8u, 0xbf333333u, 0x3e4ccccdu },
	      { 0xbe5774e2u, 0x3f333333u, 0xbe4ccccdu } } },
	{ 2, { 0.f, 1.f, 0.f },
	    { { 0x00000000u, 0x3e40d29bu, 0x00000000u },
	      { 0x3e800000u, 0x3ee0f326u, 0x3f400000u },
	      { 0xbe800000u, 0xbe841f06u, 0xbf400000u },
	      { 0x3f800000u, 0xbddc4105u, 0x00000000u },
	      { 0xbf800000u, 0xbeed4899u, 0x00000000u },
	      { 0x00000000u, 0x3fd81a53u, 0x00000000u },
	      { 0x00000000u, 0xbfa7e5adu, 0x00000000u },
	      { 0x3e99999au, 0xbedafb1fu, 0x3e4ccccdu },
	      { 0xbe99999au, 0x3f20fad0u, 0xbe4ccccdu } } },
	{ 2, { 0.f, 0.f, 1.f },
	    { { 0x00000000u, 0x00000000u, 0x3e40d29bu },
	      { 0x3e800000u, 0x3f000000u, 0x3f55ba6cu },
	      { 0xbe800000u, 0xbf000000u, 0xbf220e44u },
	      { 0x3f800000u, 0x00000000u, 0xbddc4105u },
	      { 0xbf800000u, 0x00000000u, 0xbeed4899u },
	      { 0x00000000u, 0x3fc00000u, 0x3eabaf70u },
	      { 0x00000000u, 0xbfc00000u, 0xbdb76798u },
	      { 0x3e99999au, 0xbf333333u, 0x3e9d1c06u },
	      { 0xbe99999au, 0x3f333333u, 0xbe05e310u } } },
	{ 3, { 1.f, 1.f, 1.f },
	    { { 0xbe0a87e7u, 0xbe0a87e7u, 0xbe0a87e7u },
	      { 0x3e8ba1b6u, 0x3e8c9360u, 0x3ef8cceau },
	      { 0xbe7d4068u, 0xbed13bbbu, 0xbf29ee28u },
	      { 0x3f5d5e06u, 0x3ead621au, 0x3ead621au },
	      { 0xbf9150fdu, 0x3dc4d620u, 0x3dc4d620u },
	      { 0xbbc83140u, 0x3faeaf03u, 0xbce45510u },
	      { 0x3e90acb2u, 0xbfd150fdu, 0x3e8056d6u },
	      { 0x3eb7f00du, 0xbf4b2942u, 0x3e31929du },
	      { 0xbdadbe52u, 0x3f23b481u, 0xbec20af8u } } },
	{ 3, { 1.f, 0.f, 0.f },
	    { { 0xbe0a87e7u, 0x00000000u, 0x00000000u },
	      { 0x3e8ba1b6u, 0x3f000000u, 0x3f400000u },
	      { 0xbe7d4068u, 0xbf000000u, 0xbf400000u },
	      { 0x3f5d5e06u, 0x00000000u, 0x00000000u },
	      { 0xbf9150fdu, 0x00000000u, 0x00000000u },
	      { 0xbbc83140u, 0x3fc00000u, 0x00000000u },
	      { 0x3e90acb2u, 0xbfc00000u, 0x00000000u },
	      { 0x3eb7f00du, 0xbf333333u, 0x3e4ccccdu },
	      { 0xbdadbe52u, 0x3f333333u, 0xbe4ccccdu } } },
	{ 3, { 0.f, 1.f, 0.f },
	    { { 0x00000000u, 0xbe0a87e7u, 0x00000000u },
	      { 0x3e800000u, 0x3e8c9360u, 0x3f400000u },
	      { 0xbe800000u, 0xbed13bbbu, 0xbf400000u },
	      { 0x3f800000u, 0x3ead621au, 0x00000000u },
	      { 0xbf800000u, 0x3dc4d620u, 0x00000000u },
	      { 0x00000000u, 0x3faeaf03u, 0x00000000u },
	      { 0x00000000u, 0xbfd150fdu, 0x00000000u },
	      { 0x3e99999au, 0xbf4b2942u, 0x3e4ccccdu },
	      { 0xbe99999au, 0x3f23b481u, 0xbe4ccccdu } } },
	{ 3, { 0.f, 0.f, 1.f },
	    { { 0x00000000u, 0x00000000u, 0xbe0a87e7u },
	      { 0x3e800000u, 0x3f000000u, 0x3ef8cceau },
	      { 0xbe800000u, 0xbf000000u, 0xbf29ee28u },
	      { 0x3f800000u, 0x00000000u, 0x3ead621au },
	      { 0xbf800000u, 0x00000000u, 0x3dc4d620u },
	      { 0x00000000u, 0x3fc00000u, 0xbce45510u },
	      { 0x00000000u, 0xbfc00000u, 0x3e8056d6u },
	      { 0x3e99999au, 0xbf333333u, 0x3e31929du },
	      { 0xbe99999au, 0x3f333333u, 0xbec20af8u } } },
};
// The same points under a Noise of scale 1 and strength (1, 1, 1) of other settings
struct SSettingsCase
{
	const char *Name;
	uint Seed;
	bool Fractal;
	float Roughness, Iterations;
	bool Animate;
	float Frequency, Phase;
	uint32 To[9][3];
};

const SSettingsCase s_SettingsCases[] = {
	{ "seed 4", 4, false, 0.f, 0.f, false, 0.f, 0.f,
	    {
	      { 0x3e48dd28u, 0x3e48dd28u, 0x3e48dd28u },
	      { 0x3de0ac1eu, 0x3e506210u, 0x3f0fe3f4u },
	      { 0xbd991beeu, 0xbe78a272u, 0xbf1c8be4u },
	      { 0x3f991ba5u, 0x3ea01459u, 0x3ea01459u },
	      { 0xbf4dc8b6u, 0xbb0244c0u, 0xbb0244c0u },
	      { 0x3d85476eu, 0x3fd91ba5u, 0xbc9dadf0u },
	      { 0x3d3b8abau, 0xbfa6e45bu, 0x3e9090d8u },
	      { 0x3ece1f06u, 0xbf079702u, 0x3e19d24du },
	      { 0xbd63f258u, 0x3f4732e6u, 0xbecd0eacu } } },
	{ "seed 255", 255, false, 0.f, 0.f, false, 0.f, 0.f,
	    {
	      { 0x3e1beeb6u, 0x3e1beeb6u, 0x3e1beeb6u },
	      { 0x3e115e5cu, 0x3f06d21eu, 0x3f5be676u },
	      { 0xbe2ee450u, 0xbed320d8u, 0xbf3a1149u },
	      { 0x3f937dd7u, 0xbdd9c7fcu, 0xbdd9c7fcu },
	      { 0xbf590452u, 0x3db849ecu, 0x3db849ecu },
	      { 0xbbceeee0u, 0x3fd37dd7u, 0x3e929c5cu },
	      { 0x3e5f4780u, 0xbfac8229u, 0xbdc66b4eu },
	      { 0x3e9f48a6u, 0xbf1334ffu, 0x3ea28f26u },
	      { 0xbeec35a8u, 0x3f48a766u, 0xbe1ba0e6u } } },
	{ "seed 511", 511, false, 0.f, 0.f, false, 0.f, 0.f,
	    {
	      { 0x3dd83871u, 0x3dd83871u, 0x3dd83871u },
	      { 0x3e56ceccu, 0x3f0dbf55u, 0x3f570b0du },
	      { 0xbe6063b2u, 0xbea47516u, 0xbf128f04u },
	      { 0x3f8d8387u, 0xbe39e492u, 0xbe39e492u },
	      { 0xbf64f8f2u, 0x3d6c6b2cu, 0x3d6c6b2cu },
	      { 0x3e19eb56u, 0x3fcd8387u, 0xbc914e60u },
	      { 0xbdb15c4fu, 0xbfb27c79u, 0xbe2ff091u },
	      { 0x3ebe2a7au, 0xbf137d14u, 0x3ef1dae8u },
	      { 0xbef34ca7u, 0x3f3ab29du, 0xbe82c995u } } },
	{ "seed 512, the entry of seed 0", 512, false, 0.f, 0.f, false, 0.f, 0.f,
	    {
	      { 0xbc16d0b8u, 0xbc16d0b8u, 0xbc16d0b8u },
	      { 0x3e466176u, 0x3eceae2eu, 0x3f3450e6u },
	      { 0xbe9f478au, 0xbef12ebcu, 0xbf2ff200u },
	      { 0x3f7da4bdu, 0x3df0d6aeu, 0x3df0d6aeu },
	      { 0xbf812da1u, 0xbeb11134u, 0xbeb11134u },
	      { 0xbe020729u, 0x3fbed25fu, 0xbe44d161u },
	      { 0xbeaaae01u, 0xbfc12da1u, 0x3e708e76u },
	      { 0x3e5cc0b5u, 0xbf38108eu, 0x3e633739u },
	      { 0xbe63e2c3u, 0x3f39091eu, 0xbe5cc3c9u } } },
	{ "seed 1000000", 1000000, false, 0.f, 0.f, false, 0.f, 0.f,
	    {
	      { 0x3e894da1u, 0x3e894da1u, 0x3e894da1u },
	      { 0x3dbcd930u, 0x3ed87fc6u, 0x3f63786eu },
	      { 0xbec4016eu, 0xbf2f4a32u, 0xbf500242u },
	      { 0x3fa25368u, 0xbe2ed6c0u, 0xbe2ed6c0u },
	      { 0xbf3b5930u, 0x3e56fb4cu, 0x3e56fb4cu },
	      { 0xbecb0ef6u, 0x3fe25368u, 0xbeddfa8cu },
	      { 0x3dcfe7aeu, 0xbf9dac98u, 0xbd5ade38u },
	      { 0x3eb7b6eeu, 0xbed2ed58u, 0x3e7558adu },
	      { 0xbeb354bau, 0x3f3f7113u, 0xbe60d5c2u } } },
	{ "fractal, 1 iteration", 0, true, 0.f, 1.f, false, 0.f, 0.f,
	    {
	      { 0xbc16d0b8u, 0xbc16d0b8u, 0xbc16d0b8u },
	      { 0x3e466176u, 0x3eceae2eu, 0x3f3450e6u },
	      { 0xbe9f478au, 0xbef12ebcu, 0xbf2ff200u },
	      { 0x3f7da4bdu, 0x3df0d6aeu, 0x3df0d6aeu },
	      { 0xbf812da1u, 0xbeb11134u, 0xbeb11134u },
	      { 0xbe020729u, 0x3fbed25fu, 0xbe44d161u },
	      { 0xbeaaae01u, 0xbfc12da1u, 0x3e708e76u },
	      { 0x3e5cc0b5u, 0xbf38108eu, 0x3e633739u },
	      { 0xbe63e2c3u, 0x3f39091eu, 0xbe5cc3c9u } } },
	{ "fractal, 2 iterations", 0, true, 0.f, 2.f, false, 0.f, 0.f,
	    {
	      { 0xbc16d0b8u, 0xbc16d0b8u, 0xbc16d0b8u },
	      { 0x3e722743u, 0x3e96de87u, 0x3f40567cu },
	      { 0xbec1988bu, 0xbf0db41au, 0xbf52442cu },
	      { 0x3f7da4bdu, 0x3df0d6aeu, 0x3df0d6aeu },
	      { 0xbf812da1u, 0xbeb11134u, 0xbeb11134u },
	      { 0xbe020729u, 0x3fbed25fu, 0xbe44d161u },
	      { 0xbeaaae01u, 0xbfc12da1u, 0x3e708e76u },
	      { 0x3e45da0eu, 0xbf206504u, 0x3eaa1c1eu },
	      { 0xbeb4b4b0u, 0x3f302ebau, 0xbea4de02u } } },
	{ "fractal, roughness 0.3, 2 iterations", 0, true, 0.3f, 2.f, false, 0.f, 0.f,
	    {
	      { 0xbc16d0b8u, 0xbc16d0b8u, 0xbc16d0b8u },
	      { 0x3e7c456cu, 0x3e89f804u, 0x3f431ddau },
	      { 0xbec98726u, 0xbf129560u, 0xbf5a330cu },
	      { 0x3f7da4bdu, 0x3df0d6aeu, 0x3df0d6aeu },
	      { 0xbf812da1u, 0xbeb11134u, 0xbeb11134u },
	      { 0xbe020729u, 0x3fbed25fu, 0xbe44d161u },
	      { 0xbeaaae01u, 0xbfc12da1u, 0x3e708e76u },
	      { 0x3e408ef0u, 0xbf1aec63u, 0x3eb72b82u },
	      { 0xbec4233fu, 0x3f2e22ddu, 0xbeb1760au } } },
	{ "fractal, roughness 1, 3.5 iterations", 0, true, 1.f, 3.5f, false, 0.f, 0.f,
	    {
	      { 0xbc16d0b8u, 0xbc16d0b8u, 0xbc16d0b8u },
	      { 0x3e8ef688u, 0x3e3e1dc0u, 0x3f4c5c13u },
	      { 0xbee3e98cu, 0xbf22d0d6u, 0xbf749658u },
	      { 0x3f7da4bdu, 0x3df0d6aeu, 0x3df0d6aeu },
	      { 0xbf812da1u, 0xbeb11134u, 0xbeb11134u },
	      { 0xbe020729u, 0x3fbed25fu, 0xbe44d161u },
	      { 0xbeaaae01u, 0xbfc12da1u, 0x3e708e76u },
	      { 0x3e0461b6u, 0xbf28654au, 0x3ef4f578u },
	      { 0xbe85d7d8u, 0x3f4ce2d8u, 0xbf0c0bc8u } } },
	{ "animated, 1 frame", 0, false, 0.f, 0.f, true, 0.25f, 160.f,
	    {
	      { 0xbcf1fa5eu, 0xbcf1fa5eu, 0xbcf1fa5eu },
	      { 0x3e26b253u, 0x3ebef2ecu, 0x3f2955fcu },
	      { 0xbe8c3e4bu, 0xbee31716u, 0xbf28e783u },
	      { 0x3f78702du, 0x3dd64fb5u, 0x3dd64fb5u },
	      { 0xbf83c7e9u, 0xbeb6a807u, 0xbeb6a807u },
	      { 0xbde39e37u, 0x3fbc3817u, 0xbe2174ebu },
	      { 0xbeb4b63du, 0xbfc3c7e9u, 0x3e825146u },
	      { 0x3e416a6cu, 0xbf422335u, 0x3e4ae989u },
	      { 0xbe8241f5u, 0x3f3ce77au, 0xbe803dc0u } } },
	{ "animated, 40 frames", 0, false, 0.f, 0.f, true, 0.25f, 6400.f,
	    {
	      { 0xbdc25931u, 0xbdc25931u, 0xbdc25931u },
	      { 0x3e2c8c17u, 0x3ef77d60u, 0x3f4e68d5u },
	      { 0xbe9e979fu, 0xbf252961u, 0xbf585edeu },
	      { 0x3f67b4dau, 0xbe894a9au, 0xbe894a9au },
	      { 0xbf8c2593u, 0x3e0630a1u, 0x3e0630a1u },
	      { 0xbe92e8afu, 0x3fb3da6du, 0xbe16971cu },
	      { 0xbe90f604u, 0xbfcc2593u, 0xbdaef8deu },
	      { 0x3ed8914cu, 0xbf1e954au, 0x3d456b94u },
	      { 0xbe8fc7adu, 0x3f28630fu, 0xbe7b6aa8u } } },
	{ "animated, 40 frames, frequency 1", 0, false, 0.f, 0.f, true, 1.f, 6400.f,
	    {
	      { 0x3dae0e0cu, 0x3dae0e0cu, 0x3dae0e0cu },
	      { 0x3e42593au, 0x3f07dad8u, 0x3f5a0a6eu },
	      { 0xbe79b440u, 0xbebbfbc4u, 0xbf1ffbfdu },
	      { 0x3f8ae0e1u, 0xbd600bdeu, 0xbd600bdeu },
	      { 0xbf6a3e3eu, 0xbea8cfa6u, 0xbea8cfa6u },
	      { 0x3cfe3f98u, 0x3fcae0e1u, 0x3c0bf5a0u },
	      { 0xbeb807efu, 0xbfb51f1fu, 0x3d53c2bau },
	      { 0x3dd3ecc0u, 0xbf1eaae0u, 0x3e86bbb0u },
	      { 0xbe7fe37eu, 0x3f3ee3ccu, 0xbd492f9cu } } },
	{ "animated, 40 frames, frequency 0", 0, false, 0.f, 0.f, true, 0.f, 6400.f,
	    {
	      { 0xbc16d0b8u, 0xbc16d0b8u, 0xbc16d0b8u },
	      { 0x3e466176u, 0x3eceae2eu, 0x3f3450e6u },
	      { 0xbe9f478au, 0xbef12ebcu, 0xbf2ff200u },
	      { 0x3f7da4bdu, 0x3df0d6aeu, 0x3df0d6aeu },
	      { 0xbf812da1u, 0xbeb11134u, 0xbeb11134u },
	      { 0xbe020729u, 0x3fbed25fu, 0xbe44d161u },
	      { 0xbeaaae01u, 0xbfc12da1u, 0x3e708e76u },
	      { 0x3e5cc0b5u, 0xbf38108eu, 0x3e633739u },
	      { 0xbe63e2c3u, 0x3f39091eu, 0xbe5cc3c9u } } },
	{ "animated as made, 448 ticks", 0, false, 0.f, 0.f, true, 0.25f, 448.f,
	    {
	      { 0xbd33a66bu, 0xbd33a66bu, 0xbd33a66bu },
	      { 0x3dee9052u, 0x3ea9e943u, 0x3f1bed72u },
	      { 0xbe5802bdu, 0xbec77e42u, 0xbf1c6131u },
	      { 0x3f74c599u, 0x3db27f67u, 0x3db27f67u },
	      { 0xbf859d33u, 0xbebc3fe7u, 0xbebc3fe7u },
	      { 0xbdbb58e7u, 0x3fba62cdu, 0xbdc6328au },
	      { 0xbec26bd9u, 0xbfc59d33u, 0x3e9955b7u },
	      { 0x3e20c428u, 0xbf4d14ecu, 0x3e3e104au },
	      { 0xbe9455d5u, 0x3f448e80u, 0xbe9097aau } } },
};

// The same points under a Noise of scale 0.37 and strength (3.1, -0.7, 0.3): of seed 2; of seed 0 with its centre at
// (0.4, 0.1, -0.6); and of seed 0 with its gizmo moved by (0.3, -0.2, 0.9), turned with that by the quaternion of
// s_GizmoTurn, and scaled by (1.5, 0.7, 1.1)
const uint32 s_Sizes[9][3] = {
	{ 0x3f157005u, 0xbe06f9d3u, 0x3d676321u },
	{ 0x3f5bdebau, 0x3ebfe2acu, 0x3f33889eu },
	{ 0x3e1eae68u, 0xbedc5ba6u, 0xbf3a856eu },
	{ 0x3fcab802u, 0xbe69143bu, 0x3dc7c833u },
	{ 0xbed51ff6u, 0x3cfefc01u, 0xbc5a8eddu },
	{ 0x3f210f78u, 0x3faf20c6u, 0xbcf61737u },
	{ 0xbf018db0u, 0xbfd0df3au, 0x3d0c90b2u },
	{ 0x3efa68bcu, 0xbf103c1du, 0x3de1de1bu },
	{ 0xbf9174deu, 0x3f4b6583u, 0xbe5467fdu }
};
const uint32 s_Centre[9][3] = {
	{ 0xbf0a0cdcu, 0xbdc94eadu, 0xbdd89414u },
	{ 0x3ec973feu, 0x3ee893efu, 0x3f431a70u },
	{ 0xbede462fu, 0xbef38849u, 0xbf55609eu },
	{ 0x3eebe64bu, 0xbda126bbu, 0xbc134ec0u },
	{ 0xbfc5066du, 0xbe2164eau, 0xbd643ac0u },
	{ 0x3da28da0u, 0x3fb36b15u, 0xbc7981c0u },
	{ 0x3ef55f11u, 0xbfcc94ebu, 0x3cacbda0u },
	{ 0xbd048208u, 0xbf278eafu, 0x3e8f04e0u },
	{ 0xbcc91f20u, 0x3f231aefu, 0xbe817f33u }
};
const uint32 s_Gizmo[9][3] = {
	{ 0x3e634da8u, 0xbf5b23afu, 0x3e32b7c0u },
	{ 0x3e94b11au, 0xbe22a6d0u, 0x3f522c46u },
	{ 0xbe1a5490u, 0xbf8670c2u, 0xbf076616u },
	{ 0x3f9524dau, 0xbf83ccb8u, 0x3ec95981u },
	{ 0xbf718f95u, 0xbf02c6b7u, 0x3c045380u },
	{ 0x3d24d6d0u, 0x3fde0b8eu, 0xbe57a090u },
	{ 0xbde90740u, 0xbf80c32au, 0xbdb58b98u },
	{ 0x3eba8666u, 0xbfd7dc08u, 0x3f19f8cau },
	{ 0xbe9eab16u, 0x3f2e850eu, 0xbe413480u }
};
// clang-format on

// The nine points under a Noise of the settings, by value (a zero of either sign)
void expectPoints(const uint32 (*to)[3], const MAXNOISE::SSettings &settings)
{
	for (uint i = 0; i < 9; ++i)
	{
		const MAXMATH::Point3M from = { s_Points[i][0], s_Points[i][1], s_Points[i][2] };
		const MAXMATH::Point3M p = MAXNOISE::displaced(from, settings);
		EXPECT_EQ(fromBits(to[i][0]), p.x) << "point " << i;
		EXPECT_EQ(fromBits(to[i][1]), p.y) << "point " << i;
		EXPECT_EQ(fromBits(to[i][2]), p.z) << "point " << i;
	}
}

} /* anonymous namespace */

TEST(CUTMaxNoise, TheNoiseIsTheProgramsToTheBit)
{
	size_t i = 0;
	for (uint x = 0; x < 7; ++x)
		for (uint y = 0; y < 7; ++y)
			for (uint z = 0; z < 7; ++z, ++i)
				// (by value: a zero of either sign at the points of the lattice)
				EXPECT_EQ(fromBits(s_Grid[i]), MAXNOISE::noise3(s_GridAxis[x], s_GridAxis[y], s_GridAxis[z]))
				    << s_GridAxis[x] << " " << s_GridAxis[y] << " " << s_GridAxis[z];
}

TEST(CUTMaxNoise, ANoiseModifierMovesAPointAsTheProgramDoes)
{
	MAXNOISE::SSettings settings;
	settings.Scale = 20.f;
	settings.Strength.y = settings.Strength.z = 25.f;
	for (uint v = 0; v < 36; ++v)
	{
		const MAXMATH::Point3M p = MAXNOISE::displaced(point(s_Lightning[v][0]), settings);
		EXPECT_EQ(s_Lightning[v][1][0], toBits(p.x)) << "vertex " << v;
		EXPECT_EQ(s_Lightning[v][1][1], toBits(p.y)) << "vertex " << v;
		EXPECT_EQ(s_Lightning[v][1][2], toBits(p.z)) << "vertex " << v;
	}
	settings = MAXNOISE::SSettings();
	for (size_t c = 0; c < sizeof(s_PointsCases) / sizeof(s_PointsCases[0]); ++c)
	{
		const SPointsCase &row = s_PointsCases[c];
		SCOPED_TRACE(testing::Message() << "seed " << row.Seed << " case " << c);
		settings.Seed = row.Seed;
		settings.Strength.x = row.Strength[0];
		settings.Strength.y = row.Strength[1];
		settings.Strength.z = row.Strength[2];
		expectPoints(row.To, settings);
	}
}

// Every seed (past the table it starts again), the octaves of a fractal noise and the phase of an animated one
TEST(CUTMaxNoise, TheSettingsOfANoiseModifierAreTheProgramsToTheBit)
{
	for (size_t c = 0; c < sizeof(s_SettingsCases) / sizeof(s_SettingsCases[0]); ++c)
	{
		const SSettingsCase &row = s_SettingsCases[c];
		SCOPED_TRACE(row.Name);
		MAXNOISE::SSettings settings;
		settings.Strength.x = settings.Strength.y = settings.Strength.z = 1.f;
		settings.Seed = row.Seed;
		settings.Fractal = row.Fractal;
		settings.Roughness = row.Roughness;
		settings.Iterations = row.Iterations;
		settings.Animate = row.Animate;
		settings.Frequency = row.Frequency;
		settings.Phase = row.Phase;
		expectPoints(row.To, settings);
	}
	MAXNOISE::SSettings settings;
	settings.Scale = 0.37f;
	settings.Strength.x = 3.1f;
	settings.Strength.y = -0.7f;
	settings.Strength.z = 0.3f;
	settings.Seed = 2;
	expectPoints(s_Sizes, settings);
}

// The displacement is made in the space of the gizmo and its centre. The pose of the gizmo is rebuilt here from what was set,
// not read from the program, and a float step of it is some 10 steps of the displacement (a strength of 3.1 over a scale of
// 0.37 and of 0.7 across the gizmo): so to 1e-5, where a wrong space is off by more than 1
TEST(CUTMaxNoise, ANoiseIsMadeInTheSpaceOfItsGizmo)
{
	MAXNOISE::SSettings settings;
	settings.Scale = 0.37f;
	settings.Strength.x = 3.1f;
	settings.Strength.y = -0.7f;
	settings.Strength.z = 0.3f;
	MAXMATH::Matrix3M centre = MAXMATH::Matrix3M::identity();
	centre.m[3][0] = 0.4f;
	centre.m[3][1] = 0.1f;
	centre.m[3][2] = -0.6f;
	// (the turn of 40 degrees about (1, 2, 3) as a quaternion that is not of unit length, of which the program's matrix divides
	// the length out; the quaternions of the files are the inverse of it)
	const float s = (float)sin(NLMISC::Pi / 9.0), c = (float)cos(NLMISC::Pi / 9.0);
	const MAXMATH::QuatM turn = { -s, -2.f * s, -3.f * s, c };
	const MAXMATH::Matrix3M rotation = MAXMATH::quatToMatrix3(turn);
	const MAXMATH::Point3M at = { 0.3f, -0.2f, 0.9f };
	MAXMATH::ScaleValueM scale;
	scale.s.x = 1.5f;
	scale.s.y = 0.7f;
	scale.s.z = 1.1f;
	scale.q.x = scale.q.y = scale.q.z = 0.f;
	scale.q.w = 1.f;
	const MAXMATH::Matrix3M spaces[2] = { centre, MAXMATH::composePRS(MAXMATH::transformPoint(at, rotation), turn, scale) };
	for (uint k = 0; k < 2; ++k)
	{
		const MAXMATH::Matrix3M to = MAXMATH::inverseM3(spaces[k]), back = MAXMATH::inverseM3(to);
		for (uint i = 0; i < 9; ++i)
		{
			const MAXMATH::Point3M from = { s_Points[i][0], s_Points[i][1], s_Points[i][2] };
			const MAXMATH::Point3M p = MAXMATH::transformPoint(MAXNOISE::displaced(MAXMATH::transformPoint(from, to), settings), back);
			const uint32 *expected = k ? s_Gizmo[i] : s_Centre[i];
			EXPECT_NEAR(fromBits(expected[0]), p.x, 1.0e-5f) << "space " << k << " point " << i;
			EXPECT_NEAR(fromBits(expected[1]), p.y, 1.0e-5f) << "space " << k << " point " << i;
			EXPECT_NEAR(fromBits(expected[2]), p.z, 1.0e-5f) << "space " << k << " point " << i;
		}
	}
}

namespace {

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

// The graphics folder with the file, empty without it
std::string lightningFile()
{
	const char *folder = getenv("NEL_GRAPHICS_DIR");
	if (!folder || !*folder)
		return "";
	const std::string path = NLMISC::CPath::standardizePath(folder) + "sfx/meshtoparticle/lightning.max";
	return NLMISC::CFile::fileExists(path) ? path : std::string();
}

// The node Lightning and the parameter block of the Noise on top of its stack
CNodeImpl *lightningNode(PMAXLOAD::SLoadedMax &lm, CParamBlock *&noise)
{
	noise = NULL;
	CSceneClassContainer *ssc = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node || ucstring(node->userName()).toUtf8() != "Lightning")
			continue;
		CDerivedObject *derived = dynamic_cast<CDerivedObject *>(node->getReference(1));
		CReferenceMaker *top = derived && derived->modifierCount() ? dynamic_cast<CReferenceMaker *>(derived->modifier(0)) : NULL;
		if (top && top->nbReferences() > 2)
			noise = dynamic_cast<CParamBlock *>(top->getReference(2));
		return node;
	}
	return NULL;
}

void expectVertices(const MESHEVAL::SEvalMesh &mesh, uint withNoise)
{
	ASSERT_EQ(36u, mesh.Verts.size());
	for (uint v = 0; v < 36; ++v)
	{
		EXPECT_EQ(fromBits(s_Lightning[v][withNoise][0]), mesh.Verts[v].x) << "vertex " << v;
		EXPECT_EQ(fromBits(s_Lightning[v][withNoise][1]), mesh.Verts[v].y) << "vertex " << v;
		EXPECT_EQ(fromBits(s_Lightning[v][withNoise][2]), mesh.Verts[v].z) << "vertex " << v;
	}
}

} /* anonymous namespace */

// The evaluation of the node on its file gives the vertices the program printed
TEST(CUTMaxNoise, AMeshUnderANoiseIsEvaluatedAsTheProgramDoes)
{
	const std::string path = lightningFile();
	if (path.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set, or has no sfx/meshtoparticle/lightning.max";
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(path, lm));
	CParamBlock *noise;
	CNodeImpl *node = lightningNode(lm, noise);
	ASSERT_TRUE(node && noise);
	MESHEVAL::SEvalMesh mesh;
	std::vector<std::string> warnings;
	const bool evaluated = MESHEVAL::evalNodeMesh(*node, mesh, &warnings);
	PMAXLOAD::freeLoadedMax(lm);
	ASSERT_TRUE(evaluated);
	EXPECT_TRUE(warnings.empty()) << warnings[0];
	expectVertices(mesh, 1);
}

// The settings are read from the block: a fractal noise moves the vertices elsewhere, and a scale of zero, which divides
// nothing, leaves the modifier out with a warning
TEST(CUTMaxNoise, TheSettingsOfANoiseAreReadFromItsBlock)
{
	const std::string path = lightningFile();
	if (path.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set, or has no sfx/meshtoparticle/lightning.max";
	for (int zeroScale = 0; zeroScale < 2; ++zeroScale)
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(path, lm));
		CParamBlock *noise;
		CNodeImpl *node = lightningNode(lm, noise);
		ASSERT_TRUE(node && noise);
		ASSERT_TRUE(zeroScale ? noise->setFloat(1, 0.f) : noise->setInt(2, 1));
		MESHEVAL::SEvalMesh mesh;
		std::vector<std::string> warnings;
		testing::internal::CaptureStderr();
		const bool evaluated = MESHEVAL::evalNodeMesh(*node, mesh, &warnings);
		const std::string output = testing::internal::GetCapturedStderr();
		PMAXLOAD::freeLoadedMax(lm);
		ASSERT_TRUE(evaluated) << output;
		if (zeroScale)
		{
			EXPECT_NE(std::string::npos, output.find("'Lightning' is evaluated without its Noise modifier: its scale is 0")) << output;
			EXPECT_NE(warnings.end(), std::find(warnings.begin(), warnings.end(), "modifier:noise"));
			expectVertices(mesh, 0);
			continue;
		}
		EXPECT_TRUE(warnings.empty()) << output;
		ASSERT_EQ(36u, mesh.Verts.size());
		// (the block of the file has a roughness of 0 and 6 iterations)
		MAXNOISE::SSettings settings;
		settings.Scale = 20.f;
		settings.Strength.y = settings.Strength.z = 25.f;
		settings.Fractal = true;
		settings.Iterations = 6.f;
		uint moved = 0;
		for (uint v = 0; v < 36; ++v)
		{
			const MAXMATH::Point3M p = MAXNOISE::displaced(point(s_Lightning[v][0]), settings);
			EXPECT_EQ(p.y, mesh.Verts[v].y) << "vertex " << v;
			EXPECT_EQ(p.z, mesh.Verts[v].z) << "vertex " << v;
			if (mesh.Verts[v].z != fromBits(s_Lightning[v][1][2]))
				++moved;
		}
		EXPECT_LT(18u, moved);
	}
}

/* end of file */
