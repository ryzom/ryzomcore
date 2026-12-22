/**
 * \file nav_cube.h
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

#ifndef NL_MATERIAL_EDITOR_NAV_CUBE_H
#define NL_MATERIAL_EDITOR_NAV_CUBE_H

#include <nel/misc/types_nl.h>
#include <nel/misc/matrix.h>
#include <nel/misc/vector.h>
#include <nel/misc/vector_2f.h>

#include <string>
#include <vector>

/**
 * A view of the navigation cube: the side of the cube the camera looks from toward what the view looks at, -1, 0 or 1 per
 * axis of the world (not all 0). NeL's axes are those of the scenes: X to the right, Y away from the front, Z up. A face
 * is a straight view (the front is the -Y side: the camera there looks along +Y; the left is -X, the top +Z), an edge the
 * view between its two faces, a corner the view between its three: 26 views.
 */
struct SCubeView
{
	sint8 X = 0;
	sint8 Y = 0;
	sint8 Z = 0;

	SCubeView() { }
	SCubeView(int x, int y, int z)
	    : X((sint8)x)
	    , Y((sint8)y)
	    , Z((sint8)z)
	{
	}

	/// Each component -1, 0 or 1, not all 0.
	bool valid() const;
	/// The axes it takes: 1 for a face, 2 for an edge, 3 for a corner.
	int axes() const { return (X != 0 ? 1 : 0) + (Y != 0 ? 1 : 0) + (Z != 0 ? 1 : 0); }
	/// The side toward the camera, not normalised.
	NLMISC::CVector side() const { return NLMISC::CVector((float)X, (float)Y, (float)Z); }
	bool operator==(const SCubeView &other) const { return X == other.X && Y == other.Y && Z == other.Z; }
	bool operator!=(const SCubeView &other) const { return !(*this == other); }
};

/**
 * How a camera is turned: the heading of its line of sight in the ground plane (radians, counterclockwise from +X), the
 * pitch of the line of sight above that plane (radians, negative looking down, -Pi/2 to Pi/2) and its roll about the line
 * of sight (radians, 0 upright: the world's up is up on the screen). A camera looking straight down or up has the heading
 * of the top of the screen (straight down) or of its bottom (straight up), so that the heading turns continuously into
 * those views. The navigation never rolls the camera; the roll is there so that any camera can be told.
 */
struct SCubeOrientation
{
	float Heading = 0.f;
	float Pitch = 0.f;
	float Roll = 0.f;
};

namespace NavCube {

/// The front view: the camera on the -Y side.
const SCubeView Front(0, -1, 0);
const SCubeView Back(0, 1, 0);
const SCubeView Left(-1, 0, 0);
const SCubeView Right(1, 0, 0);
const SCubeView Top(0, 0, 1);
const SCubeView Bottom(0, 0, -1);

/// The 26 views: the six faces (front, back, left, right, top, bottom), then the twelve edges, then the eight corners.
const std::vector<SCubeView> &views();

/// The name of a view: its faces joined with '-', top or bottom first, then front or back, then left or right
/// ("top", "top-front", "front-right", "bottom-back-left"); empty for a view that is not valid.
std::string viewName(const SCubeView &view);
/// The view of a name: its faces joined with '-' in any order, each axis once, in lower case. False for any other text.
bool viewFromName(const std::string &name, SCubeView &view);
/// The name in the window: "Front", "Top front right"; empty for a view that is not valid.
std::string viewLabel(const SCubeView &view);

/// The orientation of a camera matrix (its rotation; the position does not count).
SCubeOrientation orientationOf(const NLMISC::CMatrix &camera);
/// The rotation of an orientation: I to the right, J along the line of sight, K up, as the camera of NeL.
NLMISC::CMatrix rotationOf(const SCubeOrientation &orientation);
/// The orientation of a view: looking from its side at the centre, upright. Straight down (the top view) the top of the
/// screen is +Y, straight up (the bottom view) it is -Y: +X is to the right in the front, top and bottom views, as in
/// the straight views of modelling programs.
SCubeOrientation viewOrientation(const SCubeView &view);
NLMISC::CMatrix viewRotation(const SCubeView &view);

/// The orientation at t (0 to 1) of a turn from one orientation to another: the heading the shorter way round (by
/// +Pi when the two are opposite), the pitch and the roll in a straight line. The camera turns as an orbit of the
/// navigation turns it: an upright camera stays upright on the way.
SCubeOrientation interpolate(const SCubeOrientation &from, const SCubeOrientation &to, float t);
/// The ease of a turn: slow at its start and its end (smoothstep of t, 0 to 1).
float ease(float t);

/// The camera with a rotation that looks at a pivot from a distance: its position is pivot - J * distance.
NLMISC::CMatrix cameraAt(const NLMISC::CMatrix &rotation, const NLMISC::CVector &pivot, float distance);

/// The view whose side is nearest to where the camera looks from (the opposite of its line of sight), and the angle
/// between the two in radians.
SCubeView nearestView(const NLMISC::CMatrix &camera, float &angle);
/// The largest angle between the axes of the camera and those of a view's rotation, in radians: 0 when the camera is
/// turned exactly as the view.
float angleToView(const NLMISC::CMatrix &camera, const SCubeView &view);

} // namespace NavCube

