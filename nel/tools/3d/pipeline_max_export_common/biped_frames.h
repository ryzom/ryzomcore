/**
 * \file biped_frames.h
 * \brief The frames and helpers of the biped decode that the skeleton (float) and the animation (double) paths share:
 * the frame constants, the left-right mirror, the composition of the three angles of a chain link, and the two rotations
 * between two vectors.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The constants are written once, in double; a path takes them in its own quaternion type (quat), a float path rounded
 * to float, which gives the float constants it had bit for bit. The helpers are templates over the operations of a
 * path's quaternion type (an Ops struct: TQuat, TScalar, make, axisAngle, mul, norm), so each path keeps the operations
 * and their order it had: the skeleton output is bit-exact against the reference export, and the animation path is
 * guarded by its own gate.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_BIPED_FRAMES_H
#define PIPELINE_MAX_EXPORT_COMMON_BIPED_FRAMES_H

#include <nel/misc/types_nl.h>
#include <nel/misc/quat.h>
#include <nel/misc/vector.h>
#include <nel/misc/vectord.h>

#include <algorithm>
#include <cmath>

namespace BIPEDFRAMES {

/// A quaternion of the decode: x, y, z, w
struct SQuat4
{
	double x, y, z, w;
};

/// The biped's Y-up basis as a rotation: C = [[1,0,0],[0,0,-1],[0,1,0]] = Rx(+90 degrees)
const SQuat4 C = { 0.70710678118654752, 0.0, 0.0, 0.70710678118654752 };
/// The 180-degree rotations about X and Y
const SQuat4 RxPi = { 1.0, 0.0, 0.0, 0.0 };
const SQuat4 RyPi = { 0.0, 1.0, 0.0, 0.0 };
/// The frames of the parts (the decode's crisp constants, pipeline_max_design.md 10c)
const SQuat4 PelvisA = { 1.0, 0.0, 0.0, 0.0 };
const SQuat4 PelvisB = { -0.5, -0.5, 0.5, -0.5 };
const SQuat4 UpperarmA = { 0.5, 0.5, -0.5, 0.5 };
const SQuat4 UpperarmB = { 1.0, 0.0, 0.0, 0.0 };
const SQuat4 ThighA = { 0.5, 0.5, 0.5, -0.5 };
const SQuat4 ThighB = { 0.0, 1.0, 0.0, 0.0 };
const SQuat4 HeadB = { -0.70710678118654752, -0.70710678118654752, 0.0, 0.0 };

/// A constant in the quaternion type of a path, each part rounded to TScalar
template <class TQuat, class TScalar>
TQuat quat(const SQuat4 &q)
{
	return TQuat((TScalar)q.x, (TScalar)q.y, (TScalar)q.z, (TScalar)q.w);
}

/// The left-right mirror of a rotation: (x, y, z, w) -> (x, y, -z, -w)
template <class TQuat>
TQuat mirrorLR(const TQuat &q)
{
	return TQuat(q.x, q.y, -q.z, -q.w);
}

/// The rotation of a chain link from its three stored angles: R = Rx(a3) * Rz(-a1) * Ry(a2), normalized (the empirical
/// three-degree composition of the decode)
template <class TOps>
typename TOps::TQuat chainAngle(typename TOps::TScalar a1, typename TOps::TScalar a2, typename TOps::TScalar a3)
{
	typedef typename TOps::TQuat TQuat;
	const TQuat qx = TOps::axisAngle(1, 0, 0, a3);
	const TQuat qz = TOps::axisAngle(0, 0, 1, -a1);
	const TQuat qy = TOps::axisAngle(0, 1, 0, a2);
	return TOps::norm(TOps::mul(TOps::mul(qx, qz), qy));
}

/// The rotation that maps unit vector a onto unit vector b, as the pivot leg IK of the animation takes it: the cosine
/// clamped to [-1, 1]; for vectors opposite within 1e-5 the 180-degree rotation about X, whatever a is (which maps a
/// onto b only for an a perpendicular to X)
template <class TOps>
typename TOps::TQuat rotationBetweenForIk(const NLMISC::CVectorD &a, const NLMISC::CVectorD &b)
{
	NLMISC::CVectorD c(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
	double d = std::min(1.0, std::max(-1.0, a * b));
	if (d > -0.99999)
	{
		double s2 = sqrt((1.0 + d) * 2.0);
		return TOps::norm(TOps::make(c.x / s2, c.y / s2, c.z / s2, s2 / 2.0));
	}
	return TOps::make(1.0, 0.0, 0.0, 0.0);
}

/// The shortest rotation that maps unit vector a onto unit vector b, as the authoring of a jump takes it: none for
/// vectors within 1e-6 of each other; for vectors opposite within 1e-6 the 180-degree rotation about an axis
/// perpendicular to a
template <class TOps>
typename TOps::TQuat rotationBetweenForAuthoring(const NLMISC::CVectorD &a, const NLMISC::CVectorD &b)
{
	double d = a * b;
	if (d > 0.999999)
		return TOps::make(0.0, 0.0, 0.0, 1.0);
	if (d < -0.999999)
	{
		// pick any axis perpendicular to a
		NLMISC::CVectorD ax = fabs(a.x) < 0.9 ? NLMISC::CVectorD(1, 0, 0) : NLMISC::CVectorD(0, 1, 0);
		NLMISC::CVectorD p = a ^ ax;
		p.normalize();
		return TOps::axisAngle(p.x, p.y, p.z, 3.14159265358979323846);
	}
	NLMISC::CVectorD c = a ^ b;
	double s = sqrt((1.0 + d) * 2.0);
	return TOps::norm(TOps::make(c.x / s, c.y / s, c.z / s, s / 2.0));
}

/// The operations of the float path (NLMISC::CQuat): the skeleton's
struct SFloatOps
{
	typedef NLMISC::CQuat TQuat;
	typedef float TScalar;
	static NLMISC::CQuat make(float x, float y, float z, float w) { return NLMISC::CQuat(x, y, z, w); }
	static NLMISC::CQuat axisAngle(float x, float y, float z, float angle) { return NLMISC::CQuat(NLMISC::CAngleAxis(NLMISC::CVector(x, y, z), angle)); }
	static NLMISC::CQuat mul(const NLMISC::CQuat &a, const NLMISC::CQuat &b) { return a * b; }
	static NLMISC::CQuat norm(const NLMISC::CQuat &q)
	{
		NLMISC::CQuat r = q;
		r.normalize();
		return r;
	}
};

} /* namespace BIPEDFRAMES */

#endif /* PIPELINE_MAX_EXPORT_COMMON_BIPED_FRAMES_H */

/* end of file */
