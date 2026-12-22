/**
 * \file ut_max_decomposition.test.cpp
 * \brief The modelling program's decomposition of a matrix into a rotation, a stretch and its rotation, to the bit
 * (MAXMATH::decompAffine): for matrices the program printed the three parts of (matrices made for the purpose, a
 * stretch with off-diagonal entries of 2^-30 to 2^-20 beside equal, two equal and three different factors; matrices of
 * nodes of scenes; rotations, scales with turned axis systems, reflections and sheared matrices), each float as its 32
 * bits, read from ut_max_files/decomposition_parts.txt. The rows of the file are chosen so that every statement of the
 * decomposition whose precision or order of operations decides parts (the adjoint, the determinant, the norms, the
 * factors of the polar iteration, the product that gives the stretch, the two quaternion conversions with their shared
 * float sum, the Jacobi rotations, the snuggle's magnitudes, sums and products, the quaternion product) is pinned by
 * at least twelve of them, or by all the printed matrices it changes, and every branch of the algorithm (the number
 * of polar iterations, the leading component of the rotation, the equal factors, the axis the snuggle keeps, the
 * reflection) has rows. Always run.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../3d/pipeline_max_export_common/max_math.h"

namespace {

const std::string s_PartsFile = std::string(NEL_REPO_SOURCE) + "nel/tools/nel_unit_test/ut_max_files/decomposition_parts.txt";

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

// A matrix with the parts the program printed of it
struct SPartsCase
{
	int Line;
	std::string Kind;
	uint32 M[9];
	uint32 Rotation[4];
	uint32 Scale[3];
	uint32 StretchRotation[4];
};

// The rows of the file: a kind and twenty hexadecimal words; a line that starts with # is a comment
std::vector<SPartsCase> readParts()
{
	std::vector<SPartsCase> cases;
	std::ifstream in(s_PartsFile.c_str());
	std::string line;
	int number = 0;
	while (std::getline(in, line))
	{
		++number;
		if (line.empty() || line[0] == '#' || line[0] == '\r')
			continue;
		std::istringstream words(line);
		SPartsCase c;
		c.Line = number;
		words >> c.Kind;
		uint32 v[20];
		int count = 0;
		std::string word;
		while (count < 20 && (words >> word))
			v[count++] = (uint32)strtoul(word.c_str(), NULL, 16);
		if (count != 20)
		{
			ADD_FAILURE() << s_PartsFile << " line " << number << ": " << count << " values, 20 expected";
			continue;
		}
		memcpy(c.M, v, sizeof(c.M));
		memcpy(c.Rotation, v + 9, sizeof(c.Rotation));
		memcpy(c.Scale, v + 13, sizeof(c.Scale));
		memcpy(c.StretchRotation, v + 16, sizeof(c.StretchRotation));
		cases.push_back(c);
	}
	return cases;
}

std::string hex(uint32 v)
{
	char buf[16];
	snprintf(buf, sizeof(buf), "%08x", v);
	return buf;
}

} // namespace

// The rotation part, the scale part and the stretch rotation of a matrix are the program's to the bit, the signs of
// their zeros included
TEST(CUTMaxDecomposition, ThePartsOfAMatrixAreTheProgramsToTheBit)
{
	const std::vector<SPartsCase> cases = readParts();
	ASSERT_GE(cases.size(), 300u) << "the rows of " << s_PartsFile;
	size_t wrong = 0;
	for (const SPartsCase &c : cases)
	{
		MAXMATH::Matrix3M m = MAXMATH::Matrix3M::identity();
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				m.m[i][j] = fromBits(c.M[i * 3 + j]);
		MAXMATH::AffinePartsM parts;
		MAXMATH::decompAffine(m, parts);
		const uint32 rotation[4] = { toBits(parts.q.x), toBits(parts.q.y), toBits(parts.q.z), toBits(parts.q.w) };
		const uint32 scale[3] = { toBits(parts.k.x), toBits(parts.k.y), toBits(parts.k.z) };
		const uint32 stretch[4] = { toBits(parts.u.x), toBits(parts.u.y), toBits(parts.u.z), toBits(parts.u.w) };
		const bool same = memcmp(rotation, c.Rotation, sizeof(rotation)) == 0 && memcmp(scale, c.Scale, sizeof(scale)) == 0
		    && memcmp(stretch, c.StretchRotation, sizeof(stretch)) == 0;
		if (same)
			continue;
		++wrong;
		// the first rows in full, the others counted
		if (wrong > 8)
			continue;
		std::string got, expected;
		for (int i = 0; i < 4; ++i)
		{
			got += hex(rotation[i]) + " ";
			expected += hex(c.Rotation[i]) + " ";
		}
		for (int i = 0; i < 3; ++i)
		{
			got += hex(scale[i]) + " ";
			expected += hex(c.Scale[i]) + " ";
		}
		for (int i = 0; i < 4; ++i)
		{
			got += hex(stretch[i]) + " ";
			expected += hex(c.StretchRotation[i]) + " ";
		}
		ADD_FAILURE() << "line " << c.Line << " (" << c.Kind << "): rotation part, scale part, stretch rotation\n  got      " << got
		              << "\n  expected " << expected;
	}
	EXPECT_EQ(0u, wrong) << "of " << cases.size() << " matrices";
}

/* end of file */