/// What a point of the navigation cube's box is on: nothing, a view of the cube (a face, an edge or a corner), the
/// home button.
struct SCubeHit
{
	enum TKind
	{
		None = 0,
		View,
		Home
	};
	TKind Kind = None;
	SCubeView Target;

	bool operator==(const SCubeHit &other) const { return Kind == other.Kind && (Kind != View || Target == other.Target); }
	bool operator!=(const SCubeHit &other) const { return !(*this == other); }
};

/**
 * The navigation cube as it is drawn: in a square box at the top right corner of the view, the cube of side 2 (-1 to 1
 * per axis) seen in an orthographic projection with the rotation of the view's camera, so that it is turned as the
 * scene is. Positions are device pixels of the view, from its top left, y down. Each face is divided as a grid of three
 * by three: its middle is the face's straight view, a band along a side the view of the edge there, a square at a corner
 * the view of that corner; the bands are EdgeBand of the side wide. The home button is a round button in the top right
 * corner of the box, which the cube never reaches however it is turned. The axes of the world, turned as the cube, are
 * in a square box of their own at the bottom left corner of the view, as far from its edges as the cube's box is from
 * the top right one: red for X, green for Y and blue for Z (the colours of the Zone Painter's gizmo). Whether each of the
 * two is shown is a rule of its own size: the cube is made smaller in a small view, the axes, whose letters would no
 * longer read, keep their size. Only the cube and the home button take the pointer.
 */
class CNavCubeLayout
{
public:
	/// In pixels at a display scale of 100 %: the side of the box, its margin from the edges of the view (and that of the
	/// box of the axes), half the side of the cube, and the radius of the home button and the place of its centre from the
	/// box's top right corner, each way.
	static const float BoxSize;
	static const float Margin;
	static const float HalfSide;
	static const float HomeRadius;
	static const float HomeCorner;
	/// The width of the band of an edge, as a part of the side of a face.
	static const float EdgeBand;
	/// The origin of the axes from each edge of their box, in its middle (the box is twice that a side), and the length of
	/// an axis, in pixels at 100 %.
	static const float AxesCorner;
	static const float AxisLength;
	/// The narrower side of the smallest view the axes are shown in, in pixels at 100 %: twice their box with its margin, so
	/// that they never reach the middle of the view.
	static const float AxesLeastView;
	/// The cube is made smaller in a view smaller than ShrinkBelow boxes on its narrower side, down to MinimumFactor of
	/// its size, and it is not shown in a view smaller than that.
	static const float ShrinkBelow;
	static const float MinimumFactor;

