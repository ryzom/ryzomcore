/**
 * \file max_math.h
 * \brief Headless replication of the 3ds Max float matrix/quat math the reference ig/zone/shape
 * exporters run through: Matrix3 (row-vector, 4x3), the PRS transform composition, and the
 * Graphics Gems IV polar/affine matrix decomposition (Shoemake) that CExportNel::decompMatrix
 * wraps. All arithmetic in float, mimicking the SDK operation order — see pipeline_max_design.md
 * for the bit-exactness contract (T3-epsilon class where x87 intermediates differ). Shared by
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
Matrix3M quatToMatrix3(const QuatM &q); // Max Quat::MakeMatrix (rotation rows, zero translation)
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
// axis system, then read along the axes). composePRS composes with it.
Matrix3M stretchM3(const ScaleValueM &scale);

// The local matrix of a position, a rotation and a scale with its axis system, as the modelling program composes it:
// M = S * R * T for row vectors (the scale first), applyPRS on the identity. It belongs together with the input adapter
// of decompAffine (see max_math.cpp): never change one of the two alone.
Matrix3M composePRS(const Point3M &pos, const QuatM &rot, const ScaleValueM &scale);

// A position, a rotation and a scale applied to a matrix (the father's node matrix, or the identity), in the order and
// arithmetic of the modelling program: the position moves the translation, the rotation matrix multiplies from the
// left, the scale multiplies the rows. A scale whose axis system is turned goes through composeWithTurnedScaleAxis.
Matrix3M applyPRS(const Matrix3M &base, const Point3M &pos, const QuatM &rot, const ScaleValueM &scale);
// The same with the rotation given as its matrix (the matrix of the angles of an Euler XYZ controller, which the program
// turns its node by instead of the matrix of the controller's quaternion)
Matrix3M applyPRS(const Matrix3M &base, const Point3M &pos, const Matrix3M &rotation, const ScaleValueM &scale);

// The object matrix of a node: its object offset applied to its node matrix as applyPRS applies a node's values (an
// offset without rotation leaves the rotation's product out)
Matrix3M objectMatrix(const Matrix3M &nodeTM, const Point3M &pos, const QuatM &rot, const ScaleValueM &scale);

// Whether the axis system of a scale is turned (its quaternion's vector part is not zero)
bool scaleAxisTurned(const ScaleValueM &scale);

// The one place of a scale whose axis system is turned, whose arithmetic in the modelling program is not determined
// (see max_math.cpp): the stretch times the rotation, the position set
Matrix3M composeWithTurnedScaleAxis(const Point3M &pos, const QuatM &rot, const ScaleValueM &scale);
Matrix3M composeWithTurnedScaleAxis(const Point3M &pos, const Matrix3M &rotation, const ScaleValueM &scale);

// Max Point3 * Matrix3 (row-vector convention).
Point3M transformPoint(const Point3M &v, const Matrix3M &m);

// ---------------------------------------------------------------------------------------------
// Graphics Gems IV affine matrix decomposition (Ken Shoemake, "Polar Matrix Decomposition"), with the input adapter
// of the modelling program's decomposition: the 3x3 transposed into the gems matrix, the translation in its column W,
// q and u conjugated back into the convention of quatToMatrix3. It belongs together with the order of composePRS (see
// max_math.cpp): never change one of the two alone.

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
