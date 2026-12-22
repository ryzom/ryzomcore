/**
 * \file nav_cube.cpp
 * \brief The navigation cube of the view: its 26 views, how a camera is turned, and the cube as it is drawn in the corner
 * of the view, with what a point of it hits.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "viewport/nav_cube.h"

#include <nel/misc/common.h>

#include <algorithm>
#include <cmath>

namespace {

const float s_Pi = (float)NLMISC::Pi;

/// An angle in (-Pi, Pi].
float wrapAngle(float angle)
{
	while (angle > s_Pi)
		angle -= 2.f * s_Pi;
	while (angle <= -s_Pi)
		angle += 2.f * s_Pi;
	return angle;
}

float clampUnit(float value)
{
	return std::max(-1.f, std::min(1.f, value));
}

/// The angle between two directions, in radians.
float angleBetween(const NLMISC::CVector &a, const NLMISC::CVector &b)
{
	return acosf(clampUnit(a.normed() * b.normed()));
}

/// The faces of a name, by axis (0 x, 1 y, 2 z) and side.
struct SFaceName
{
	int Axis;
	int Sign;
	const char *Name;
	const char *Label;
};

/// In the order of a name: top or bottom, front or back, left or right.
const SFaceName s_FaceNames[] = { { 2, 1, "top", "Top" }, { 2, -1, "bottom", "Bottom" }, { 1, -1, "front", "Front" }, { 1, 1, "back", "Back" },
	{ 0, -1, "left", "Left" }, { 0, 1, "right", "Right" } };

int component(const SCubeView &view, int axis)
{
	return axis == 0 ? view.X : (axis == 1 ? view.Y : view.Z);
}

std::vector<SCubeView> makeViews()
{
	std::vector<SCubeView> views;
	views.push_back(NavCube::Front);
	views.push_back(NavCube::Back);
	views.push_back(NavCube::Left);
	views.push_back(NavCube::Right);
	views.push_back(NavCube::Top);
	views.push_back(NavCube::Bottom);
	for (int axes = 2; axes <= 3; ++axes)
	{
		for (int z = 1; z >= -1; --z)
		{
			for (int y = -1; y <= 1; ++y)
			{
				for (int x = -1; x <= 1; ++x)
				{
					const SCubeView view(x, y, z);
					if (view.axes() == axes)
						views.push_back(view);
				}
			}
		}
	}
	return views;
}

std::string joinedFaces(const SCubeView &view, bool label)
{
	if (!view.valid())
		return std::string();
	std::string text;
	for (const SFaceName &face : s_FaceNames)
	{
		if (component(view, face.Axis) != face.Sign)
			continue;
		if (!text.empty())
			text += label ? " " : "-";
		text += label ? face.Label : face.Name;
	}
	// in the window, the first word alone keeps its capital ("Top front right")
	if (label)
	{
		for (size_t i = 1; i < text.size(); ++i)
		{
			if (text[i - 1] == ' ')
				text[i] = (char)tolower(text[i]);
		}
	}
	return text;
}

/// A vector of axis components rounded to whole numbers (the axes of the straight views, without the rounding of the sines).
NLMISC::CVector roundedAxis(const NLMISC::CVector &v)
{
	return NLMISC::CVector(floorf(v.x + 0.5f), floorf(v.y + 0.5f), floorf(v.z + 0.5f));
}

} // namespace

bool SCubeView::valid() const
{
	return X >= -1 && X <= 1 && Y >= -1 && Y <= 1 && Z >= -1 && Z <= 1 && (X != 0 || Y != 0 || Z != 0);
}

namespace NavCube {

const std::vector<SCubeView> &views()
{
	static const std::vector<SCubeView> s_Views = makeViews();
	return s_Views;
}

std::string viewName(const SCubeView &view)
{
	return joinedFaces(view, false);
}

std::string viewLabel(const SCubeView &view)
{
	return joinedFaces(view, true);
}

bool viewFromName(const std::string &name, SCubeView &view)
{
	SCubeView result;
	bool axisTaken[3] = { false, false, false };
	size_t start = 0;
	while (start <= name.size())
	{
		size_t end = name.find('-', start);
		if (end == std::string::npos)
			end = name.size();
		const std::string part = name.substr(start, end - start);
		const SFaceName *found = nullptr;
		for (const SFaceName &face : s_FaceNames)
		{
			if (part == face.Name)
				found = &face;
		}
		if (!found || axisTaken[found->Axis])
			return false;
		axisTaken[found->Axis] = true;
		(found->Axis == 0 ? result.X : (found->Axis == 1 ? result.Y : result.Z)) = (sint8)found->Sign;
		start = end + 1;
	}
	if (!result.valid())
		return false;
	view = result;
	return true;
}

SCubeOrientation orientationOf(const NLMISC::CMatrix &camera)
{
	NLMISC::CVector i, j, k;
	camera.getRot(i, j, k);
	j.normalize();
	k.normalize();
	SCubeOrientation orientation;
	orientation.Pitch = asinf(clampUnit(j.z));
	if (sqrtf(j.x * j.x + j.y * j.y) > 1e-4f)
	{
		orientation.Heading = atan2f(j.y, j.x);
	}
	else
	{
		// straight down the top of the screen is the heading, straight up its bottom
		const NLMISC::CVector heading = j.z < 0.f ? k : -k;
		orientation.Heading = (fabsf(heading.x) + fabsf(heading.y) > 1e-6f) ? atan2f(heading.y, heading.x) : s_Pi * 0.5f;
	}
	// the roll: the camera's up against the upright one of that heading and pitch
	SCubeOrientation upright = orientation;
	upright.Roll = 0.f;
	const NLMISC::CMatrix uprightRotation = rotationOf(upright);
	orientation.Roll = atan2f(k * uprightRotation.getI(), k * uprightRotation.getK());
	return orientation;
}

NLMISC::CMatrix rotationOf(const SCubeOrientation &orientation)
{
	const NLMISC::CVector forward(cosf(orientation.Heading), sinf(orientation.Heading), 0.f);
	const NLMISC::CVector j = forward * cosf(orientation.Pitch) + NLMISC::CVector::K * sinf(orientation.Pitch);
	const NLMISC::CVector uprightK = forward * -sinf(orientation.Pitch) + NLMISC::CVector::K * cosf(orientation.Pitch);
	const NLMISC::CVector uprightI = j ^ uprightK;
	const NLMISC::CVector k = uprightK * cosf(orientation.Roll) + uprightI * sinf(orientation.Roll);
	NLMISC::CMatrix rotation;
	rotation.identity();
	rotation.setRot(j ^ k, j, k, true);
	return rotation;
}

SCubeOrientation viewOrientation(const SCubeView &view)
{
	SCubeOrientation orientation;
	const NLMISC::CVector j = -view.side().normed();
	orientation.Pitch = asinf(clampUnit(j.z));
	// straight down or up, the heading of the front view: +Y up the screen from the top, -Y from the bottom
	orientation.Heading = (view.X != 0 || view.Y != 0) ? atan2f(j.y, j.x) : s_Pi * 0.5f;
	return orientation;
}

NLMISC::CMatrix viewRotation(const SCubeView &view)
{
	return rotationOf(viewOrientation(view));
}

SCubeOrientation interpolate(const SCubeOrientation &from, const SCubeOrientation &to, float t)
{
	SCubeOrientation orientation;
	orientation.Heading = wrapAngle(from.Heading + wrapAngle(to.Heading - from.Heading) * t);
	orientation.Pitch = from.Pitch + (to.Pitch - from.Pitch) * t;
	orientation.Roll = wrapAngle(from.Roll + wrapAngle(to.Roll - from.Roll) * t);
	return orientation;
}

float ease(float t)
{
	t = std::max(0.f, std::min(1.f, t));
	return t * t * (3.f - 2.f * t);
}

NLMISC::CMatrix cameraAt(const NLMISC::CMatrix &rotation, const NLMISC::CVector &pivot, float distance)
{
	NLMISC::CMatrix camera = rotation;
	camera.setPos(pivot - rotation.getJ() * distance);
	return camera;
}

SCubeView nearestView(const NLMISC::CMatrix &camera, float &angle)
{
	const NLMISC::CVector from = -camera.getJ().normed();
	SCubeView nearest = Front;
	float best = -2.f;
	for (const SCubeView &view : views())
	{
		const float cosine = from * view.side().normed();
		if (cosine > best)
		{
			best = cosine;
			nearest = view;
		}
	}
	angle = acosf(clampUnit(best));
	return nearest;
}

float angleToView(const NLMISC::CMatrix &camera, const SCubeView &view)
{
	const NLMISC::CMatrix rotation = viewRotation(view);
	return std::max(angleBetween(camera.getI(), rotation.getI()), std::max(angleBetween(camera.getJ(), rotation.getJ()), angleBetween(camera.getK(), rotation.getK())));
}

} // namespace NavCube

// a cube of 64 pixels in a box of 156 (at most 55.4 from the middle of the box whichever way it is turned), the home
// button in the top right corner of the box, 4 pixels in from its two edges: 89 pixels from the middle of the box, its rim
// 22 clear of the cube at the least (33 in the straight views). The axes in a box of 54 at the bottom left of the view,
// their origin in its middle: the axes with their letters stay in it however they are turned. With its margin the box takes
// 60 from two edges of the view, half of the least view it is shown in
const float CNavCubeLayout::BoxSize = 156.f;
const float CNavCubeLayout::Margin = 6.f;
const float CNavCubeLayout::HalfSide = 32.f;
const float CNavCubeLayout::HomeRadius = 11.f;
const float CNavCubeLayout::HomeCorner = 15.f;
const float CNavCubeLayout::EdgeBand = 0.25f;
const float CNavCubeLayout::AxesCorner = 27.f;
const float CNavCubeLayout::AxisLength = 15.f;
const float CNavCubeLayout::AxesLeastView = 120.f;
const float CNavCubeLayout::ShrinkBelow = 2.5f;
const float CNavCubeLayout::MinimumFactor = 0.6f;

CNavCubeLayout::CNavCubeLayout()
{
	m_Rotation = NavCube::viewRotation(NavCube::Front);
	update();
}

void CNavCubeLayout::place(float viewWidth, float viewHeight, float scale)
{
	m_ViewWidth = viewWidth;
	m_ViewHeight = viewHeight;
	m_Scale = scale > 0.f ? scale : 1.f;
	update();
}

void CNavCubeLayout::setRotation(const NLMISC::CMatrix &camera)
{
	m_Rotation.identity();
	NLMISC::CVector i, j, k;
	camera.getRot(i, j, k);
	m_Rotation.setRot(i.normed(), j.normed(), k.normed(), true);
	update();
}

void CNavCubeLayout::update()
{
	// smaller in a small view, and not at all in a view too small for it
	const float narrower = std::min(m_ViewWidth, m_ViewHeight) / m_Scale;
	const float factor = std::min(1.f, narrower / (BoxSize * ShrinkBelow));
	if (factor < MinimumFactor)
	{
		m_Size = 0.f;
		m_Unit = m_Scale;
		m_Left = m_Top = 0.f;
	}
	else
	{
		// on whole device pixels: the pictures of the boxes are drawn texel for pixel
		m_Unit = m_Scale * factor;
		m_Size = floorf(BoxSize * m_Unit + 0.5f);
		const float margin = floorf(Margin * m_Unit + 0.5f);
		m_Left = m_ViewWidth - margin - m_Size;
		m_Top = margin;
	}
	// the axes in the opposite corner, at one size in every view that has the room for them
	m_AxesSize = m_AxesLeft = m_AxesTop = 0.f;
	if (narrower >= AxesLeastView)
	{
		const float margin = floorf(Margin * m_Scale + 0.5f);
		m_AxesSize = floorf(2.f * AxesCorner * m_Scale + 0.5f);
		m_AxesLeft = margin;
		m_AxesTop = m_ViewHeight - margin - m_AxesSize;
	}
	const NLMISC::CVector j = m_Rotation.getJ();
	for (uint f = 0; f < faceCount(); ++f)
	{
		SFace &face = m_Faces[f];
		face.Normal = NavCube::views()[f];
		const NLMISC::CMatrix straight = NavCube::viewRotation(face.Normal);
		face.U = roundedAxis(straight.getI());
		face.V = roundedAxis(straight.getK());
		const NLMISC::CVector normal = face.Normal.side();
		face.Facing = -(normal * j);
		face.Origin = project(normal);
		face.AxisU = project(normal + face.U) - face.Origin;
		face.AxisV = project(normal + face.V) - face.Origin;
	}
}

NLMISC::CVector2f CNavCubeLayout::centre() const
{
	return NLMISC::CVector2f(m_Left + m_Size * 0.5f, m_Top + m_Size * 0.5f);
}

NLMISC::CVector2f CNavCubeLayout::homeCentre() const
{
	return NLMISC::CVector2f(m_Left + m_Size - HomeCorner * m_Unit, m_Top + HomeCorner * m_Unit);
}

NLMISC::CVector2f CNavCubeLayout::project(const NLMISC::CVector &point) const
{
	const NLMISC::CVector2f c = centre();
	const float half = halfSide();
	return NLMISC::CVector2f(c.x + half * (point * m_Rotation.getI()), c.y - half * (point * m_Rotation.getK()));
}

bool CNavCubeLayout::faceCoordinates(uint index, const NLMISC::CVector2f &point, float &u, float &v) const
{
	const SFace &face = m_Faces[index];
	if (face.Facing <= 1e-3f)
		return false;
	const float determinant = face.AxisU.x * face.AxisV.y - face.AxisU.y * face.AxisV.x;
	if (fabsf(determinant) < 1e-6f)
		return false;
	const NLMISC::CVector2f d = point - face.Origin;
	u = (d.x * face.AxisV.y - d.y * face.AxisV.x) / determinant;
	v = (face.AxisU.x * d.y - face.AxisU.y * d.x) / determinant;
	return true;
}

SCubeView CNavCubeLayout::viewOfFacePoint(const SFace &face, float u, float v)
{
	const float inner = 1.f - 2.f * EdgeBand;
	const float su = u > inner ? 1.f : (u < -inner ? -1.f : 0.f);
	const float sv = v > inner ? 1.f : (v < -inner ? -1.f : 0.f);
	const NLMISC::CVector side = roundedAxis(face.Normal.side() + face.U * su + face.V * sv);
	return SCubeView((int)side.x, (int)side.y, (int)side.z);
}

bool CNavCubeLayout::facePartOf(const SFace &face, const SCubeView &view, float &u0, float &v0, float &u1, float &v1)
{
	const NLMISC::CVector side = view.side();
	const NLMISC::CVector normal = face.Normal.side();
	// the view takes the face's side on the face's axis
	if (floorf(side * normal + 0.5f) != 1.f)
		return false;
	const float inner = 1.f - 2.f * EdgeBand;
	const float su = floorf(side * face.U + 0.5f), sv = floorf(side * face.V + 0.5f);
	u0 = su > 0.f ? inner : (su < 0.f ? -1.f : -inner);
	u1 = su > 0.f ? 1.f : (su < 0.f ? -inner : inner);
	v0 = sv > 0.f ? inner : (sv < 0.f ? -1.f : -inner);
	v1 = sv > 0.f ? 1.f : (sv < 0.f ? -inner : inner);
	return true;
}

SCubeHit CNavCubeLayout::hit(const NLMISC::CVector2f &point) const
{
	SCubeHit result;
	if (!shown())
		return result;
	if ((point - homeCentre()).norm() <= homeRadius())
	{
		result.Kind = SCubeHit::Home;
		return result;
	}
	// the faces turned to the camera do not overlap in this projection: the one the point is in
	for (uint f = 0; f < faceCount(); ++f)
	{
		float u = 0.f, v = 0.f;
		if (faceCoordinates(f, point, u, v) && fabsf(u) <= 1.f && fabsf(v) <= 1.f)
		{
			result.Kind = SCubeHit::View;
			result.Target = viewOfFacePoint(m_Faces[f], u, v);
			return result;
		}
	}
	return result;
}

NLMISC::CVector2f CNavCubeLayout::axesOrigin() const
{
	return NLMISC::CVector2f(m_AxesLeft + m_AxesSize * 0.5f, m_AxesTop + m_AxesSize * 0.5f);
}

NLMISC::CVector2f CNavCubeLayout::axisTip(uint axis) const
{
	const NLMISC::CVector direction(axis == 0 ? 1.f : 0.f, axis == 1 ? 1.f : 0.f, axis == 2 ? 1.f : 0.f);
	const float length = AxisLength * axesUnit();
	return axesOrigin() + NLMISC::CVector2f(direction * m_Rotation.getI(), -(direction * m_Rotation.getK())) * length;
}

float CNavCubeLayout::axisDepth(uint axis) const
{
	return axis == 0 ? m_Rotation.getJ().x : (axis == 1 ? m_Rotation.getJ().y : m_Rotation.getJ().z);
}
