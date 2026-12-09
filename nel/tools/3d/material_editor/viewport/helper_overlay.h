/**
 * \file helper_overlay.h
 * \brief What the view draws over the scene for the nodes that are no shapes: the lights, the PACS primitives, and
 * the markers of the further categories of the view filter (cameras, dummies and targets, the bones of a skeleton).
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#ifndef NL_MATERIAL_EDITOR_HELPER_OVERLAY_H
#define NL_MATERIAL_EDITOR_HELPER_OVERLAY_H

#include <nel/misc/types_nl.h>

#include <map>
#include <set>
#include <vector>

#include <QtGlobal>

#include <nel/3d/frustum.h>
#include <nel/3d/material.h>
#include <nel/3d/texture.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/misc/aabbox.h>
#include <nel/misc/matrix.h>
#include <nel/misc/rgba.h>
#include <nel/misc/smart_ptr.h>
#include <nel/misc/vector.h>

#include "viewport/viewport_options.h"

namespace NL3D {
class IDriver;
}

/// The view nodes of the helpers start here (those of the shapes of a document are below it, those of its landscape
/// zones from 0x80000000): this plus the node of the scene the helper is drawn for. Those of a light no node of the
/// scene is found for start at UnboundHelperViewNodeBase (plus the index of the light among the lights of the file).
const quint32 HelperViewNodeBase = 0x40000000u;
const quint32 UnboundHelperViewNodeBase = 0x60000000u;
/// The view nodes of the cells of the ligo grid that no node of the scene stands behind (a cell of the transition scheme no brick
/// stands on): this plus the index of the cell.
const quint32 UnboundLigoViewNodeBase = UnboundHelperViewNodeBase + 0x01000000u;

/// The most lines one draw of the view gives a driver. The Direct3D driver takes fewer primitives a call than the cap of
/// its device, which is 65535 on the least of them.
const uint ViewLinesPerDraw = 65534;

/// One draw of a run of lines of a vertex buffer: its first vertex, and how many lines.
struct SLineDraw
{
	uint FirstVertex;
	uint Lines;
};

/// The draws of a run of lines, two vertices a line from a first vertex of the buffer: none of more than perDraw lines.
std::vector<SLineDraw> viewLineDraws(uint firstVertex, uint lines, uint perDraw = ViewLinesPerDraw);

/// What a helper of the view is.
enum THelperKind
{
	/// A light of the file: an icon at the light and the handles its kind has (SViewHelper::Light).
	HelperLight = 0,
	/// A PACS box: the upright box the collision of the game takes it for.
	HelperPacsBox,
	/// A PACS cylinder.
	HelperPacsCylinder,
	//! \name Markers: an icon at the node, lines from it to SViewHelper::Links, in SViewHelper::Color (addMarker)
	//@{
	/// A camera of the file.
	HelperCamera,
	/// A dummy or another helper object of the file.
	HelperDummy,
	/// The target a light or a camera looks at.
	HelperTarget,
	//@}
	//! \name Bones of a skeleton: a mark at the joint and a line to each of SViewHelper::Links, the children (addBone)
	//@{
	/// A bone.
	HelperBone,
	/// The root of the skeleton: a bone with a ring around its mark.
	HelperBoneRoot,
	//@}
	//! \name Markers of references by name (addMarker): the icon at the node that names or is named, its lines
	//@{
	/// A bone that takes its scale from another node: its icon at the bone, a line to that node.
	HelperBoneScale,
	/// The pivot of the radial normals of meshes: its icon at the pivot, a line to each mesh that names it.
	HelperPivot,
	//@}
	/// An instance of an instance group whose shape is not its node's own: its icon, and lines along the three axes of
	/// its node to SViewHelper::Axes in red, green and blue (addInstance).
	HelperInstance,
	/// A particle system: its icon (addMarker).
	HelperParticles,
	/// Cells of the ligo grid, outlined on the ground, each with the number of its brick where it has one (addLigo).
	HelperLigo,
	/// One level of a multi-LOD shape: its number on a disc, in a row at the shape with the marks of the other levels (addLodLevel).
	HelperLodLevel,
	HelperKindCount
};

/// The category of the view filter the helpers of a kind are shown with: the one place that ties a kind to its box.
/// A kind added to THelperKind gets its case here (the compiler names a missing one).
inline TShowCategory helperShowCategory(THelperKind kind)
{
	switch (kind)
	{
	case HelperLight:
		return ShowLights;
	case HelperPacsBox:
	case HelperPacsCylinder:
		return ShowPacs;
	case HelperCamera:
	case HelperDummy:
	case HelperTarget:
		return ShowCameras;
	case HelperBone:
	case HelperBoneRoot:
		return ShowBones;
	case HelperBoneScale:
		return ShowBoneScale;
	case HelperPivot:
		return ShowPivots;
	case HelperInstance:
		return ShowInstances;
	case HelperParticles:
		return ShowParticles;
	case HelperLigo:
		return ShowLigo;
	case HelperLodLevel:
		return ShowLods;
	case HelperKindCount:
		break;
	}
	return ShowLights;
}

/// How many number cells the icon picture has: the numbers 0 to 11 on a disc (the bricks of a transition scheme, the levels of a
/// LOD list).
const uint HelperIconNumbers = 12;

/// The cells of the icon picture (paintHelperIcons), left to right. The first four are the kinds of light, in the
/// order of THelperLight.
enum THelperIcon
{
	HelperIconLightDirectional = 0,
	HelperIconLightPoint,
	HelperIconLightSpot,
	HelperIconLightAmbient,
	HelperIconCamera,
	HelperIconDummy,
	HelperIconTarget,
	/// A question mark: a helper that stands for a reference that resolves to nothing (SViewHelper::Problem).
	HelperIconProblem,
	/// A bone that takes its scale from another node: two arrows apart.
	HelperIconBoneScale,
	/// The pivot of radial normals: a dot with rays.
	HelperIconPivot,
	/// An instance of an instance group: two boxes, one the copy of the other.
	HelperIconInstance,
	/// A particle system: sparks rising from a point.
	HelperIconParticles,
	/// The number 0 on a disc; the cell of the number n is this plus n, up to HelperIconNumbers - 1.
	HelperIconNumber0,
	HelperIconCount = HelperIconNumber0 + HelperIconNumbers
};
/// How many cells the icon picture is wide: a power of two that holds HelperIconCount (raise it with the icons).
const uint HelperIconColumns = 32;

/// The icon of a marker kind.
inline THelperIcon helperMarkerIcon(THelperKind kind)
{
	switch (kind)
	{
	case HelperCamera:
		return HelperIconCamera;
	case HelperTarget:
		return HelperIconTarget;
	case HelperBoneScale:
		return HelperIconBoneScale;
	case HelperPivot:
		return HelperIconPivot;
	case HelperInstance:
		return HelperIconInstance;
	case HelperParticles:
		return HelperIconParticles;
	default:
		return HelperIconDummy;
	}
}

/// The kind of a light as its handles are drawn (TLightKind of lighting.h without the header).
enum THelperLight
{
	HelperLightDirectional = 0,
	HelperLightPoint,
	HelperLightSpot,
	HelperLightAmbient,
	HelperLightCount
};

/// One cell of the ligo grid a helper of kind HelperLigo outlines: the square of SViewHelper::CellSize metres whose lower corner
/// is (X, Y) cells from the origin of the world, in the plane at the height Z.
struct SViewCell
{
	sint32 X = 0;
	sint32 Y = 0;
	float Z = 0.f;
	/// The number drawn at the middle of the cell (the brick of a cell of the transition scheme), -1: none.
	sint32 Number = -1;
	/// Drawn in red: the cell stands for something that is missing (a cell no brick stands on).
	bool Problem = false;
};

/**
 * One thing the view draws over the scene for a node that is no shape. A helper is no part of the exported scene: it
 * is no instance of the scene, takes no light, casts nothing and is written by no export.
 */