	struct SFace
	{
		/// The face's view: its normal.
		SCubeView Normal;
		/// The axes in its plane, the label's right and up: those of its straight view's camera.
		NLMISC::CVector U;
		NLMISC::CVector V;
		/// How much it faces the camera, the cosine between its normal and the way to the camera: seen when above 0.
		float Facing = 0.f;
		/// The point of the face at (u, v), -1 to 1 each, is Origin + u * AxisU + v * AxisV on the screen.
		NLMISC::CVector2f Origin;
		NLMISC::CVector2f AxisU;
		NLMISC::CVector2f AxisV;
	};

	CNavCubeLayout();

	/// The view's size in device pixels and its display scale (device pixels per pixel): the box and the box of the axes
	/// take their places.
	void place(float viewWidth, float viewHeight, float scale);
	/// The rotation of the view's camera (its position does not count).
	void setRotation(const NLMISC::CMatrix &camera);
	const NLMISC::CMatrix &rotation() const { return m_Rotation; }

	/// Whether the cube is shown: the view is large enough.
	bool shown() const { return m_Size > 0.f; }
	/// The box: its top left corner and its side, device pixels.
	float left() const { return m_Left; }
	float top() const { return m_Top; }
	float size() const { return m_Size; }
	/// Device pixels per pixel of the design: the display scale, times the shrink of a small view.
	float unit() const { return m_Unit; }
	/// The centre of the cube on the screen, and half its side in device pixels.
	NLMISC::CVector2f centre() const;
	float halfSide() const { return HalfSide * m_Unit; }
	/// The home button: its centre and radius.
	NLMISC::CVector2f homeCentre() const;
	float homeRadius() const { return HomeRadius * m_Unit; }

	/// The six faces in the order front, back, left, right, top, bottom.
	const SFace &face(uint index) const { return m_Faces[index]; }
	static uint faceCount() { return 6; }
	/// A point of the cube's space (-1 to 1 per axis on the cube) on the screen.
	NLMISC::CVector2f project(const NLMISC::CVector &point) const;
	/// The face coordinates (-1 to 1 on the face) of a point of the screen in the plane of a face; false for a face turned
	/// away.
	bool faceCoordinates(uint index, const NLMISC::CVector2f &point, float &u, float &v) const;
	/// The view of a point of a face in face coordinates: the middle of the face, a band of an edge, a corner.
	static SCubeView viewOfFacePoint(const SFace &face, float u, float v);
	/// The part of a face that a view covers there, in face coordinates; false when the view is not on that face.
	static bool facePartOf(const SFace &face, const SCubeView &view, float &u0, float &v0, float &u1, float &v1);

	/// What a point of the screen is on.
	SCubeHit hit(const NLMISC::CVector2f &point) const;
	/// Whether the axes are shown: the view is large enough for them, whether or not it is for the cube.
	bool axesShown() const { return m_AxesSize > 0.f; }
	/// Device pixels per pixel of the design of the axes: the display scale.
	float axesUnit() const { return m_Scale; }
	/// The box of the axes at the bottom left of the view: its top left corner and its side, device pixels (a side of 0
	/// while they are not shown).
	float axesLeft() const { return m_AxesLeft; }
	float axesTop() const { return m_AxesTop; }
	float axesSize() const { return m_AxesSize; }
	/// The axes: their origin on the screen, the middle of their box, the end of an axis (0 X, 1 Y, 2 Z) and how far it
	/// points away from the viewer (-1 straight at the viewer, 1 straight away).
	NLMISC::CVector2f axesOrigin() const;
	NLMISC::CVector2f axisTip(uint axis) const;
	float axisDepth(uint axis) const;

private:
	void update();

	float m_ViewWidth = 0.f;
	float m_ViewHeight = 0.f;
	float m_Scale = 1.f;
	float m_Left = 0.f;
	float m_Top = 0.f;
	float m_Size = 0.f;
	float m_Unit = 1.f;
	float m_AxesLeft = 0.f;
	float m_AxesTop = 0.f;
	float m_AxesSize = 0.f;
	NLMISC::CMatrix m_Rotation;
	SFace m_Faces[6];
};

#endif // NL_MATERIAL_EDITOR_NAV_CUBE_H
