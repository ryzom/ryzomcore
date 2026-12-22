/**
 * \file ut_mtled_nav_cube.test.cpp
 * \brief The navigation cube's mathematics: its 26 views and their names, the orientation of each, the turns between them
 * and what a point of the cube hits.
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

#include <QApplication>
#include <QImage>
#include <QPalette>
#include <QRectF>

#include "viewport/nav_cube.h"
#include "viewport/nav_cube_control.h"

#include <nel/misc/common.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using NLMISC::CMatrix;
using NLMISC::CVector;
using NLMISC::CVector2f;

namespace {

const float s_Degree = (float)(NLMISC::Pi / 180.0);

bool near(const CVector &a, const CVector &b, float tolerance = 1e-5f)
{
	return (a - b).norm() < tolerance;
}

std::string text(const CVector &v)
{
	return NLMISC::toString("(%g, %g, %g)", v.x, v.y, v.z);
}

bool sameRotation(const CMatrix &a, const CMatrix &b, float tolerance = 1e-5f)
{
	return near(a.getI(), b.getI(), tolerance) && near(a.getJ(), b.getJ(), tolerance) && near(a.getK(), b.getK(), tolerance);
}

/// The rotation of a camera looking along a direction, upright.
CMatrix lookingAlong(const CVector &direction)
{
	const CVector j = direction.normed();
	const CVector i = (j ^ CVector::K).normed();
	CMatrix m;
	m.identity();
	m.setRot(i, j, i ^ j, true);
	return m;
}

/// The point of a face of a layout at face coordinates (u, v).
CVector2f facePoint(const CNavCubeLayout &layout, uint face, float u, float v)
{
	const CNavCubeLayout::SFace &f = layout.face(face);
	return f.Origin + f.AxisU * u + f.AxisV * v;
}

SCubeView sign3(float x, float y, float z)
{
	const auto s = [](float a) { return a > 0.f ? 1 : (a < 0.f ? -1 : 0); };
	return SCubeView(s(x), s(y), s(z));
}

/// The rotations the placement of the home button and of the axes is checked at: the 26 views, then every heading and pitch
/// an orbit reaches, in steps of 15 degrees.
std::vector<CMatrix> placementRotations()
{
	std::vector<CMatrix> rotations;
	for (const SCubeView &view : NavCube::views())
		rotations.push_back(NavCube::viewRotation(view));
	for (int heading = 0; heading < 360; heading += 15)
	{
		for (int pitch = -90; pitch <= 90; pitch += 15)
		{
			SCubeOrientation orientation;
			orientation.Heading = (float)heading * s_Degree;
			orientation.Pitch = (float)pitch * s_Degree;
			rotations.push_back(NavCube::rotationOf(orientation));
		}
	}
	return rotations;
}

float distanceToSegment(const CVector2f &p, const CVector2f &a, const CVector2f &b)
{
	const CVector2f ab = b - a;
	const float length2 = ab * ab;
	const float t = length2 > 0.f ? std::max(0.f, std::min(1.f, ((p - a) * ab) / length2)) : 0.f;
	return (p - (a + ab * t)).norm();
}

/// How far a point is from the cube as the faces turned to the camera cover the screen (what is drawn of it and what takes
/// clicks): 0 on it.
float distanceToCube(const CNavCubeLayout &layout, const CVector2f &point)
{
	float least = 1e9f;
	for (uint f = 0; f < CNavCubeLayout::faceCount(); ++f)
	{
		const CNavCubeLayout::SFace &face = layout.face(f);
		if (face.Facing <= 1e-3f)
			continue;
		float u = 0.f, v = 0.f;
		if (layout.faceCoordinates(f, point, u, v) && fabsf(u) <= 1.f && fabsf(v) <= 1.f)
			return 0.f;
		const CVector2f corners[4] = { face.Origin - face.AxisU - face.AxisV, face.Origin + face.AxisU - face.AxisV, face.Origin + face.AxisU + face.AxisV,
			face.Origin - face.AxisU + face.AxisV };
		for (int i = 0; i < 4; ++i)
			least = std::min(least, distanceToSegment(point, corners[i], corners[(i + 1) % 4]));
	}
	return least;
}

QRectF boxOf(const CNavCubeLayout &layout)
{
	return QRectF(layout.left(), layout.top(), layout.size(), layout.size());
}

QRectF axesBoxOf(const CNavCubeLayout &layout)
{
	return QRectF(layout.axesLeft(), layout.axesTop(), layout.axesSize(), layout.axesSize());
}

} // namespace

TEST(CUTMtledNavCube, theTwentySixViewsAndTheirNames)
{
	const std::vector<SCubeView> &views = NavCube::views();
	ASSERT_EQ(views.size(), 26u);
	int byAxes[4] = { 0, 0, 0, 0 };
	std::set<std::string> names;
	for (size_t i = 0; i < views.size(); ++i)
	{
		const SCubeView &view = views[i];
		ASSERT_TRUE(view.valid());
		++byAxes[view.axes()];
		const std::string name = NavCube::viewName(view);
		EXPECT_TRUE(names.insert(name).second) << name;
		SCubeView back;
		ASSERT_TRUE(NavCube::viewFromName(name, back)) << name;
		EXPECT_TRUE(back == view) << name;
		// the faces first, in the order of the layout
		if (i < 6)
			EXPECT_EQ(view.axes(), 1) << name;
	}
	EXPECT_EQ(byAxes[1], 6);
	EXPECT_EQ(byAxes[2], 12);
	EXPECT_EQ(byAxes[3], 8);
	EXPECT_TRUE(views[0] == NavCube::Front && views[1] == NavCube::Back && views[2] == NavCube::Left && views[3] == NavCube::Right && views[4] == NavCube::Top
	    && views[5] == NavCube::Bottom);

	// the front is the -Y side, the left -X, the top +Z
	EXPECT_EQ(NavCube::viewName(NavCube::Front), "front");
	EXPECT_EQ(NavCube::viewName(SCubeView(0, -1, 0)), "front");
	EXPECT_EQ(NavCube::viewName(SCubeView(-1, 0, 0)), "left");
	EXPECT_EQ(NavCube::viewName(SCubeView(0, 0, 1)), "top");
	EXPECT_EQ(NavCube::viewName(SCubeView(0, -1, 1)), "top-front");
	EXPECT_EQ(NavCube::viewName(SCubeView(-1, -1, 0)), "front-left");
	EXPECT_EQ(NavCube::viewName(SCubeView(1, -1, 1)), "top-front-right");
	EXPECT_EQ(NavCube::viewName(SCubeView(-1, 1, -1)), "bottom-back-left");
	EXPECT_EQ(NavCube::viewLabel(SCubeView(1, -1, 1)), "Top front right");
	EXPECT_EQ(NavCube::viewLabel(NavCube::Bottom), "Bottom");
	EXPECT_EQ(NavCube::viewName(SCubeView(0, 0, 0)), "");

	// the faces of a name in any order, each axis once
	SCubeView view;
	ASSERT_TRUE(NavCube::viewFromName("right-front-top", view));
	EXPECT_TRUE(view == SCubeView(1, -1, 1));
	ASSERT_TRUE(NavCube::viewFromName("left-back", view));
	EXPECT_TRUE(view == SCubeView(-1, 1, 0));
	const char *refused[] = { "", "top-bottom", "front-front", "Top", "top-", "-top", "up", "top front", "top--front", "front-back-left" };
	for (const char *name : refused)
		EXPECT_FALSE(NavCube::viewFromName(name, view)) << "'" << name << "'";
}

TEST(CUTMtledNavCube, theStraightViewsLookAtTheirFacesWithXToTheRightInTheFrontTopAndBottom)
{
	struct SExpected
	{
		SCubeView View;
		CVector I, J, K;
	};
	const SExpected expected[] = {
		{ NavCube::Front, CVector(1, 0, 0), CVector(0, 1, 0), CVector(0, 0, 1) },
		{ NavCube::Back, CVector(-1, 0, 0), CVector(0, -1, 0), CVector(0, 0, 1) },
		{ NavCube::Left, CVector(0, -1, 0), CVector(1, 0, 0), CVector(0, 0, 1) },
		{ NavCube::Right, CVector(0, 1, 0), CVector(-1, 0, 0), CVector(0, 0, 1) },
		// the plan views: +Y up the screen from the top, -Y from the bottom, +X to the right in both
		{ NavCube::Top, CVector(1, 0, 0), CVector(0, 0, -1), CVector(0, 1, 0) },
		{ NavCube::Bottom, CVector(1, 0, 0), CVector(0, 0, 1), CVector(0, -1, 0) },
	};
	for (const SExpected &e : expected)
	{
		const CMatrix r = NavCube::viewRotation(e.View);
		const std::string name = NavCube::viewName(e.View);
		EXPECT_TRUE(near(r.getI(), e.I)) << name << " right " << text(r.getI());
		EXPECT_TRUE(near(r.getJ(), e.J)) << name << " forward " << text(r.getJ());
		EXPECT_TRUE(near(r.getK(), e.K)) << name << " up " << text(r.getK());
	}
}

TEST(CUTMtledNavCube, everyViewLooksFromItsSideAtTheCentreUpright)
{
	for (const SCubeView &view : NavCube::views())
	{
		const std::string name = NavCube::viewName(view);
		const CMatrix r = NavCube::viewRotation(view);
		const CVector i = r.getI(), j = r.getJ(), k = r.getK();
		// looking from its side toward the centre
		EXPECT_TRUE(near(j, -view.side().normed())) << name << " " << text(j);
		// orthonormal, and turned as NeL's camera: I = J ^ K
		EXPECT_NEAR(i.norm(), 1.f, 1e-5f) << name;
		EXPECT_NEAR(k.norm(), 1.f, 1e-5f) << name;
		EXPECT_NEAR(i * j, 0.f, 1e-5f) << name;
		EXPECT_NEAR(j * k, 0.f, 1e-5f) << name;
		EXPECT_NEAR(i * k, 0.f, 1e-5f) << name;
		EXPECT_TRUE(near(i, j ^ k)) << name;
		// upright: the right of the screen level, the world's up up the screen
		EXPECT_NEAR(i.z, 0.f, 1e-5f) << name;
		if (view.X != 0 || view.Y != 0)
			EXPECT_GT(k.z, 0.f) << name;
		EXPECT_NEAR(NavCube::orientationOf(r).Roll, 0.f, 1e-5f) << name;
		// the pitch of an edge at the top 45 degrees down, of a corner at the top asin(1 / sqrt(3)) down
		const SCubeOrientation o = NavCube::orientationOf(r);
		const float expectedPitch = -asinf((float)view.Z / view.side().norm());
		EXPECT_NEAR(o.Pitch, expectedPitch, 1e-5f) << name;
		EXPECT_NEAR(NavCube::angleToView(r, view), 0.f, 2e-3f) << name;
	}
	EXPECT_NEAR(NavCube::viewOrientation(SCubeView(0, -1, 1)).Pitch, -45.f * s_Degree, 1e-5f);
	EXPECT_NEAR(NavCube::viewOrientation(SCubeView(1, -1, 1)).Pitch, -asinf(1.f / sqrtf(3.f)), 1e-5f);
	EXPECT_NEAR(NavCube::viewOrientation(SCubeView(1, -1, 1)).Heading, 135.f * s_Degree, 1e-5f);
}

TEST(CUTMtledNavCube, anOrientationGivesBackTheRotationItWasTakenFrom)
{
	const float pitches[] = { -90.f, -89.99f, -60.f, -20.f, 0.f, 35.f, 89.f, 90.f };
	const float rolls[] = { 0.f, 0.4f, -2.5f, 3.1f };
	for (float heading = -170.f; heading <= 180.f; heading += 35.f)
	{
		for (float pitch : pitches)
		{
			for (float roll : rolls)
			{
				SCubeOrientation o;
				o.Heading = heading * s_Degree;
				o.Pitch = pitch * s_Degree;
				o.Roll = roll;
				CMatrix r = NavCube::rotationOf(o);
				r.setPos(CVector(12.f, -3.f, 4.f));
				const CMatrix back = NavCube::rotationOf(NavCube::orientationOf(r));
				EXPECT_TRUE(sameRotation(back, r, 2e-4f)) << heading << " " << pitch << " " << roll << ": " << text(back.getJ()) << " " << text(r.getJ())
				                                          << " " << text(back.getK()) << " " << text(r.getK());
			}
		}
	}
	// a camera turned as the navigation turns it (never rolled) has no roll
	const CMatrix threeQuarter = lookingAlong(CVector(0.55f, 0.65f, -0.55f));
	EXPECT_NEAR(NavCube::orientationOf(threeQuarter).Roll, 0.f, 1e-5f);
	// straight down, the heading is the top of the screen's: a top view turned by 30 degrees about the vertical
	SCubeOrientation top = NavCube::viewOrientation(NavCube::Top);
	top.Heading += 30.f * s_Degree;
	EXPECT_NEAR(NavCube::orientationOf(NavCube::rotationOf(top)).Heading, top.Heading, 1e-5f);
	EXPECT_NEAR(NavCube::orientationOf(NavCube::rotationOf(top)).Roll, 0.f, 1e-5f);
}

TEST(CUTMtledNavCube, aTurnKeepsThePivotAndTheDistance)
{
	const CVector pivot(3.f, -2.f, 1.5f);
	const float distance = 7.25f;
	for (const SCubeView &view : NavCube::views())
	{
		const CMatrix camera = NavCube::cameraAt(NavCube::viewRotation(view), pivot, distance);
		const std::string name = NavCube::viewName(view);
		EXPECT_NEAR((pivot - camera.getPos()) * camera.getJ(), distance, 1e-4f) << name;
		EXPECT_TRUE(near(camera.getPos() + camera.getJ() * distance, pivot, 1e-4f)) << name;
		EXPECT_TRUE(near(camera.getPos(), pivot + view.side().normed() * distance, 1e-4f)) << name << ": from its side";
	}
}

TEST(CUTMtledNavCube, aTurnGoesTheShorterWayRoundAndStaysUpright)
{
	// the ends are the two orientations
	const SCubeOrientation front = NavCube::viewOrientation(NavCube::Front), right = NavCube::viewOrientation(NavCube::Right);
	EXPECT_TRUE(sameRotation(NavCube::rotationOf(NavCube::interpolate(front, right, 0.f)), NavCube::viewRotation(NavCube::Front)));
	EXPECT_TRUE(sameRotation(NavCube::rotationOf(NavCube::interpolate(front, right, 1.f)), NavCube::viewRotation(NavCube::Right)));
	// from the front to the right a quarter turn about the vertical: half way the front right
	EXPECT_TRUE(sameRotation(NavCube::rotationOf(NavCube::interpolate(front, right, 0.5f)), NavCube::viewRotation(SCubeView(1, -1, 0))));

	// headings either side of the back of the circle: through 180 degrees, not through 0
	SCubeOrientation a, b;
	a.Heading = 170.f * s_Degree;
	b.Heading = -170.f * s_Degree;
	EXPECT_NEAR(fabsf(NavCube::interpolate(a, b, 0.5f).Heading), (float)NLMISC::Pi, 1e-5f);
	EXPECT_NEAR(NavCube::interpolate(b, a, 0.25f).Heading, -175.f * s_Degree, 1e-5f);

	// every turn between the views, and from the three-quarter view of a scene to each of them, upright on the way
	const SCubeOrientation threeQuarter = NavCube::orientationOf(lookingAlong(CVector(0.55f, 0.65f, -0.55f)));
	for (const SCubeView &to : NavCube::views())
	{
		const SCubeOrientation target = NavCube::viewOrientation(to);
		for (const SCubeView &from : NavCube::views())
		{
			for (float t = 0.f; t <= 1.f; t += 0.125f)
			{
				const CMatrix r = NavCube::rotationOf(NavCube::interpolate(NavCube::viewOrientation(from), target, NavCube::ease(t)));
				ASSERT_NEAR(r.getI().z, 0.f, 1e-5f) << NavCube::viewName(from) << " to " << NavCube::viewName(to) << " at " << t;
			}
		}
		for (float t = 0.f; t <= 1.f; t += 0.125f)
			ASSERT_NEAR(NavCube::rotationOf(NavCube::interpolate(threeQuarter, target, t)).getI().z, 0.f, 1e-5f) << NavCube::viewName(to) << " at " << t;
		EXPECT_TRUE(sameRotation(NavCube::rotationOf(NavCube::interpolate(threeQuarter, target, 1.f)), NavCube::viewRotation(to), 1e-4f)) << NavCube::viewName(to);
	}

	// slow at its ends
	EXPECT_EQ(NavCube::ease(0.f), 0.f);
	EXPECT_EQ(NavCube::ease(1.f), 1.f);
	EXPECT_NEAR(NavCube::ease(0.5f), 0.5f, 1e-6f);
	EXPECT_LT(NavCube::ease(0.1f), 0.1f);
	EXPECT_GT(NavCube::ease(0.9f), 0.9f);
	EXPECT_EQ(NavCube::ease(-1.f), 0.f);
	EXPECT_EQ(NavCube::ease(2.f), 1.f);
}

TEST(CUTMtledNavCube, theNearestViewAndTheAngleToIt)
{
	for (const SCubeView &view : NavCube::views())
	{
		float angle = 1.f;
		EXPECT_TRUE(NavCube::nearestView(NavCube::viewRotation(view), angle) == view) << NavCube::viewName(view);
		EXPECT_LT(angle, 1e-3f) << NavCube::viewName(view);
	}
	// ten degrees above the top front edge
	SCubeOrientation o = NavCube::viewOrientation(SCubeView(0, -1, 1));
	o.Pitch -= 10.f * s_Degree;
	float angle = 0.f;
	EXPECT_TRUE(NavCube::nearestView(NavCube::rotationOf(o), angle) == SCubeView(0, -1, 1));
	EXPECT_NEAR(angle, 10.f * s_Degree, 1e-4f);
	EXPECT_NEAR(NavCube::angleToView(NavCube::rotationOf(o), SCubeView(0, -1, 1)), 10.f * s_Degree, 1e-4f);
	// the top view turned about the vertical looks from the top, but is not turned as the top view
	SCubeOrientation top = NavCube::viewOrientation(NavCube::Top);
	top.Heading += 30.f * s_Degree;
	EXPECT_TRUE(NavCube::nearestView(NavCube::rotationOf(top), angle) == NavCube::Top);
	EXPECT_LT(angle, 1e-3f);
	EXPECT_NEAR(NavCube::angleToView(NavCube::rotationOf(top), NavCube::Top), 30.f * s_Degree, 1e-4f);
}

TEST(CUTMtledNavCube, theBoxAtTheTopRightOfTheView)
{
	CNavCubeLayout layout;
	layout.place(1000.f, 800.f, 1.f);
	ASSERT_TRUE(layout.shown());
	EXPECT_EQ(layout.size(), CNavCubeLayout::BoxSize);
	EXPECT_EQ(layout.left(), 1000.f - CNavCubeLayout::Margin - CNavCubeLayout::BoxSize);
	EXPECT_EQ(layout.top(), CNavCubeLayout::Margin);
	EXPECT_EQ(layout.unit(), 1.f);
	EXPECT_EQ(layout.halfSide(), CNavCubeLayout::HalfSide);
	// twice the pixels at 200 %
	layout.place(2000.f, 1600.f, 2.f);
	ASSERT_TRUE(layout.shown());
	EXPECT_EQ(layout.size(), 2.f * CNavCubeLayout::BoxSize);
	EXPECT_EQ(layout.left(), 2000.f - 2.f * CNavCubeLayout::Margin - 2.f * CNavCubeLayout::BoxSize);
	EXPECT_EQ(layout.top(), 2.f * CNavCubeLayout::Margin);
	EXPECT_EQ(layout.unit(), 2.f);
	// smaller in a small view, and gone from a view too small for it
	const float small = CNavCubeLayout::BoxSize * CNavCubeLayout::ShrinkBelow * 0.8f;
	layout.place(small, 600.f, 1.f);
	ASSERT_TRUE(layout.shown());
	EXPECT_NEAR(layout.unit(), 0.8f, 1e-5f);
	EXPECT_EQ(layout.size(), floorf(CNavCubeLayout::BoxSize * 0.8f + 0.5f));
	layout.place(CNavCubeLayout::BoxSize * CNavCubeLayout::ShrinkBelow * 0.55f, 600.f, 1.f);
	EXPECT_FALSE(layout.shown());
	EXPECT_EQ(layout.hit(CVector2f(10.f, 10.f)).Kind, SCubeHit::None);
	// whole pixels whatever the scale
	layout.place(1234.f, 987.f, 1.25f);
	EXPECT_EQ(layout.left(), floorf(layout.left()));
	EXPECT_EQ(layout.size(), floorf(layout.size()));
}

TEST(CUTMtledNavCube, theMiddleOfTheCubeHitsTheViewItIsTurnedAs)
{
	CNavCubeLayout layout;
	layout.place(1000.f, 800.f, 1.f);
	for (const SCubeView &view : NavCube::views())
	{
		layout.setRotation(NavCube::viewRotation(view));
		// the side the camera looks from is in the middle of the cube on the screen: a face, an edge or a corner
		const SCubeHit hit = layout.hit(layout.centre() + CVector2f(0.4f, 0.3f));
		EXPECT_EQ(hit.Kind, SCubeHit::View) << NavCube::viewName(view);
		EXPECT_TRUE(hit.Target == view) << NavCube::viewName(view) << " hits " << NavCube::viewName(hit.Target);
	}
}

TEST(CUTMtledNavCube, theNinePartsOfAFace)
{
	CNavCubeLayout layout;
	layout.place(1000.f, 800.f, 2.f);
	layout.setRotation(NavCube::viewRotation(NavCube::Front));
	// in the front view the front alone is seen (the faces beside it are edge on), its right +X and its up +Z
	for (uint f = 0; f < CNavCubeLayout::faceCount(); ++f)
		EXPECT_EQ(layout.face(f).Facing > 1e-3f, f == 0) << f;
	const float parts[] = { -0.75f, 0.f, 0.75f };
	for (float u : parts)
	{
		for (float v : parts)
		{
			const SCubeHit hit = layout.hit(facePoint(layout, 0, u, v));
			ASSERT_EQ(hit.Kind, SCubeHit::View) << u << " " << v;
			EXPECT_TRUE(hit.Target == sign3(u, -1.f, v)) << u << " " << v << " hits " << NavCube::viewName(hit.Target);
		}
	}
	// the bands of the edges are a quarter of the side
	EXPECT_TRUE(layout.hit(facePoint(layout, 0, 0.49f, 0.f)).Target == NavCube::Front);
	EXPECT_TRUE(layout.hit(facePoint(layout, 0, 0.51f, 0.f)).Target == SCubeView(1, -1, 0));
	EXPECT_TRUE(layout.hit(facePoint(layout, 0, 0.f, -0.99f)).Target == SCubeView(0, -1, -1));
	// past the face nothing, and the faces turned away have no coordinates
	EXPECT_EQ(layout.hit(facePoint(layout, 0, 1.1f, 0.f)).Kind, SCubeHit::None);
	float u = 0.f, v = 0.f;
	EXPECT_FALSE(layout.faceCoordinates(2, layout.centre(), u, v));
	// the home button at the top right of the box, nothing in its other corners
	EXPECT_EQ(layout.hit(layout.homeCentre()).Kind, SCubeHit::Home);
	EXPECT_EQ(layout.hit(layout.homeCentre() + CVector2f(-layout.homeRadius() * 0.7f, 0.f)).Kind, SCubeHit::Home);
	EXPECT_EQ(layout.hit(CVector2f(layout.left() + 2.f, layout.top() + 2.f)).Kind, SCubeHit::None);
	EXPECT_EQ(layout.hit(CVector2f(layout.left() + 2.f, layout.top() + layout.size() - 2.f)).Kind, SCubeHit::None);
	EXPECT_EQ(layout.hit(CVector2f(layout.left() + layout.size() - 2.f, layout.top() + layout.size() - 2.f)).Kind, SCubeHit::None);
	// a face's middle is 32 pixels across at 100 %, its bands 16
	EXPECT_NEAR(layout.face(0).AxisU.norm() * (1.f - 2.f * CNavCubeLayout::EdgeBand) * 2.f / layout.unit(), 32.f, 1e-3f);

	// from the top, the top face: its right +X, its up +Y
	layout.setRotation(NavCube::viewRotation(NavCube::Top));
	EXPECT_TRUE(layout.hit(facePoint(layout, 4, 0.75f, 0.75f)).Target == SCubeView(1, 1, 1));
	EXPECT_TRUE(layout.hit(facePoint(layout, 4, 0.f, -0.75f)).Target == SCubeView(0, -1, 1));
	// from the left, the left face: its right -Y (the front), its up +Z
	layout.setRotation(NavCube::viewRotation(NavCube::Left));
	EXPECT_TRUE(layout.hit(facePoint(layout, 2, 0.75f, 0.f)).Target == SCubeView(-1, -1, 0));
}

TEST(CUTMtledNavCube, theFacesSeenThePartsOfAViewAndTheAxes)
{
	CNavCubeLayout layout;
	layout.place(1000.f, 800.f, 1.f);
	// the first view of a scene, from above the front left: the front, the left and the top are seen
	layout.setRotation(lookingAlong(CVector(0.55f, 0.65f, -0.55f)));
	const bool seen[6] = { true, false, true, false, true, false };
	for (uint f = 0; f < CNavCubeLayout::faceCount(); ++f)
		EXPECT_EQ(layout.face(f).Facing > 0.f, seen[f]) << f;

	// the part of a face a view covers, in face coordinates
	float u0, v0, u1, v1;
	const CNavCubeLayout::SFace &front = layout.face(0);
	ASSERT_TRUE(CNavCubeLayout::facePartOf(front, SCubeView(1, -1, 1), u0, v0, u1, v1));
	EXPECT_EQ(u0, 0.5f);
	EXPECT_EQ(u1, 1.f);
	EXPECT_EQ(v0, 0.5f);
	EXPECT_EQ(v1, 1.f);
	ASSERT_TRUE(CNavCubeLayout::facePartOf(front, NavCube::Front, u0, v0, u1, v1));
	EXPECT_EQ(u0, -0.5f);
	EXPECT_EQ(u1, 0.5f);
	ASSERT_TRUE(CNavCubeLayout::facePartOf(layout.face(4), SCubeView(0, -1, 1), u0, v0, u1, v1));
	EXPECT_EQ(v0, -1.f);
	EXPECT_EQ(v1, -0.5f);
	EXPECT_FALSE(CNavCubeLayout::facePartOf(front, NavCube::Top, u0, v0, u1, v1));
	EXPECT_FALSE(CNavCubeLayout::facePartOf(front, SCubeView(0, 1, 1), u0, v0, u1, v1));

	// the axes in the middle of their box, turned as the cube: from the front X to the right, Z up, Y away from the viewer
	layout.setRotation(NavCube::viewRotation(NavCube::Front));
	const CVector2f origin = layout.axesOrigin();
	EXPECT_EQ(origin.x, layout.axesLeft() + CNavCubeLayout::AxesCorner);
	EXPECT_EQ(origin.y, layout.axesTop() + layout.axesSize() - CNavCubeLayout::AxesCorner);
	EXPECT_NEAR((layout.axisTip(0) - origin).x, CNavCubeLayout::AxisLength, 1e-4f);
	EXPECT_NEAR((layout.axisTip(0) - origin).y, 0.f, 1e-4f);
	EXPECT_NEAR((layout.axisTip(2) - origin).y, -CNavCubeLayout::AxisLength, 1e-4f);
	EXPECT_NEAR((layout.axisTip(1) - origin).norm(), 0.f, 1e-4f);
	EXPECT_NEAR(layout.axisDepth(1), 1.f, 1e-5f);
	EXPECT_NEAR(layout.axisDepth(0), 0.f, 1e-5f);
	// from the top Y up the screen, Z at the viewer
	layout.setRotation(NavCube::viewRotation(NavCube::Top));
	EXPECT_NEAR((layout.axisTip(1) - layout.axesOrigin()).y, -CNavCubeLayout::AxisLength, 1e-4f);
	EXPECT_NEAR(layout.axisDepth(2), -1.f, 1e-5f);
}

TEST(CUTMtledNavCube, theLabelsAndTheTips)
{
	// the labels of a cube of 64 pixels at least as large as the small text of the window
	EXPECT_GE(CNavCubeControl::labelPixelSize(CNavCubeLayout::HalfSide), 10);
	EXPECT_GE(CNavCubeControl::labelPixelSize(2.f * CNavCubeLayout::HalfSide), 20);
	SCubeHit hit;
	EXPECT_TRUE(CNavCubeControl::toolTip(hit).isEmpty());
	hit.Kind = SCubeHit::View;
	hit.Target = SCubeView(1, -1, 1);
	EXPECT_EQ(CNavCubeControl::toolTip(hit).toStdString(), "Turn to the top front right view; drag to orbit");
	hit.Target = NavCube::Front;
	EXPECT_EQ(CNavCubeControl::toolTip(hit).toStdString(), "Turn to the front view; drag to orbit");
	hit.Kind = SCubeHit::Home;
	EXPECT_NE(CNavCubeControl::toolTip(hit).indexOf("Home"), -1);
}

// The home button in the top right corner of the cube's box, 4 pixels of the design in from its top and right edges: clear of
// the cube as it is drawn and of its click areas by a gap that shows, in the 26 views and wherever an orbit turns the cube,
// at every display scale. A point of the button as it is drawn hits the button, and no point of the cube does
TEST(CUTMtledNavCube, theHomeButtonIsInTheTopRightCornerOfTheBoxClearOfTheCube)
{
	const QPalette palette = QApplication::palette();
	const std::vector<CMatrix> rotations = placementRotations();
	const float scales[] = { 1.f, 1.25f, 1.5f, 2.f, 3.f };
	for (float scale : scales)
	{
		SCOPED_TRACE(scale);
		CNavCubeLayout layout;
		layout.place(1000.f * scale, 800.f * scale, scale);
		ASSERT_TRUE(layout.shown());
		const float unit = layout.unit(), radius = layout.homeRadius();
		const CVector2f button = layout.homeCentre();
		// in the box, as far in from its right edge as from its top edge
		const float fromRight = layout.left() + layout.size() - (button.x + radius), fromTop = button.y - radius - layout.top();
		EXPECT_NEAR(fromRight, 4.f * unit, 1e-3f) << "the home button is not at the right edge of the box";
		EXPECT_NEAR(fromTop, 4.f * unit, 1e-3f) << "the home button is not at the top edge of the box";
		EXPECT_GT(button.x, layout.centre().x + layout.halfSide()) << "the home button is not at the right of the cube";
		EXPECT_LT(button.y, layout.centre().y - layout.halfSide()) << "the home button is not above the cube";

		// clear of the cube: the rim of the button 20 pixels of the design from it at the least; no point of a face seen hits the
		// button
		float least = 1e9f;
		for (const CMatrix &rotation : rotations)
		{
			layout.setRotation(rotation);
			least = std::min(least, distanceToCube(layout, button) - radius);
			for (uint f = 0; f < CNavCubeLayout::faceCount(); ++f)
			{
				if (layout.face(f).Facing <= 1e-3f)
					continue;
				for (float u = -1.f; u <= 1.f; u += 0.25f)
				{
					for (float v = -1.f; v <= 1.f; v += 0.25f)
						ASSERT_NE(layout.hit(facePoint(layout, f, u, v)).Kind, SCubeHit::Home) << "face " << f << " at " << u << ", " << v;
				}
			}
		}
		EXPECT_GE(least, 20.f * unit) << "the cube comes within " << least / unit << " pixels of the design of the home button";

		// a point of the button as drawn hits the button: in every pixel of the picture around its centre that is painted at
		// least half (the cube is far from there), the point nearest the centre; and those pixels are as many as a disc of its
		// radius covers
		layout.setRotation(rotations.front());
		const QImage picture = CNavCubeControl::paint(layout, SCubeHit(), false, palette);
		ASSERT_FALSE(picture.isNull());
		int painted = 0;
		const int x0 = std::max(0, (int)floorf(button.x - radius - layout.left()) - 2), x1 = std::min(picture.width() - 1, (int)ceilf(button.x + radius - layout.left()) + 2);
		const int y0 = std::max(0, (int)floorf(button.y - radius - layout.top()) - 2), y1 = std::min(picture.height() - 1, (int)ceilf(button.y + radius - layout.top()) + 2);
		for (int y = y0; y <= y1; ++y)
		{
			for (int x = x0; x <= x1; ++x)
			{
				if (qAlpha(picture.pixel(x, y)) < 128)
					continue;
				++painted;
				const float left = layout.left() + (float)x, top = layout.top() + (float)y;
				const CVector2f at(std::max(left, std::min(left + 1.f, button.x)), std::max(top, std::min(top + 1.f, button.y)));
				EXPECT_EQ(layout.hit(at).Kind, SCubeHit::Home) << "the pixel " << x << ", " << y << " of the button as drawn";
			}
		}
		EXPECT_GT(painted, (int)(2.8f * radius * radius)) << "the home button is not drawn at its place";
		// just outside its rim, nothing of the button
		const CVector2f ways[4] = { CVector2f(1.f, 0.f), CVector2f(-1.f, 0.f), CVector2f(0.f, 1.f), CVector2f(0.f, -1.f) };
		for (const CVector2f &way : ways)
		{
			EXPECT_EQ(layout.hit(button + way * (radius - 0.75f)).Kind, SCubeHit::Home);
			EXPECT_EQ(layout.hit(button + way * (radius + 0.75f)).Kind, SCubeHit::None);
		}
	}
}

// The axes in a box of their own at the bottom left corner of the view, as far in from its left and bottom edges as the cube's
// box is from its top and right ones, their origin in its middle, at every display scale. The axes with their letters stay
// inside that box (so inside the view) however they are turned, nothing of them takes the pointer, and they point as the
// faces of the cube do
TEST(CUTMtledNavCube, theAxesAreInTheBottomLeftCornerOfTheView)
{
	const std::vector<CMatrix> rotations = placementRotations();
	const float scales[] = { 1.f, 1.25f, 1.5f, 2.f, 3.f };
	for (float scale : scales)
	{
		SCOPED_TRACE(scale);
		const float width = 1000.f * scale, height = 800.f * scale;
		CNavCubeLayout layout;
		layout.place(width, height, scale);
		ASSERT_TRUE(layout.shown());
		const float unit = layout.unit();
		// the cube's box at the top right, its margin the same from both edges
		const float margin = layout.top();
		ASSERT_EQ(layout.left() + layout.size(), width - margin);
		EXPECT_EQ(layout.axesLeft(), margin) << "the axes are not at the left edge of the view";
		EXPECT_EQ(layout.axesTop() + layout.axesSize(), height - margin) << "the axes are not at the bottom edge of the view";
		EXPECT_EQ(layout.axesSize(), floorf(2.f * CNavCubeLayout::AxesCorner * unit + 0.5f));
		EXPECT_EQ(layout.axesOrigin().x, layout.axesLeft() + 0.5f * layout.axesSize());
		EXPECT_EQ(layout.axesOrigin().y, layout.axesTop() + 0.5f * layout.axesSize());
		EXPECT_TRUE(QRectF(0.f, 0.f, width, height).contains(axesBoxOf(layout)));

		// the axes with their letters inside their box whichever way they are turned: painted with a border around the box,
		// nothing in the border
		const int border = (int)ceilf(8.f * unit);
		for (const CMatrix &rotation : rotations)
		{
			layout.setRotation(rotation);
			const QImage picture = CNavCubeControl::paintAxes(layout, border);
			const int side = (int)layout.axesSize() + 2 * border;
			ASSERT_EQ(picture.width(), side);
			ASSERT_EQ(picture.height(), side);
			int outside = 0, inside = 0;
			for (int y = 0; y < side; ++y)
			{
				for (int x = 0; x < side; ++x)
				{
					if (qAlpha(picture.pixel(x, y)) == 0)
						continue;
					const bool inBox = x >= border && x < side - border && y >= border && y < side - border;
					++(inBox ? inside : outside);
				}
			}
			ASSERT_EQ(outside, 0) << "the axes reach out of their box: heading " << NavCube::orientationOf(rotation).Heading / s_Degree << ", pitch "
			                      << NavCube::orientationOf(rotation).Pitch / s_Degree;
			ASSERT_GT(inside, 0);
			// nothing of them takes the pointer
			ASSERT_EQ(layout.hit(layout.axesOrigin()).Kind, SCubeHit::None);
			for (uint axis = 0; axis < 3; ++axis)
				ASSERT_EQ(layout.hit(layout.axisTip(axis)).Kind, SCubeHit::None);
		}
		// the picture of the box alone is the box
		const QImage box = CNavCubeControl::paintAxes(layout);
		EXPECT_EQ(box.width(), (int)layout.axesSize());
		EXPECT_EQ(box.height(), (int)layout.axesSize());

		// the axes point as the faces of the cube do: each axis toward the face of its positive side (right, back, top), on the
		// screen, wherever the cube is turned (but for an axis seen end on, which has no way on the screen)
		const SCubeView positive[3] = { NavCube::Right, NavCube::Back, NavCube::Top };
		for (const SCubeView &view : NavCube::views())
		{
			layout.setRotation(NavCube::viewRotation(view));
			for (uint axis = 0; axis < 3; ++axis)
			{
				const CVector2f along = layout.axisTip(axis) - layout.axesOrigin();
				const CVector2f toFace = layout.project(positive[axis].side()) - layout.centre();
				if (along.norm() < 1e-3f)
				{
					EXPECT_LT(toFace.norm(), 1e-3f * layout.halfSide() + 1e-3f) << NavCube::viewName(view) << " axis " << axis;
					continue;
				}
				EXPECT_NEAR(along.x * toFace.y - along.y * toFace.x, 0.f, 1e-2f * layout.halfSide()) << NavCube::viewName(view) << " axis " << axis;
				EXPECT_GT(along.x * toFace.x + along.y * toFace.y, 0.f) << NavCube::viewName(view) << " axis " << axis;
			}
		}
	}
}

// The box of the axes and the cube's box apart and inside the view in every view, down to the least size of the view (64 by 64,
// CViewportWidget), at every display scale. Each has a least view of its own: the cube is made smaller in a view narrower than 390
// pixels of the design and is not shown below 234, the axes keep their 54 pixels and are shown down to 120
TEST(CUTMtledNavCube, theAxesAndTheCubeNeverMeetDownToTheLeastView)
{
	const float scales[] = { 1.f, 1.25f, 1.5f, 2.f, 3.f };
	for (float scale : scales)
	{
		SCOPED_TRACE(scale);
		int both = 0, axesAlone = 0, neither = 0;
		CNavCubeLayout layout;
		for (int h = 64; h <= 900; h += 6)
		{
			for (int w = 64; w <= 1200; w += 6)
			{
				const float width = floorf((float)w * scale), height = floorf((float)h * scale);
				layout.place(width, height, scale);
				ASSERT_EQ(layout.axesShown(), layout.axesSize() > 0.f);
				if (!layout.axesShown())
				{
					++neither;
					ASSERT_FALSE(layout.shown()) << w << " x " << h;
					ASSERT_TRUE(CNavCubeControl::paintAxes(layout).isNull());
					continue;
				}
				const QRectF view(0.f, 0.f, width, height), axes = axesBoxOf(layout);
				ASSERT_EQ(axes.width(), floorf(54.f * scale + 0.5f)) << "the axes are smaller in a view of " << w << " x " << h;
				ASSERT_TRUE(view.contains(axes)) << w << " x " << h;
				// (in their own quarter of the view, a pixel of rounding aside)
				ASSERT_LE(axes.right(), 0.5f * width + 1.f) << w << " x " << h;
				ASSERT_GE(axes.top(), 0.5f * height - 1.f) << w << " x " << h;
				if (!layout.shown())
				{
					++axesAlone;
					continue;
				}
				++both;
				const QRectF cube = boxOf(layout);
				ASSERT_TRUE(view.contains(cube)) << w << " x " << h;
				ASSERT_FALSE(cube.intersects(axes)) << "the axes and the cube meet in a view of " << w << " x " << h;
			}
		}
		EXPECT_GT(both, 0);
		EXPECT_GT(axesAlone, 0);
		EXPECT_GT(neither, 0);
	}
	// at 100 %: the least view shows neither, 120 pixels on the narrower side the axes, 234 both, one pixel less not
	CNavCubeLayout layout;
	const struct
	{
		float Width, Height;
		bool Axes, Cube;
	} views[] = { { 64.f, 64.f, false, false }, { 119.f, 600.f, false, false }, { 600.f, 119.f, false, false }, { 120.f, 120.f, true, false }, { 233.f, 600.f, true, false },
		{ 234.f, 234.f, true, true } };
	for (const auto &view : views)
	{
		layout.place(view.Width, view.Height, 1.f);
		EXPECT_EQ(layout.axesShown(), view.Axes) << view.Width << " x " << view.Height;
		EXPECT_EQ(layout.shown(), view.Cube) << view.Width << " x " << view.Height;
	}
	EXPECT_GE(boxOf(layout).left() - axesBoxOf(layout).right(), 70.f) << "the axes and the cube in the smallest view that shows both";
	EXPECT_GE(axesBoxOf(layout).top() - boxOf(layout).bottom(), 70.f);
}