struct SViewHelper
{
	/// The view node (the Scene panel hides it, the selection outlines it): HelperViewNodeBase plus the node of the
	/// scene. A node may have several helpers, of different kinds (a dummy that is also a pivot): the eye of the node
	/// hides all of them, each is shown by the category of its own kind, and a click on any selects the node.
	quint32 ViewNode = 0;
	THelperKind Kind = HelperLight;
	/// Where it is, in the space of the view.
	NLMISC::CVector Position = NLMISC::CVector::Null;

	//! \name A marker (the kinds from HelperCamera on): an icon at Position, in Color
	//@{
	/// Lines from Position to these places (the meshes that use a pivot, the node a bone takes its scale from; of a
	/// bone, its children).
	std::vector<NLMISC::CVector> Links;
	/// The marker stands for something that is wrong (a name that names no node, a particle system that names no file):
	/// drawn in red, with the question mark in place of the icon of its kind.
	bool Problem = false;
	/// An instance: the tips of the X, Y and Z axes of its node, drawn from Position in red, green and blue (none: the icon
	/// alone).
	std::vector<NLMISC::CVector> Axes;
	//@}

	//! \name A level of a multi-LOD shape (HelperLodLevel): Position is where the row of the shape begins, the same for every level
	//@{
	/// The level, from 1 (the node with the LOD list); its mark stands (Level - 1) marks to the right of the first, on the screen.
	uint Level = 0;
	/// The view node of the shape (CSceneBinding's), which setLodShown says the level of that is drawn.
	quint32 Group = 0;
	//@}

