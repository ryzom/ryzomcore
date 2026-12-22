/**
 * \file max_math.h
 * \brief Headless replication of the modelling program's float matrix/quat math the reference ig/zone/shape
 * exporters run through: Matrix3 (row-vector, 4x3), the PRS transform composition, and the
 * Graphics Gems IV polar/affine matrix decomposition (Shoemake) that CExportNel::decompMatrix
 * wraps. Each operation in the precision and the order the program's build computes it in (single
 * precision per operation, or double precision rounded where a value is stored: see max_math.cpp),
 * so the values are the program's to the bit — see pipeline_max_design.md. Shared by
 * pipeline_max_export_ig/_zone/_shape (previously one copy per tool; consolidated here to stop
 * the copies drifting — see pipeline_max_design.md's note on the consolidation).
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_MAX_MATH_H
#define PIPELINE_MAX_EXPORT_COMMON_MAX_MATH_H

#include <nel/misc/types_nl.h>

namespace MAXMATH {

// Max-convention quaternion value (the bits stored in the .max controller chunks).
struct QuatM
{
	float x, y, z, w;
};

// Max Point3
struct Point3M
{
	float x, y, z;
};

// Max Matrix3: 4 rows of 3 (rows 0..2 = basis vectors, row 3 = translation), row-vector
// convention (v' = v * M).
struct Matrix3M
{
	float m[4][3];

	static Matrix3M identity();
};

Matrix3M operator*(const Matrix3M &a, const Matrix3M &b);
Matrix3M inverseM3(const Matrix3M &m);
// The inverse the modelling program makes of a matrix by how the matrix was made. Its matrices carry a mark that they
// have no scale, which the operations that make a node matrix keep or drop, and it inverts a matrix with that mark by
// its transpose, any other by the cofactors (inverseM3 above). The mark is kept by the identity, a position applied, the
// turns of an Euler XYZ rotation controller and a scale of one (its three factors one, its axis system turned or not),
// and by a product only where both factors have it; it is dropped by the matrix of a quaternion (a TCB or other
// quaternion rotation, even without scale), by a Look At's matrix and by a scale. To the bit on all 135 inverses the
// program printed of node matrices: 21 of Euler XYZ nodes without scale under no father or such a father by the
// transpose (one with a scale of one whose axis system is turned by 1e-8 radians among them), 114 of others by the
// cofactors, Euler XYZ nodes without scale under fathers turned by TCB rotations among them (the two ways give the same
// bits for 14 of the 135). That a scale other than one drops the mark is assumed, not seen (no Euler XYZ node with a
// scale was printed).
// withoutScale: the matrix has the mark (see MAXSCENE::nodeTMWithoutScale).
Matrix3M inverseM3(const Matrix3M &m, bool withoutScale);
Matrix3M quatToMatrix3(const QuatM &q); // Max Quat::MakeMatrix (rotation rows, zero translation)
// The inverse of a quaternion as the modelling program makes it (the conjugate divided by the length squared in double
// precision; a quaternion of length zero gives its conjugate)
QuatM inverseQuat(const QuatM &q);
// The quaternion the modelling program makes of a rotation matrix, whose quatToMatrix3 is the matrix (the quaternion of
// an Euler XYZ controller is this of its angle matrix); see max_math.cpp
QuatM matrixToQuat(const Matrix3M &m);
// Post-multiply by a rotation about X, Y or Z (0, 1, 2), row vectors (v' = v * M): the rotate-about-axis
// step of the gizmo deformers and the Euler rotation controller.
Matrix3M rotateAxisM3(const Matrix3M &m, int axis, double angle);

// The Max ScaleValue (per-axis scale s + axis-system quat q).
struct ScaleValueM
{
	Point3M s;
	QuatM q;
};

// The stretch of a scale with its axis system: Inverse(srtm) * stm * srtm for row vectors, srtm the rotation of the axis
// system and stm the matrix of the three factors. The identity axis system gives the factors on the diagonal, as they
// are. The diagonal of this matrix is the scale the reference export writes for a stored scale (its factors turned by the
// axis system, then read along the axes). A scale whose axis system is not turned is applied as this matrix; a turned
// one, see applyScale.
Matrix3M stretchM3(const ScaleValueM &scale);

// The local matrix of a position, a rotation and a scale with its axis system, as the modelling program composes it:
// M = S * R * T for row vectors (the scale first), applyPRS on the identity. It belongs together with the input adapter
// of decompAffine (see max_math.cpp): never change one of the two alone.
Matrix3M composePRS(const Point3M &pos, const QuatM &rot, const ScaleValueM &scale);

// A position, a rotation and a scale applied to a matrix (the father's node matrix, or the identity), in the order and
// arithmetic of the modelling program: the position moves the translation, the rotation matrix multiplies from the
// left, the scale is applied (applyScale).
Matrix3M applyPRS(const Matrix3M &base, const Point3M &pos, const QuatM &rot, const ScaleValueM &scale);
// The same with the rotation given as its matrix (the matrix of the angles of an Euler XYZ controller, which the program
// turns its node by instead of the matrix of the controller's quaternion)
Matrix3M applyPRS(const Matrix3M &base, const Point3M &pos, const Matrix3M &rotation, const ScaleValueM &scale);

// The object matrix of a node: its object offset applied to its node matrix as applyPRS applies a node's values (an
// offset without rotation leaves the rotation's product out)
Matrix3M objectMatrix(const Matrix3M &nodeTM, const Point3M &pos, const QuatM &rot, const ScaleValueM &scale);

// Whether the axis system of a scale is turned enough for the modelling program to turn by it in a node or object matrix
// (its quaternion's vector part has a component of 1e-6 or more, see max_math.cpp).
//
// When a scale counts as turned is decided by each consumer apart, each pinned to its own reference data: applyScale
// (the node and object matrices, the default transforms, the instances) by scaleAxisApplied; the skeleton walk
// (PMAX_RIG::isTurnedScale in biped_rig.h: the bind pose, the bone scale, Mat4D::fromTRS) by a vector part that is not
// zero, and only for factors that are not all equal; the scale keys of the animations (TRACKBUILD::scaleKeyValue)
// always through stretchM3. So with an axis of 3e-8 and unequal factors a node matrix scales its rows while the bind
// pose stretches along the axis. A change of one rule changes the outputs of that consumer only: hold it against the
// references of the others before making them one.
bool scaleAxisApplied(const ScaleValueM &scale);

// A scale applied to the matrix the rotation left, as the modelling program applies it: not at all for factors of one,
// its factors on the rows for an axis system that is not turned (or by almost nothing: scaleAxisApplied), and through
// composeWithTurnedScaleAxis otherwise
Matrix3M applyScale(const Matrix3M &m, const ScaleValueM &scale);

// A scale whose axis system is turned applied to a matrix: turned by the axis system's quaternion matrix, the rows
// scaled, turned back by the matrix of the inverse quaternion (inverseQuat)
Matrix3M composeWithTurnedScaleAxis(const Matrix3M &m, const ScaleValueM &scale);

// Max Point3 * Matrix3 (row-vector convention).
Point3M transformPoint(const Point3M &v, const Matrix3M &m);

// Single precision operations: the sum, the difference or the product of two floats, made in double precision and rounded
// by a cast, is the float operation, however a build evaluates float expressions. The product is stored before it is used:
// a compiler for a processor with a fused multiply and add else leaves its rounding out where a sum takes it (GCC does,
// across the cast)
inline float floatMul(float a, float b)
{
	volatile float r = (float)((double)a * (double)b);
	return r;
}

inline float floatSub(float a, float b)
{
	return (float)((double)a - (double)b);
}

inline float floatAdd(float a, float b)
{
	return (float)((double)a + (double)b);
}

// A vector normalized as the modelling program normalizes a face normal (a vector of length zero stays as it is)
Point3M normalizedM3(const Point3M &v);
// The normal of a face as the modelling program makes it, of its three corners in order: the cross product of two edges
// (faceCross), normalized (normalizedM3). To the bit on the 84 faces it printed for the box mapping of a UVW Map.
Point3M faceCross(const Point3M &v0, const Point3M &v1, const Point3M &v2);
Point3M faceNormal(const Point3M &v0, const Point3M &v1, const Point3M &v2);

// ---------------------------------------------------------------------------------------------
// Graphics Gems IV affine matrix decomposition (Ken Shoemake, "Polar Matrix Decomposition"), with the input adapter
// of the modelling program's decomposition: the 3x3 transposed into the gems matrix, the translation in its column W,
// q and u conjugated back into the convention of quatToMatrix3. It belongs together with the order of composePRS (see
// max_math.cpp): never change one of the two alone. The parts are the program's to the bit, the signs of their zeros
// included, for every matrix the program printed the parts of (max_math.cpp says what decides each statement); the
// rank-deficient cases, which none of those matrices reaches, are the published statements in single precision.

struct AffinePartsM
{
	Point3M t;   // translation
	QuatM q;     // essential rotation
	QuatM u;     // stretch rotation
	Point3M k;   // stretch factors
	float f;     // sign of determinant (+1/-1)
};

void decompAffine(const Matrix3M &a, AffinePartsM &parts);

} /* namespace MAXMATH */

#endif /* PIPELINE_MAX_EXPORT_COMMON_MAX_MATH_H */

/* end of file */
