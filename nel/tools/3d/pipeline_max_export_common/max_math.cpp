/**
 * \file max_math.cpp
 * \brief See max_math.h. The decomposition is a faithful float port of the Graphics Gems IV
 * "Polar Matrix Decomposition" reference code (Ken Shoemake), which is what the SDK's
 * decomp_affine wraps; the gems code carries no license restrictions ("free to reuse").
 *
 * composePRS and the input adapter of decompAffine are a pair: a node matrix is composed as the
 * modelling program composes it (the scale with its axis system, then the rotation, then the
 * position), and decomposed with the 3x3 transposed into the gems matrix and the rotation and
 * stretch quats conjugated back, which gives the parts the modelling program gives of its own
 * matrices. Never change one of the two alone (see both functions).
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Grok 4.5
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

#include <nel/misc/types_nl.h>
#include "max_math.h"

#include <cmath>
#include <cstring>

namespace MAXMATH {

Matrix3M Matrix3M::identity()
{
	Matrix3M r;
	memset(r.m, 0, sizeof(r.m));
	r.m[0][0] = r.m[1][1] = r.m[2][2] = 1.0f;
	return r;
}

Matrix3M operator*(const Matrix3M &a, const Matrix3M &b)
{
	// Max Matrix3 operator*: (a*b) applied to row vector v is (v*a)*b... The SDK stores the
	// product so that rows of the result = a.row[i] transformed by b; translation row picks up
	// b's translation.
	Matrix3M r;
	for (int i = 0; i < 4; ++i)
	{
		for (int j = 0; j < 3; ++j)
		{
			r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j];
		}
	}
	r.m[3][0] += b.m[3][0];
	r.m[3][1] += b.m[3][1];
	r.m[3][2] += b.m[3][2];
	return r;
}

Matrix3M inverseM3(const Matrix3M &a)
{
	// The inverse the modelling program makes of a matrix, to the bit: the cofactors in single precision, the
	// determinant expanded along the first column with its last two terms added first (a00 c00 + (a10 c01 + a20 c02),
	// the first row of the adjugate against the first column of the matrix), its reciprocal in single precision
	// multiplied in, the translation -T * inv3x3. Expanded along the first row the determinant rounds otherwise, and the
	// inverse of a turned and scaled matrix (the zorai council hall's) is off by one unit in the last place in most of its
	// entries; with its terms added from left to right, the inverses of 7 of the 112 matrices whose inverse the program
	// printed are (a lacustre lantern's among them).
	Matrix3M r;
	r.m[0][0] = a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1];
	r.m[0][1] = a.m[0][2] * a.m[2][1] - a.m[0][1] * a.m[2][2];
	r.m[0][2] = a.m[0][1] * a.m[1][2] - a.m[0][2] * a.m[1][1];
	r.m[1][0] = a.m[1][2] * a.m[2][0] - a.m[1][0] * a.m[2][2];
	r.m[1][1] = a.m[0][0] * a.m[2][2] - a.m[0][2] * a.m[2][0];
	r.m[1][2] = a.m[0][2] * a.m[1][0] - a.m[0][0] * a.m[1][2];
	r.m[2][0] = a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0];
	r.m[2][1] = a.m[0][1] * a.m[2][0] - a.m[0][0] * a.m[2][1];
	r.m[2][2] = a.m[0][0] * a.m[1][1] - a.m[0][1] * a.m[1][0];
	float det = a.m[0][0] * r.m[0][0] + (a.m[1][0] * r.m[0][1] + a.m[2][0] * r.m[0][2]);
	float ooDet = 1.0f / det;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			r.m[i][j] *= ooDet;
	// translation: -T * inv3x3
	r.m[3][0] = -(a.m[3][0] * r.m[0][0] + a.m[3][1] * r.m[1][0] + a.m[3][2] * r.m[2][0]);
	r.m[3][1] = -(a.m[3][0] * r.m[0][1] + a.m[3][1] * r.m[1][1] + a.m[3][2] * r.m[2][1]);
	r.m[3][2] = -(a.m[3][0] * r.m[0][2] + a.m[3][1] * r.m[1][2] + a.m[3][2] * r.m[2][2]);
	return r;
}

Matrix3M inverseM3(const Matrix3M &a, bool withoutScale)
{
	if (!withoutScale)
		return inverseM3(a);
	// The inverse of a matrix marked as without scale: the 3x3 transposed, the translation -T * transposed, every
	// operation in single precision
	Matrix3M r;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			r.m[i][j] = a.m[j][i];
	for (int j = 0; j < 3; ++j)
		r.m[3][j] = -(a.m[3][0] * r.m[0][j] + a.m[3][1] * r.m[1][j] + a.m[3][2] * r.m[2][j]);
	return r;
}

Matrix3M rotateAxisM3(const Matrix3M &m, int axis, double angle)
{
	Matrix3M r = Matrix3M::identity();
	float c = (float)cos(angle), s = (float)sin(angle);
	int a = (axis + 1) % 3, b = (axis + 2) % 3;
	r.m[a][a] = c; r.m[a][b] = s;
	r.m[b][a] = -s; r.m[b][b] = c;
	return m * r;
}

Matrix3M quatToMatrix3(const QuatM &q)
{
	// The rotation matrix the modelling program makes of a quaternion, to the bit: its quaternions follow the inverse
	// convention relative to the standard column-vector R(q) (the row matrix is the transpose of the usual form), and
	// the quaternion's length is divided out: s = 2 / n with n = ((yy + zz) + ww) + xx, every operation in single
	// precision in this order. The probe P_quat_matrix printed the matrices of 413 quaternions (unit, a few float steps
	// off unit, far from unit with squares that overflow or underflow single precision, with denormal components):
	// this order gives all of them, the next best 377. A stored quaternion is not always of unit length (an object
	// offset of 1.00044 squared): without the division its matrix scales by n. A quaternion of length zero gives the
	// identity, and one whose square overflows (n infinite) as well.
	Matrix3M r = Matrix3M::identity();
	const float x = q.x, y = q.y, z = q.z, w = q.w;
	const float n = ((y * y + z * z) + w * w) + x * x;
	const float s = n > 0.0f ? 2.0f / n : 0.0f;
	const float xs = x * s, ys = y * s, zs = z * s;
	const float wx = w * xs, wy = w * ys, wz = w * zs;
	const float xx = x * xs, xy = x * ys, xz = x * zs;
	const float yy = y * ys, yz = y * zs, zz = z * zs;
	// clang-format off
	r.m[0][0] = 1.0f - (yy + zz); r.m[0][1] = xy - wz;          r.m[0][2] = xz + wy;
	r.m[1][0] = xy + wz;          r.m[1][1] = 1.0f - (xx + zz); r.m[1][2] = yz - wx;
	r.m[2][0] = xz - wy;          r.m[2][1] = yz + wx;          r.m[2][2] = 1.0f - (xx + yy);
	// clang-format on
	r.m[3][0] = r.m[3][1] = r.m[3][2] = 0.0f;
	return r;
}

Matrix3M stretchM3(const ScaleValueM &scale)
{
	Matrix3M s = Matrix3M::identity();
	bool qIdentity = (scale.q.x == 0.0f && scale.q.y == 0.0f && scale.q.z == 0.0f);
	if (qIdentity)
	{
		s.m[0][0] = scale.s.x;
		s.m[1][1] = scale.s.y;
		s.m[2][2] = scale.s.z;
	}
	else
	{
		// Axis-system scale: stretch along the axis frame's axes.
		Matrix3M srtm = quatToMatrix3(scale.q);
		Matrix3M stm = Matrix3M::identity();
		stm.m[0][0] = scale.s.x;
		stm.m[1][1] = scale.s.y;
		stm.m[2][2] = scale.s.z;
		s = inverseM3(srtm) * stm * srtm;
	}
	return s;
}

Matrix3M composePRS(const Point3M &pos, const QuatM &rot, const ScaleValueM &scale)
{
	// The modelling program composes a position, a rotation and a scale as the scale first, then the rotation, then
	// the position: M = S * R * T in this row-vector convention, S being the stretch along the axes of the scale's
	// axis system (applyScale). A scale applied along world axes after a rotation is stored as such a turned stretch
	// and composed the same way: "rotation, then scale in the parent frame" describes how such a stored
	// value comes about, not how a stored value is composed.
	//
	// This order and the input adapter of decompAffine belong together. With both, the matrix is the modelling
	// program's and its decomposition gives back the stored rotation and stretch, as the decomposed values of the
	// reference outputs hold them. With one of the two alone, the decomposed values (the instances of an instance
	// group, the default transform of a shape, the transform of a glTF node, a bone) of every node whose rotation and
	// non-uniform scale do not commute get their scale along the wrong axes; with the rotation first and the rows of
	// the matrix copied into the decomposition, they are right but the matrix itself is not (a mesh through an object
	// offset or a modifier gizmo, the level of a LOD node, a collision mesh, the world matrix of a child).
	return applyPRS(Matrix3M::identity(), pos, rot, scale);
}

bool scaleAxisApplied(const ScaleValueM &scale)
{
	// The council hall and a jungle lift, whose axis quaternions have vector parts of 3e-8 and 3e-9 (and a w of one), and
	// a helmet whose vector part is 1.5e-7 (and w a float step below one) are their rows scaled: the program does not
	// turn by them. The smallest axis it was seen to turn by has a vector part of 2.6e-3. The tolerance between the two
	// is not known; 1e-6 per component is assumed.
	return fabs(scale.q.x) >= 1e-6f || fabs(scale.q.y) >= 1e-6f || fabs(scale.q.z) >= 1e-6f;
}

// The translation of a matrix moved by a position given in the matrix's own frame (pos * 3x3 added to the
// translation), every operation in single precision
static void preTranslate(Matrix3M &m, const Point3M &pos)
{
	for (int j = 0; j < 3; ++j)
	{
		const float t = pos.x * m.m[0][j] + pos.y * m.m[1][j] + pos.z * m.m[2][j];
		m.m[3][j] = m.m[3][j] + t;
	}
}

// The rows of the 3x3 of a matrix multiplied by the factors of a scale, one each
static void scaleRows(Matrix3M &m, const Point3M &s)
{
	const float f[3] = { s.x, s.y, s.z };
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			m.m[i][j] = m.m[i][j] * f[i];
}

QuatM inverseQuat(const QuatM &q)
{
	// The inverse of a quaternion as the modelling program makes it: the conjugate divided by the length squared, the
	// length squared and the quotients in double precision, each component rounded once; a quaternion of length zero
	// gives its conjugate. The four components of the 413 inverses the probe P_quat_matrix printed, to the bit.
	const double n = (double)q.w * q.w + (double)q.x * q.x + (double)q.y * q.y + (double)q.z * q.z;
	QuatM r;
	if (n == 0.0)
	{
		r.x = -q.x;
		r.y = -q.y;
		r.z = -q.z;
		r.w = q.w;
		return r;
	}
	r.x = (float)(-q.x / n);
	r.y = (float)(-q.y / n);
	r.z = (float)(-q.z / n);
	r.w = (float)(q.w / n);
	return r;
}

QuatM matrixToQuat(const Matrix3M &m)
{
	// The quaternion the modelling program makes of a matrix, to the bit: the trace summed in single precision, (m00 +
	// m11) + m22; for a trace strictly positive the w component leads, s = sqrt(trace + 1) with the argument and the
	// root in double precision rounded once, w = s / 2, the others the differences of the opposite entries times 0.5 / s,
	// in single precision; otherwise the largest diagonal entry leads (x, then y if m11 > m00, then z if m22 is greater
	// still), s = sqrt((mii - (mjj + mkk)) + 1) with its argument wholly in double precision. The probe P_quat_matrix
	// printed the quaternion the program made back of the matrices of 413 quaternions: this gives all of them (the
	// infinite matrices of the quaternions whose squares overflow give not a number in every component); with the inner
	// sum and difference in single precision 403, every operation in single precision 373, the trace test >= 0 411. The
	// quaternion of an Euler XYZ controller is this of its angle matrix: the 13 controllers the probe P_scale_axis printed.
	QuatM q;
	const float trace = (m.m[0][0] + m.m[1][1]) + m.m[2][2];
	if (trace > 0.0f)
	{
		const float s = (float)sqrt((double)trace + 1.0);
		const float r = 0.5f / s;
		q.w = s * 0.5f;
		q.x = (m.m[2][1] - m.m[1][2]) * r;
		q.y = (m.m[0][2] - m.m[2][0]) * r;
		q.z = (m.m[1][0] - m.m[0][1]) * r;
		return q;
	}
	int i = 0;
	if (m.m[1][1] > m.m[0][0])
		i = 1;
	if (m.m[2][2] > m.m[i][i])
		i = 2;
	const int j = (i + 1) % 3, k = (i + 2) % 3;
	const float s = (float)sqrt(((double)m.m[i][i] - ((double)m.m[j][j] + (double)m.m[k][k])) + 1.0);
	const float r = 0.5f / s;
	float v[3];
	v[i] = s * 0.5f;
	v[j] = (m.m[i][j] + m.m[j][i]) * r;
	v[k] = (m.m[k][i] + m.m[i][k]) * r;
	q.x = v[0];
	q.y = v[1];
	q.z = v[2];
	q.w = (m.m[k][j] - m.m[j][k]) * r;
	return q;
}

Matrix3M composeWithTurnedScaleAxis(const Matrix3M &m, const ScaleValueM &scale)
{
	// The modelling program applies a scale whose axis system is turned to the matrix the rotation left (or the Look At
	// made): it turns the matrix by the matrix of the axis system's quaternion, scales its rows, and turns it back by the
	// matrix of the inverse quaternion (not the inverse of the matrix, not the conjugate's matrix), every product in
	// single precision. The probe P_scale_axis2 made the candidates with the program's own operations: this one, and
	// the same as preRotate, preScale and preRotate by the inverse, are its node matrix on all 23 nodes made for the
	// purpose; with the program's own axis matrices and inverse quaternion matrices it is bit for bit on all of them. The
	// two quaternion matrices are those of quatToMatrix3 and inverseQuat (both determined by the probe P_quat_matrix):
	// the composition is then the program's on the 31 printed nodes with a turned axis system and on the 6 Look At nodes
	// under turned fathers (their scale has a turned axis system).
	const QuatM back = inverseQuat(scale.q);
	Matrix3M t = quatToMatrix3(scale.q) * m;
	scaleRows(t, scale.s);
	return quatToMatrix3(back) * t;
}

Matrix3M applyScale(const Matrix3M &m, const ScaleValueM &scale)
{
	// A scale of one is not applied, whatever its axis system (an Euler XYZ node with factors of one and an axis system
	// turned by 1e-8 radians is its rotated matrix to the bit, and keeps the program's mark of a matrix without scale,
	// see inverseM3); an axis system turned by almost nothing is not turned (scaleAxisApplied).
	if (scale.s.x == 1.0f && scale.s.y == 1.0f && scale.s.z == 1.0f)
		return m;
	Matrix3M r = m;
	if (!scaleAxisApplied(scale))
	{
		scaleRows(r, scale.s);
		return r;
	}
	return composeWithTurnedScaleAxis(r, scale);
}

Matrix3M applyPRS(const Matrix3M &base, const Point3M &pos, const QuatM &rot, const ScaleValueM &scale)
{
	return applyPRS(base, pos, quatToMatrix3(rot), scale);
}

Matrix3M applyPRS(const Matrix3M &base, const Point3M &pos, const Matrix3M &rotation, const ScaleValueM &scale)
{
	// The position, the rotation and the scale applied to the matrix in turn, as the modelling program's position,
	// rotation and scale controllers apply their values to the matrix they are given: the position moves its
	// translation, the rotation matrix multiplies it from the left (a full product, every term rounded), the scale
	// multiplies its rows. To the bit, the signs of zero included, on the thirteen nodes without a turned scale axis
	// the program printed (on the one node under a father the matrix then multiplied by the father's gives the same
	// bits: the order with the father is not decided by them).
	Matrix3M m = base;
	preTranslate(m, pos);
	m = rotation * m;
	return applyScale(m, scale);
}

Matrix3M objectMatrix(const Matrix3M &nodeTM, const Point3M &pos, const QuatM &rot, const ScaleValueM &scale)
{
	// The object offset applied to the node matrix as applyPRS applies a node's values, except that an offset without
	// rotation turns nothing: the rotation's product is left out, as the program's object matrices show (with it the
	// signs of the node matrix's zeros change). To the bit on the ten object matrices the program printed.
	Matrix3M m = nodeTM;
	preTranslate(m, pos);
	if (rot.x != 0.0f || rot.y != 0.0f || rot.z != 0.0f)
		m = quatToMatrix3(rot) * m;
	return applyScale(m, scale);
}

Point3M transformPoint(const Point3M &v, const Matrix3M &m)
{
	// Max Point3 * Matrix3: per component x*m[0][j] + y*m[1][j] + z*m[2][j] + m[3][j].
	Point3M r;
	r.x = v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + m.m[3][0];
	r.y = v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + m.m[3][1];
	r.z = v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + m.m[3][2];
	return r;
}

Point3M normalizedM3(const Point3M &v)
{
	// Multiplied with the reciprocal of its length (the length from the sum of the squares in double precision, rounded to
	// float, and its reciprocal rounded to float), each product rounded to float
	Point3M r = v;
	const float len = (float)sqrt((double)v.x * v.x + (double)v.y * v.y + (double)v.z * v.z);
	if (len > 0.f)
	{
		const float inv = (float)(1.0 / (double)len);
		r.x = floatMul(v.x, inv);
		r.y = floatMul(v.y, inv);
		r.z = floatMul(v.z, inv);
	}
	return r;
}

Point3M faceCross(const Point3M &v0, const Point3M &v1, const Point3M &v2)
{
	// The edges v2 - v1 and v0 - v1 and their cross product in single precision, each product and each difference rounded
	// to float. The edges v1 - v0 and v2 - v1 give the same numbers but not always the same signs of zero. Each operation
	// is done in double and rounded to float explicitly, so that extended registers do not change the result, and the
	// product of two floats is exact in double, so that a fused multiply-add does not either.
	const float ax = floatSub(v2.x, v1.x), ay = floatSub(v2.y, v1.y), az = floatSub(v2.z, v1.z);
	const float bx = floatSub(v0.x, v1.x), by = floatSub(v0.y, v1.y), bz = floatSub(v0.z, v1.z);
	Point3M n;
	n.x = floatSub(floatMul(ay, bz), floatMul(az, by));
	n.y = floatSub(floatMul(az, bx), floatMul(ax, bz));
	n.z = floatSub(floatMul(ax, by), floatMul(ay, bx));
	return n;
}

Point3M faceNormal(const Point3M &v0, const Point3M &v1, const Point3M &v2)
{
	return normalizedM3(faceCross(v0, v1, v2));
}

// ---------------------------------------------------------------------------------------------
// The decomposition of an affine matrix by Shoemake and Duff ("Matrix animation and polar decomposition", Graphics
// Gems IV: decomp_affine, polar_decomp, spect_decomp, snuggle, Qt_FromMatrix), in the arithmetic of the modelling
// program's build of it, to the bit. HMatrix is the published 4x4 float in the column-vector convention (the
// translation in column W); decompAffine transposes the row-vector matrix into it (see there).
//
// The program's code computes what the published source types as float in single precision, one rounding per
// operation, and what it types as double, or mixes with a double constant, a double variable or a library function,
// in double precision throughout, the float operands widened and nothing rounded before the result is stored; a
// float result that the next statements use at once is not rounded between them (gamma), and a float sum that two
// expressions share is rounded where it is kept (the sum of two diagonal entries in Qt_FromMatrix). The sums of
// three and four float products are not all added in the order of the published source; each order here is the one
// that gives the program's parts.
//
// Decided by the parts the program printed (each float as its 32 bits) of 650 matrices made for the purpose (a
// stretch with off-diagonal entries of 2^-30 to 2^-20 beside equal, two equal and three different factors: the
// spectral step, the snuggle and the quaternion products alone), of 366 node matrices and of 719 matrices of the
// earlier listings (rotations, scales with turned axis systems, reflections, sheared matrices): all 1735, and every
// statement named below changes parts of them when its precision or its order is changed. Not decided by any of them,
// and left as the published source has it: the order of the three absolute values in a norm, the comparison that ends
// the polar iteration (in double), the order of the ties between the three magnitudes of the snuggle, and the two
// rank-deficient cases (doRank1, doRank2), which no printed matrix reaches.
//
// The single precision operations are written as the double operation rounded by a cast (the sum, difference or
// product of two floats rounded to double and then to float is the float operation), and no product of two doubles is
// left where a compiler may fuse it into a sum, so the result does not depend on how the build evaluates float
// expressions.

typedef float HMatrix[4][4];

struct QuatG
{
	float x, y, z, w;
};

enum { QX = 0, QY = 1, QZ = 2, QW = 3 };

// a + b, a - b and a * b in single precision
static float fAdd(float a, float b)
{
	return (float)((double)a + (double)b);
}

static float fSub(float a, float b)
{
	return (float)((double)a - (double)b);
}

static float fMul(float a, float b)
{
	return (float)((double)a * (double)b);
}

// a * b in double precision, rounded before it is used (a compiler must not fuse it into the sum it is added to)
static double dMul(double a, double b)
{
	volatile double r = a * b;
	return r;
}

static QuatG qtMake(float x, float y, float z, float w)
{
	QuatG q;
	q.x = x; q.y = y; q.z = z; q.w = w;
	return q;
}

static QuatG qtConj(const QuatG &q)
{
	return qtMake(-q.x, -q.y, -q.z, q.w);
}

// The product of two quaternions, in single precision. w subtracts its three products from the first in turn; each of
// the other components adds the product with the right w, the first product of the cross term, the product with the
// left w, and subtracts the second product of the cross term, in this order. (The 807 printed matrices with three
// different factors show the product alone: of the fifteen orders of four terms, this one gives x and z of all of
// them, and the product of a quaternion with its own conjugate, which the snuggle makes for three equal factors, is
// then not exactly the identity, as printed for 104 matrices.)
static QuatG qtMul(const QuatG &qL, const QuatG &qR)
{
	QuatG qq;
	qq.w = fSub(fSub(fSub(fMul(qL.w, qR.w), fMul(qL.x, qR.x)), fMul(qL.y, qR.y)), fMul(qL.z, qR.z));
	qq.x = fSub(fAdd(fAdd(fMul(qL.x, qR.w), fMul(qL.y, qR.z)), fMul(qL.w, qR.x)), fMul(qL.z, qR.y));
	qq.y = fSub(fAdd(fAdd(fMul(qL.y, qR.w), fMul(qL.z, qR.x)), fMul(qL.w, qR.y)), fMul(qL.x, qR.z));
	qq.z = fSub(fAdd(fAdd(fMul(qL.z, qR.w), fMul(qL.x, qR.y)), fMul(qL.w, qR.z)), fMul(qL.y, qR.x));
	return qq;
}

// The largest sum of the absolute values of a column (tpose) or a row: the three added in double, the sum rounded to
// single where it is stored
static float matNorm(const HMatrix M, int tpose)
{
	float sum, max = 0.0f;
	for (int i = 0; i < 3; ++i)
	{
		if (tpose) sum = (float)((fabs((double)M[0][i]) + fabs((double)M[1][i])) + fabs((double)M[2][i]));
		else sum = (float)((fabs((double)M[i][0]) + fabs((double)M[i][1])) + fabs((double)M[i][2]));
		if (max < sum) max = sum;
	}
	return max;
}

static float normInf(const HMatrix M) { return matNorm(M, 0); }
static float normOne(const HMatrix M) { return matNorm(M, 1); }

static int findMaxCol(const HMatrix M)
{
	float abs, max = 0.0f;
	int col = -1;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
		{
			abs = M[i][j];
			if (abs < 0.0f) abs = -abs;
			if (abs > max) { max = abs; col = j; }
		}
	return col;
}

static void makeReflector(const float *v, float *u)
{
	float s = (float)sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	u[0] = v[0];
	u[1] = v[1];
	u[2] = v[2] + ((v[2] < 0.0f) ? -s : s);
	s = (float)sqrt(2.0f / (u[0] * u[0] + u[1] * u[1] + u[2] * u[2]));
	u[0] = u[0] * s;
	u[1] = u[1] * s;
	u[2] = u[2] * s;
}

static void reflectCols(HMatrix M, const float *u)
{
	for (int i = 0; i < 3; ++i)
	{
		float s = u[0] * M[0][i] + u[1] * M[1][i] + u[2] * M[2][i];
		for (int j = 0; j < 3; ++j)
			M[j][i] -= u[j] * s;
	}
}

static void reflectRows(HMatrix M, const float *u)
{
	for (int i = 0; i < 3; ++i)
	{
		float s = u[0] * M[i][0] + u[1] * M[i][1] + u[2] * M[i][2];
		for (int j = 0; j < 3; ++j)
			M[i][j] -= u[j] * s;
	}
}

// The cross product in single precision: each component the difference of two rounded products
static void vcross(const float *va, const float *vb, float *v)
{
	v[0] = fSub(fMul(va[1], vb[2]), fMul(va[2], vb[1]));
	v[1] = fSub(fMul(va[2], vb[0]), fMul(va[0], vb[2]));
	v[2] = fSub(fMul(va[0], vb[1]), fMul(va[1], vb[0]));
}

// The dot product in single precision, its last two products added first
static float vdot(const float *va, const float *vb)
{
	return fAdd(fMul(va[0], vb[0]), fAdd(fMul(va[1], vb[1]), fMul(va[2], vb[2])));
}

static void adjointTranspose(const HMatrix M, HMatrix MadjT)
{
	vcross(M[1], M[2], MadjT[0]);
	vcross(M[2], M[0], MadjT[1]);
	vcross(M[0], M[1], MadjT[2]);
}

static void matTpose(HMatrix AT, const HMatrix A)
{
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			AT[i][j] = A[j][i];
}

static void matCopyEq(HMatrix C, const HMatrix A)
{
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			C[i][j] = A[i][j];
}

static void matPad(HMatrix A)
{
	A[QW][QX] = A[QX][QW] = A[QW][QY] = A[QY][QW] = A[QW][QZ] = A[QZ][QW] = 0.0f;
	A[QW][QW] = 1.0f;
}

// The product of two 3x3 matrices in single precision. An entry of the first two columns adds its last two products
// first, an entry of the third column its first and third.
static void matMultEq(const HMatrix A, const HMatrix B, HMatrix AB)
{
	for (int i = 0; i < 3; ++i)
	{
		for (int j = 0; j < 3; ++j)
		{
			const float t0 = fMul(A[i][0], B[0][j]), t1 = fMul(A[i][1], B[1][j]), t2 = fMul(A[i][2], B[2][j]);
			AB[i][j] = (j == 2) ? fAdd(fAdd(t0, t2), t1) : fAdd(t0, fAdd(t1, t2));
		}
	}
}

// The rank-deficient special cases of the polar decomposition. No matrix the program printed reaches them: they are
// the published statements in single precision.
static void doRank1(HMatrix M, HMatrix Q)
{
	float v1[3], v2[3], s;
	int col;
	// Q = identity
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			Q[i][j] = (i == j) ? 1.0f : 0.0f;
	// If rank(M) is 1, we should find a non-zero column in M
	col = findMaxCol(M);
	if (col < 0) return; // rank 0
	v1[0] = M[0][col]; v1[1] = M[1][col]; v1[2] = M[2][col];
	makeReflector(v1, v1); reflectCols(M, v1);
	v2[0] = M[2][0]; v2[1] = M[2][1]; v2[2] = M[2][2];
	makeReflector(v2, v2); reflectRows(M, v2);
	s = M[2][2];
	if (s < 0.0f) Q[2][2] = -1.0f;
	reflectCols(Q, v1); reflectRows(Q, v2);
}

static void doRank2(HMatrix M, const HMatrix MadjT, HMatrix Q)
{
	float v1[3], v2[3];
	float w, x, y, z, c, s, d;
	int col;
	// If rank(M) is 2, we should find a non-zero column in MadjT
	col = findMaxCol(MadjT);
	if (col < 0) { doRank1(M, Q); return; } // rank < 2
	v1[0] = MadjT[0][col]; v1[1] = MadjT[1][col]; v1[2] = MadjT[2][col];
	makeReflector(v1, v1); reflectCols(M, v1);
	vcross(M[0], M[1], v2);
	makeReflector(v2, v2); reflectRows(M, v2);
	w = M[0][0]; x = M[0][1]; y = M[1][0]; z = M[1][1];
	if (w * z > x * y)
	{
		c = z + w; s = y - x; d = (float)sqrt(c * c + s * s); c = c / d; s = s / d;
		Q[0][0] = Q[1][1] = c; Q[0][1] = -s; Q[1][0] = s;
	}
	else
	{
		c = z - w; s = y + x; d = (float)sqrt(c * c + s * s); c = c / d; s = s / d;
		Q[0][0] = c; Q[1][1] = -c; Q[0][1] = Q[1][0] = s;
	}
	Q[0][2] = Q[2][0] = Q[1][2] = Q[2][1] = 0.0f; Q[2][2] = 1.0f;
	reflectCols(Q, v1); reflectRows(Q, v2);
}

// The polar decomposition of M into Q * S; returns the determinant of M.
//
// The adjoint transpose, the determinant (vdot), the update of Mk and its difference with the matrix before are single
// precision operations. The norms add in double. gamma is double from its first product on, the two products of norms
// included, and is not rounded before g1 and g2 are made of it: g1 = gamma * 0.5 and g2 = 0.5 / (gamma * det), the
// product in double, each rounded where it is stored. With gamma rounded first, the rotation part of 483 of the 1735
// printed matrices changes.
static float polarDecomp(const HMatrix M, HMatrix Q, HMatrix S)
{
	HMatrix Mk, MadjTk, Ek;
	float det, M_one, M_inf, MadjT_one, MadjT_inf, E_one, g1, g2;
	matTpose(Mk, M);
	M_one = normOne(Mk);
	M_inf = normInf(Mk);
	do
	{
		adjointTranspose(Mk, MadjTk);
		det = vdot(Mk[0], MadjTk[0]);
		if (det == 0.0f) { doRank2(Mk, MadjTk, Mk); break; }
		MadjT_one = normOne(MadjTk);
		MadjT_inf = normInf(MadjTk);
		const double ratio = ((double)MadjT_one * (double)MadjT_inf) / ((double)M_one * (double)M_inf);
		const double gamma = sqrt(sqrt(ratio) / fabs((double)det));
		g1 = (float)(gamma * 0.5);
		g2 = (float)(0.5 / dMul(gamma, (double)det));
		matCopyEq(Ek, Mk);
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				Mk[i][j] = fAdd(fMul(g1, Mk[i][j]), fMul(g2, MadjTk[i][j]));
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				Ek[i][j] = fSub(Ek[i][j], Mk[i][j]);
		E_one = normOne(Ek);
		M_one = normOne(Mk);
		M_inf = normInf(Mk);
	} while ((double)E_one > dMul((double)M_one, 1.0e-6));
	matTpose(Q, Mk); matPad(Q);
	matMultEq(Mk, M, S); matPad(S);
	for (int i = 0; i < 3; ++i)
		for (int j = i; j < 3; ++j)
			S[i][j] = S[j][i] = (float)(0.5 * ((double)S[i][j] + (double)S[j][i]));
	return det;
}

// The quaternion of a rotation matrix (Qt_FromMatrix, column-vector convention; the matrix's W entry is one), in
// double, each component rounded once. The sum of the diagonal entries Y and Z is one float, which the trace and the
// radicand of the case X share: it is rounded to single, and the entry X is added to it, or it is subtracted from the
// entry X, in double. (The turns about one axis whose matrix the polar step leaves as it is show the conversion alone:
// with the trace summed in double their rotation part is wrong for some, with every sum in single for others; the
// case X was then wrong by one unit in the last place for the 16 printed matrices that reach it, and right with the
// shared sum.)
static QuatG qtFromMatrix(const HMatrix mat)
{
	QuatG qu;
	const float sumYZ = fAdd(mat[QY][QY], mat[QZ][QZ]);
	const double tr = (double)mat[QX][QX] + (double)sumYZ;
	double s;
	if (tr >= 0.0)
	{
		s = sqrt(tr + 1.0);
		qu.w = (float)(s * 0.5);
		s = 0.5 / s;
		qu.x = (float)dMul((double)mat[QZ][QY] - (double)mat[QY][QZ], s);
		qu.y = (float)dMul((double)mat[QX][QZ] - (double)mat[QZ][QX], s);
		qu.z = (float)dMul((double)mat[QY][QX] - (double)mat[QX][QY], s);
	}
	else
	{
		int h = QX;
		if (mat[QY][QY] > mat[QX][QX]) h = QY;
		if (mat[QZ][QZ] > mat[h][h]) h = QZ;
		switch (h)
		{
		case QX:
			s = sqrt(((double)mat[QX][QX] - (double)sumYZ) + 1.0);
			qu.x = (float)(s * 0.5);
			s = 0.5 / s;
			qu.y = (float)dMul((double)mat[QX][QY] + (double)mat[QY][QX], s);
			qu.z = (float)dMul((double)mat[QZ][QX] + (double)mat[QX][QZ], s);
			qu.w = (float)dMul((double)mat[QZ][QY] - (double)mat[QY][QZ], s);
			break;
		case QY:
			s = sqrt(((double)mat[QY][QY] - ((double)mat[QZ][QZ] + (double)mat[QX][QX])) + 1.0);
			qu.y = (float)(s * 0.5);
			s = 0.5 / s;
			qu.z = (float)dMul((double)mat[QY][QZ] + (double)mat[QZ][QY], s);
			qu.x = (float)dMul((double)mat[QX][QY] + (double)mat[QY][QX], s);
			qu.w = (float)dMul((double)mat[QX][QZ] - (double)mat[QZ][QX], s);
			break;
		default:
			s = sqrt(((double)mat[QZ][QZ] - ((double)mat[QX][QX] + (double)mat[QY][QY])) + 1.0);
			qu.z = (float)(s * 0.5);
			s = 0.5 / s;
			qu.x = (float)dMul((double)mat[QZ][QX] + (double)mat[QX][QZ], s);
			qu.y = (float)dMul((double)mat[QY][QZ] + (double)mat[QZ][QY], s);
			qu.w = (float)dMul((double)mat[QY][QX] - (double)mat[QX][QY], s);
			break;
		}
	}
	return qu;
}

// The spectral decomposition of the symmetric S: the factors in kOut, the rotation of the eigenvectors accumulated in
// U (Jacobi sweeps). Everything in double, the sum that ends the sweeps not rounded to single before it is compared
// with zero, and an entry of U rounded once, where it is stored: the old entry less (or plus) the whole product, in
// double.
static void spectDecomp(const HMatrix S, HMatrix U, float kOut[3])
{
	double Diag[3], OffD[3];
	double g, h, fabsh, fabsOffDi, t, theta, c, s, tau, ta, OffDq, a, b;
	static const int nxt[] = { QY, QZ, QX };
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			U[i][j] = (i == j) ? 1.0f : 0.0f;
	matPad(U);
	Diag[QX] = S[QX][QX]; Diag[QY] = S[QY][QY]; Diag[QZ] = S[QZ][QZ];
	OffD[QX] = S[QY][QZ]; OffD[QY] = S[QZ][QX]; OffD[QZ] = S[QX][QY];
	for (int sweep = 20; sweep > 0; --sweep)
	{
		const double sm = (fabs(OffD[QX]) + fabs(OffD[QY])) + fabs(OffD[QZ]);
		if (sm == 0.0) break;
		for (int i = QZ; i >= QX; --i)
		{
			int p = nxt[i];
			int q = nxt[p];
			fabsOffDi = fabs(OffD[i]);
			g = dMul(100.0, fabsOffDi);
			if (fabsOffDi > 0.0)
			{
				h = Diag[q] - Diag[p];
				fabsh = fabs(h);
				if (fabsh + g == fabsh)
				{
					t = OffD[i] / h;
				}
				else
				{
					theta = (0.5 * h) / OffD[i];
					t = 1.0 / (fabs(theta) + sqrt(dMul(theta, theta) + 1.0));
					if (theta < 0.0) t = -t;
				}
				c = 1.0 / sqrt(dMul(t, t) + 1.0);
				s = dMul(t, c);
				tau = s / (c + 1.0);
				ta = dMul(t, OffD[i]);
				OffD[i] = 0.0;
				Diag[p] -= ta;
				Diag[q] += ta;
				OffDq = OffD[q];
				OffD[q] -= dMul(s, OffD[p] + dMul(tau, OffD[q]));
				OffD[p] += dMul(s, OffDq - dMul(tau, OffD[p]));
				for (int j = QZ; j >= QX; --j)
				{
					a = U[j][p];
					b = U[j][q];
					U[j][p] = (float)(a - dMul(s, b + dMul(tau, a)));
					U[j][q] = (float)(b + dMul(s, a - dMul(tau, b)));
				}
			}
		}
	}
	kOut[0] = (float)Diag[QX];
	kOut[1] = (float)Diag[QY];
	kOut[2] = (float)Diag[QZ];
}

// snuggle: given the stretch rotation q and the factors k, the rotation p that permutes the axes so that q * p is as
// close to the identity as the equal factors allow, the factors permuted to match. The quaternion products are
// qtMul's, in single precision, but for one: with two equal factors, the product q * p whose z and w give the turn
// about the axis that is left is made in double and is not rounded before the two quotients, each of which is rounded
// once. The magnitudes that choose the axes are in double; so are the sums that choose among the 24 axis rotations
// for three different factors, where the square root of one half is the float constant widened, not the double
// constant (with the double constant, the stretch rotation of 48 of the printed matrices changes: their three sums
// are equal but for it).
static QuatG snuggle(QuatG q, float k[3])
{
#define SQRTHALF 0.7071067811865475244f
#define sgnf(n, v) ((n) ? -(v) : (v))
#define swapf(a, i, j) { a[3] = a[i]; a[i] = a[j]; a[j] = a[3]; }
#define cyclef(a, p)                                        \
	if (p) { a[3] = a[0]; a[0] = a[1]; a[1] = a[2]; a[2] = a[3]; } \
	else   { a[3] = a[2]; a[2] = a[1]; a[1] = a[0]; a[0] = a[3]; }

	QuatG p;
	float ka[4];
	int turn = -1;
	ka[QX] = k[0]; ka[QY] = k[1]; ka[QZ] = k[2];
	if (ka[QX] == ka[QY])
	{
		if (ka[QX] == ka[QZ]) turn = QW;
		else turn = QZ;
	}
	else
	{
		if (ka[QX] == ka[QZ]) turn = QY;
		else if (ka[QY] == ka[QZ]) turn = QX;
	}
	if (turn >= 0)
	{
		QuatG qtoz;
		unsigned neg[3], win;
		double mag[3], t;
		static const QuatG qxtoz = { 0.0f, SQRTHALF, 0.0f, SQRTHALF };
		static const QuatG qytoz = { SQRTHALF, 0.0f, 0.0f, SQRTHALF };
		static const QuatG qppmm = { 0.5f, 0.5f, -0.5f, -0.5f };
		static const QuatG qpppp = { 0.5f, 0.5f, 0.5f, 0.5f };
		static const QuatG qmpmm = { -0.5f, 0.5f, -0.5f, -0.5f };
		static const QuatG qpppm = { 0.5f, 0.5f, 0.5f, -0.5f };
		static const QuatG q0001 = { 0.0f, 0.0f, 0.0f, 1.0f };
		static const QuatG q1000 = { 1.0f, 0.0f, 0.0f, 0.0f };
		switch (turn)
		{
		default:
			return qtConj(q);
		case QX:
			qtoz = qxtoz;
			q = qtMul(q, qtoz);
			swapf(ka, QX, QZ)
			break;
		case QY:
			qtoz = qytoz;
			q = qtMul(q, qtoz);
			swapf(ka, QY, QZ)
			break;
		case QZ:
			qtoz = q0001;
			break;
		}
		q = qtConj(q);
		// the products of two floats are exact in double
		mag[0] = ((double)q.z * q.z + (double)q.w * q.w) - 0.5;
		mag[1] = (double)q.x * q.z - (double)q.y * q.w;
		mag[2] = (double)q.y * q.z + (double)q.x * q.w;
		for (int i = 0; i < 3; ++i)
		{
			neg[i] = (mag[i] < 0.0);
			if (neg[i]) mag[i] = -mag[i];
		}
		if (mag[0] > mag[1])
		{
			if (mag[0] > mag[2]) win = 0;
			else win = 2;
		}
		else
		{
			if (mag[1] > mag[2]) win = 1;
			else win = 2;
		}
		switch (win)
		{
		case 0:
			if (neg[0]) p = q1000; else p = q0001;
			break;
		case 1:
			if (neg[1]) p = qppmm; else p = qpppp;
			cyclef(ka, 0)
			break;
		default:
			if (neg[2]) p = qmpmm; else p = qpppm;
			cyclef(ka, 1)
			break;
		}
		// z and w of q * p in double (a component of p is zero, one half or one: the products are exact)
		const double qpz = (((double)q.w * p.z + (double)q.z * p.w) + (double)q.x * p.y) - (double)q.y * p.x;
		const double qpw = (((double)q.w * p.w - (double)q.x * p.x) - (double)q.y * p.y) - (double)q.z * p.z;
		t = sqrt(mag[win] + 0.5);
		p = qtMul(p, qtMake(0.0f, 0.0f, (float)(-qpz / t), (float)(qpw / t)));
		p = qtMul(qtoz, qtConj(p));
	}
	else
	{
		float qa[4], pa[4];
		unsigned lo, hi, neg[4], par = 0;
		double all, big, two;
		qa[0] = q.x; qa[1] = q.y; qa[2] = q.z; qa[3] = q.w;
		for (int i = 0; i < 4; ++i)
		{
			pa[i] = 0.0f;
			neg[i] = (qa[i] < 0.0f);
			if (neg[i]) qa[i] = -qa[i];
			par ^= neg[i];
		}
		// Find the two largest components, indices in hi and lo
		if (qa[0] > qa[1]) lo = 0;
		else lo = 1;
		if (qa[2] > qa[3]) hi = 2;
		else hi = 3;
		if (qa[lo] > qa[hi])
		{
			if (qa[lo ^ 1] > qa[hi]) { hi = lo; lo ^= 1; }
			else { hi ^= lo; lo ^= hi; hi ^= lo; }
		}
		else
		{
			if (qa[hi ^ 1] > qa[lo]) lo = hi ^ 1;
		}
		all = dMul((((double)qa[0] + (double)qa[1]) + (double)qa[2]) + (double)qa[3], 0.5);
		two = dMul((double)qa[hi] + (double)qa[lo], (double)SQRTHALF);
		big = qa[hi];
		if (all > two)
		{
			if (all > big)
			{
				// all
				for (int i = 0; i < 4; ++i)
					pa[i] = sgnf(neg[i], 0.5f);
				cyclef(ka, par)
			}
			else
			{
				// big
				pa[hi] = sgnf(neg[hi], 1.0f);
			}
		}
		else
		{
			if (two > big)
			{
				// two
				pa[hi] = sgnf(neg[hi], SQRTHALF);
				pa[lo] = sgnf(neg[lo], SQRTHALF);
				if (lo > hi) { hi ^= lo; lo ^= hi; hi ^= lo; }
				if (hi == QW)
				{
					static const unsigned hipick[] = { 1, 2, 0 };
					hi = hipick[lo];
					lo = 3 - hi - lo;
				}
				swapf(ka, hi, lo)
			}
			else
			{
				// big
				pa[hi] = sgnf(neg[hi], 1.0f);
			}
		}
		p.x = -pa[0]; p.y = -pa[1]; p.z = -pa[2]; p.w = pa[3];
	}
	k[0] = ka[QX]; k[1] = ka[QY]; k[2] = ka[QZ];
	return p;

#undef SQRTHALF
#undef sgnf
#undef swapf
#undef cyclef
}

void decompAffine(const Matrix3M &a, AffinePartsM &parts)
{
	// The input adapter of the modelling program's decomposition: the 3x3 of the row-vector matrix transposed into
	// the gems matrix (column vectors, the translation in column W), and the rotation and the stretch rotation
	// conjugated at the end, back into the convention of quatToMatrix3. The parts then recompose the matrix scale
	// first, Inverse(srtm) * stm * srtm * rtm * ftm * ptm, and for a matrix of composePRS they are its stored rotation
	// and stretch.
	//
	// This adapter and the order of composePRS belong together. With both, the decomposed values (the instances of an
	// instance group, the default transform of a shape, the transform of a glTF node, a bone) are the stored ones, as
	// the reference outputs hold them. With this adapter alone (composePRS putting the rotation first) or composePRS
	// alone (the rows of the matrix copied into the gems matrix), every node whose rotation and non-uniform scale do
	// not commute gets its decomposed scale along the wrong axes.
	HMatrix A, Q, S, U;
	for (int i = 0; i < 3; ++i)
	{
		for (int j = 0; j < 3; ++j)
			A[i][j] = a.m[j][i];
		A[i][3] = a.m[3][i];
	}
	A[3][0] = A[3][1] = A[3][2] = 0.0f;
	A[3][3] = 1.0f;

	parts.t.x = a.m[3][0];
	parts.t.y = a.m[3][1];
	parts.t.z = a.m[3][2];

	float det = polarDecomp(A, Q, S);
	QuatG q, u, p;
	if (det < 0.0f)
	{
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				Q[i][j] = -Q[i][j];
		parts.f = -1.0f;
	}
	else
	{
		parts.f = 1.0f;
	}
	q = qtFromMatrix(Q);
	float k[3];
	spectDecomp(S, U, k);
	u = qtFromMatrix(U);
	p = snuggle(u, k);
	u = qtMul(u, p);

	// Back from the gems convention (column vectors) into that of quatToMatrix3. The signs of the zeros are the
	// arithmetic's: a matrix without rotation gives (-0, -0, -0, 1) for both quaternions, as the program prints and
	// the reference shapes hold ((-0, -0, -0, -1) as a NeL default rotation), a reflection whose rotation is a half
	// turn about X (+0, +0) for y and z.
	q = qtConj(q);
	u = qtConj(u);

	parts.q.x = q.x; parts.q.y = q.y; parts.q.z = q.z; parts.q.w = q.w;
	parts.u.x = u.x; parts.u.y = u.y; parts.u.z = u.z; parts.u.w = u.w;
	parts.k.x = k[0]; parts.k.y = k[1]; parts.k.z = k[2];
}

} /* namespace MAXMATH */

/* end of file */