	//! \name Cells of the ligo grid (HelperLigo): Position is the middle of the first, Color the color of their edges
	//@{
	std::vector<SViewCell> Cells;
	/// The side of a cell, in metres.
	float CellSize = 160.f;
	//@}

	//! \name A light
	//@{
	THelperLight Light = HelperLightPoint;
	/// The color of the light; the icon and the handles are drawn in it (a dark one lightened, so that it is seen). Of a
	/// marker: the color of its icon and its lines.
	NLMISC::CRGBA Color = NLMISC::CRGBA::White;
	/// Drawn dim, with its icon and the line to its target alone: a light whose parameters no export of the file reads
	/// (the target is that of its node, whatever reads the light).
	bool Dim = false;
	/// The way it shines (a directional or spot light), a unit vector.
	NLMISC::CVector Direction = NLMISC::CVector(0.f, 0.f, -1.f);
	/// It looks at a target node: a line to it and a mark at it.
	bool HasTarget = false;
	NLMISC::CVector Target = NLMISC::CVector::Null;
	/// Full light up to Begin, none beyond End (metres); both 0: no attenuation, no range drawn.
	float AttenuationBegin = 0.f;
	float AttenuationEnd = 0.f;
	/// A spot light: the half-angles of the hotspot and of the falloff, in radians.
	float SpotAngleBegin = 0.f;
	float SpotAngleEnd = 0.f;
	//@}

	//! \name A PACS primitive, as the collision takes it: upright, turned about Z, from Position.z up
	//@{
	/// The turn about Z of a box, in radians (a cylinder has none).
	float Orientation = 0.f;
	/// A box: its size along its own X and Y. A cylinder: Length[0] its radius.
	float Length[2] = { 0.f, 0.f };
	float Height = 0.f;
	//@}
};

/**
 * The helpers of a view: their lines and icons built for a camera, drawn after the scene, and found at a pixel. The
 * geometry is made again for every frame (the icons face the camera at a constant size on the screen); a model has
 * tens of helpers.
 */
class CHelperOverlay
{
public:
	/// What was built for a frame.
	struct SCounts
	{
		uint Helpers = 0;
		uint Lines = 0;
		uint Icons = 0;
	};

	/// The side of an icon on the screen, in pixels at a display scale of 1 (build takes the scale).
	static const uint IconPixels = 24;
	/// How near a pixel is to a line of a helper to pick it, in pixels at a display scale of 1.
	static const uint PickPixels = 5;
	/// From the middle of the mark at the target of a light to its corners, in pixels at a display scale of 1.
	static const uint MarkPixels = 5;

	CHelperOverlay();
	~CHelperOverlay();

	/// The helpers of the model shown; replaces the ones before.
	void setHelpers(const std::vector<SViewHelper> &helpers);
	const std::vector<SViewHelper> &helpers() const { return m_Helpers; }
	bool empty() const { return m_Helpers.empty(); }
	/// The kinds that are drawn (the view filter): a helper of another kind is neither drawn nor picked.
	void setKindShown(THelperKind kind, bool shown);
	bool kindShown(THelperKind kind) const { return m_KindShown[kind]; }
	/// The level each multi-LOD shape draws now, by the view node of the shape (the mark of that level is bright).
	void setLodShown(const std::map<quint32, uint> &shown) { m_LodShown = shown; }
	/// The view nodes that are not drawn (the eyes of the Scene panel).
	void setHidden(const std::set<quint32> &hidden) { m_Hidden = hidden; }
	/// The view nodes drawn brighter (the selection).
	void setSelected(const std::set<quint32> &selected) { m_Selected = selected; }
	/// The length of a direction arrow of a light without a target and without a range, in metres (the view gives a
	/// part of the radius of the scene).
	void setArrowLength(float length) { m_ArrowLength = length; }

