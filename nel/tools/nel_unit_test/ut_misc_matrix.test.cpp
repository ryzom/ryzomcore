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

#include <gtest/gtest.h>

#include <cstring>

#include <nel/misc/types_nl.h>
#include <nel/misc/matrix.h>
#include <nel/misc/vector.h>
#include <nel/misc/vector_h.h>

namespace {

// the 16 floats of a matrix that is the identity but for its position
void expectIdentityWithPos(const float *m, float x, float y, float z)
{
	const float expected[16] = {
		1, 0, 0, 0,
		0, 1, 0, 0,
		0, 0, 1, 0,
		x, y, z, 1
	};
	for (uint i = 0; i < 16; ++i)
		EXPECT_EQ(expected[i], m[i]) << "float " << i;
}

} // namespace

// A matrix keeps the parts it has no use for unfilled, and the const members that give all 16 floats fill them:
// they give the same floats for a const matrix, and for the identity all code shares
TEST(CUTMiscMatrix, identityGivesItsFloats)
{
	expectIdentityWithPos(NLMISC::CMatrix::Identity.get(), 0, 0, 0);

	float m[16];
	memset(m, 0xff, sizeof(m));
	NLMISC::CMatrix::Identity.get(m);
	expectIdentityWithPos(m, 0, 0, 0);

	// a copy of it is an identity as any other
	NLMISC::CMatrix copy = NLMISC::CMatrix::Identity;
	expectIdentityWithPos(copy.get(), 0, 0, 0);
	copy.setPos(NLMISC::CVector(1, 2, 3));
	expectIdentityWithPos(copy.get(), 1, 2, 3);
	expectIdentityWithPos(NLMISC::CMatrix::Identity.get(), 0, 0, 0);
}

TEST(CUTMiscMatrix, constMatrixGivesItsFloats)
{
	const NLMISC::CMatrix identity;
	expectIdentityWithPos(identity.get(), 0, 0, 0);

	NLMISC::CMatrix build;
	build.setPos(NLMISC::CVector(4, 5, 6));
	const NLMISC::CMatrix moved = build;
	float m[16];
	memset(m, 0xff, sizeof(m));
	moved.get(m);
	expectIdentityWithPos(m, 4, 5, 6);
	expectIdentityWithPos(moved.inverted().get(), -4, -5, -6);
}

TEST(CUTMiscMatrix, identityInProducts)
{
	NLMISC::CMatrix moved;
	moved.setPos(NLMISC::CVector(7, 8, 9));
	expectIdentityWithPos((NLMISC::CMatrix::Identity * moved).get(), 7, 8, 9);
	expectIdentityWithPos((moved * NLMISC::CMatrix::Identity).get(), 7, 8, 9);
	expectIdentityWithPos(NLMISC::CMatrix::Identity.inverted().get(), 0, 0, 0);

	const NLMISC::CVector v = NLMISC::CMatrix::Identity * NLMISC::CVector(1, 2, 3);
	EXPECT_EQ(NLMISC::CVector(1, 2, 3), v);
	const NLMISC::CVectorH h = NLMISC::CMatrix::Identity * NLMISC::CVectorH(1, 2, 3, 1);
	EXPECT_EQ(1, h.x);
	EXPECT_EQ(2, h.y);
	EXPECT_EQ(3, h.z);
	EXPECT_EQ(1, h.w);
}