	/// Whether the kind of a helper of the view node is shown, hidden or not (of several helpers: of any of them);
	/// false for a view node that is no helper.
	bool isShown(quint32 viewNode) const;
	/// Whether a helper of the view node is drawn: its kind is shown and the view node is not hidden; false for a view
	/// node that is no helper.
	bool isDrawn(quint32 viewNode) const;
	/// The box the helpers of a view node take in the world, those whose kind is shown: the primitive; the light, with
	/// handles also its target and its range; a marker, with handles also the places of its links. False for a view
	/// node without a helper of a kind that is shown.
	bool bounds(quint32 viewNode, NLMISC::CAABBox &box, bool handles) const;

	/// Builds the lines and the icons for a camera (its matrix in the world, its frustum, the size of the view in
	/// device pixels) at a display scale: what has a size on the screen (the icons, the mark of a target, the reach of
	/// a pick) is that many device pixels larger, as the outline of the selection is. Without a driver: tests read
	/// counts() and pick() after it.
	void build(const NLMISC::CMatrix &camera, const NL3D::CFrustum &frustum, uint width, uint height, float displayScale = 1.f);
	const SCounts &counts() const { return m_Counts; }
	/// Draws what build made, in the world (the caller has set the camera's matrices and an identity model matrix):
	/// first all of it faintly whatever covers it, then against the depth of the frame.
	void draw(NL3D::IDriver *driver);
	/// The helper drawn at a pixel of the view as build saw it (top row 0): its icon, or a line of it within
	/// PickPixels; the nearest to the camera when several are. 0 when none.
	quint32 pick(int x, int y) const;
	/// Where a point of the world is on the screen of the last build, in pixels (top row 0); false behind the camera.
	bool project(const NLMISC::CVector &world, float &x, float &y, float &depth) const;

	/// Lets go of what belongs to a driver (its texture and materials are made again with the next one).
	void release();

private:
	struct SLine
	{
		NLMISC::CVector A, B;
		NLMISC::CRGBA Color;
		uint Helper;
	};
	struct SIcon
	{
		/// The centre in the world, the half side in the world, the cell of the icon picture.
		NLMISC::CVector Centre;
		float Half;
		uint Cell;
		NLMISC::CRGBA Color;
		uint Helper;
	};

	void addLine(uint helper, const NLMISC::CVector &a, const NLMISC::CVector &b, NLMISC::CRGBA color);
	void addCircle(uint helper, const NLMISC::CVector &centre, const NLMISC::CVector &u, const NLMISC::CVector &v, float radius, NLMISC::CRGBA color);
	void addLight(uint helper, const SViewHelper &h, bool selected);
	void addPacs(uint helper, const SViewHelper &h, bool selected);
	void addMarker(uint helper, const SViewHelper &h, bool selected);
	void addBone(uint helper, const SViewHelper &h, bool selected);
	void addInstance(uint helper, const SViewHelper &h, bool selected);
	void addLigo(uint helper, const SViewHelper &h, bool selected);
	void addLodLevel(uint helper, const SViewHelper &h, bool selected);
	float worldPerPixel(const NLMISC::CVector &world) const;
	void ensureMaterials();
	void fillBuffers();

	std::vector<SViewHelper> m_Helpers;
	bool m_KindShown[HelperKindCount];
	std::set<quint32> m_Hidden;
	std::set<quint32> m_Selected;
	std::map<quint32, uint> m_LodShown;
	float m_ArrowLength = 1.f;

	// the last build
	NLMISC::CMatrix m_Camera;
	NLMISC::CMatrix m_View;
	NL3D::CFrustum m_Frustum;
	uint m_Width = 0;
	uint m_Height = 0;
	float m_DisplayScale = 1.f;
	std::vector<SLine> m_Lines;
	std::vector<SIcon> m_Icons;
	SCounts m_Counts;

	// the driver's side
	NL3D::CVertexBuffer m_LineVertices;
	NL3D::CVertexBuffer m_IconVertices;
	NL3D::CMaterial m_LineMaterial;
	NL3D::CMaterial m_LineGhostMaterial;
	NL3D::CMaterial m_IconMaterial;
	NL3D::CMaterial m_IconGhostMaterial;
	NLMISC::CSmartPtr<NL3D::ITexture> m_IconTexture;
	std::vector<uint8> m_IconPixels;
	bool m_MaterialsReady = false;
};

/// The picture of the icons, one cell per THelperIcon side by side in HelperIconColumns cells, each \a cell pixels
/// square: RGBA rows from the top, white shapes with a dark rim (the view tints them with the color of the helper).
void paintHelperIcons(std::vector<uint8> &rgba, uint cell);

#endif // NL_MATERIAL_EDITOR_HELPER_OVERLAY_H
