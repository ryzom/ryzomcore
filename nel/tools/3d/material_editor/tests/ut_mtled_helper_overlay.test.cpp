/**
 * \file ut_mtled_helper_overlay.test.cpp
 * \brief Tests of the helpers the view draws for lights and PACS primitives: what is built for a camera, without a driver.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#include "viewport/helper_overlay.h"
#include "viewport/viewport_options.h"

#include <nel/3d/frustum.h>
#include <nel/misc/aabbox.h>
#include <nel/misc/matrix.h>

#include <gtest/gtest.h>

#include <cmath>
#include <set>
#include <string>
#include <vector>

namespace {

/// A camera at (0, -10, 0) that looks along +Y (the axes of a NeL camera: X right, Y ahead, Z up), with a field of view
/// of 90 degrees each way, on a view of 400 by 400 pixels: a point at the origin is at the centre of the view, and at
/// its depth of 10 m a metre is 20 pixels.
struct SCamera
{
	NLMISC::CMatrix Matrix;
	NL3D::CFrustum Frustum;

	SCamera()
	{
		Matrix.identity();
		Matrix.setPos(NLMISC::CVector(0.f, -10.f, 0.f));
		Frustum.init(-0.1f, 0.1f, -0.1f, 0.1f, 0.1f, 1000.f, true);
	}
};

SViewHelper pointLight(quint32 viewNode, const NLMISC::CVector &position)
{
	SViewHelper helper;
	helper.ViewNode = viewNode;
	helper.Kind = HelperLight;
	helper.Light = HelperLightPoint;
	helper.Position = position;
	return helper;
}

} // namespace

// The words of the view filter: the two presets, a list, none; a word that is no category is said and changes nothing
TEST(CUTMtledHelperOverlay, theWordsOfTheViewFilter)
{
	EXPECT_EQ(std::string("everything"), showMaskText(ShowEverything));
	EXPECT_EQ(std::string("exported,particles,zones"), showMaskText(ShowExportedOnly)) << "what the game draws: the shapes, the particle systems and the landscape";
	EXPECT_EQ(std::string("none"), showMaskText(0));
	EXPECT_EQ(std::string("exported,lights,pacs"), showMaskText(showBit(ShowExported) | showBit(ShowLights) | showBit(ShowPacs)));
	EXPECT_STREQ("exported", showPresetName(ShowExportedOnly));
	EXPECT_STREQ("everything", showPresetName(ShowEverything));
	EXPECT_STREQ("custom", showPresetName(showBit(ShowLights)));
	EXPECT_STREQ("custom", showPresetName(0));
	for (uint32 mask = 0; mask <= ShowEverything; ++mask)
	{
		uint32 back = ~0u;
		std::string unknown;
		ASSERT_TRUE(showMaskFromText(showMaskText(mask), back, unknown)) << showMaskText(mask) << ": " << unknown;
		EXPECT_EQ(mask, back) << showMaskText(mask);
	}
	uint32 mask = 123;
	std::string unknown;
	EXPECT_TRUE(showMaskFromText(" collision_exterior , collision_interior ", mask, unknown));
	EXPECT_EQ(showBit(ShowCollisionExterior) | showBit(ShowCollisionInterior), mask);
	mask = 123;
	EXPECT_FALSE(showMaskFromText("exported,furniture", mask, unknown));
	EXPECT_EQ(std::string("furniture"), unknown);
	// the text of the settings by the version of its boxes: "portals" of the first filter was the portals and the clusters
	mask = 123;
	EXPECT_TRUE(showMaskFromSettings("exported,portals", 1, mask, unknown));
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowPortals) | showBit(ShowClusters) | showBit(ShowZones) | showBit(ShowParticles), mask);
	EXPECT_TRUE(showMaskFromSettings("exported,portals", ShowTextVersion, mask, unknown));
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowPortals), mask);
	EXPECT_TRUE(showMaskFromSettings("exported,clusters", ShowTextVersion, mask, unknown));
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowClusters), mask);
	EXPECT_TRUE(showMaskFromSettings("exported", 1, mask, unknown));
	EXPECT_EQ(ShowExportedOnly, mask);
	// before version 3 the box of the exported shapes showed the landscape zones too; before version 4 no box drew the particle
	// systems, which the game draws with its shapes
	EXPECT_TRUE(showMaskFromSettings("exported,lights", 2, mask, unknown));
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowLights) | showBit(ShowZones) | showBit(ShowParticles), mask);
	EXPECT_TRUE(showMaskFromSettings("lights", 2, mask, unknown));
	EXPECT_EQ(showBit(ShowLights), mask);
	EXPECT_TRUE(showMaskFromSettings("exported,zones", 3, mask, unknown));
	EXPECT_EQ(ShowExportedOnly, mask) << "the default of version 3 is the default of version 4";
	EXPECT_TRUE(showMaskFromSettings("exported,lights", 3, mask, unknown));
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowLights) | showBit(ShowParticles), mask);
	EXPECT_TRUE(showMaskFromSettings("lights,particles", 3, mask, unknown));
	EXPECT_EQ(showBit(ShowLights) | showBit(ShowParticles), mask);
	EXPECT_TRUE(showMaskFromSettings("lights", 3, mask, unknown));
	EXPECT_EQ(showBit(ShowLights), mask);
	EXPECT_TRUE(showMaskFromSettings("exported", ShowTextVersion, mask, unknown));
	EXPECT_EQ(showBit(ShowExported), mask) << "a text of this version is read word for word";
	EXPECT_TRUE(showMaskFromSettings("everything", 1, mask, unknown));
	EXPECT_EQ(ShowEverything, mask);
	mask = 123;
	EXPECT_FALSE(showMaskFromSettings("exported,furniture", 1, mask, unknown));
	EXPECT_EQ(123u, mask);
	EXPECT_STREQ("portals", showCategoryName(ShowPortals));
	EXPECT_STREQ("clusters", showCategoryName(ShowClusters));
	EXPECT_EQ(std::string("exported, other, lights, collision_exterior, collision_interior, pacs, portals, clusters, cameras, bones, bone_scale, pivots, instances, particles, zones, ligo, lods"), showCategoryNames());
	EXPECT_EQ(123u, mask) << "a text with a word that is no category changes nothing";
	EXPECT_FALSE(showMaskFromText("", mask, unknown)) << "an empty text is no choice";
	EXPECT_FALSE(showMaskFromText("exported,none", mask, unknown)) << "none is the whole text or no word of it";
	for (int i = 0; i < ShowCategoryCount; ++i)
	{
		TShowCategory category = ShowCategoryCount;
		EXPECT_TRUE(showCategoryFromName(showCategoryName((TShowCategory)i), category));
		EXPECT_EQ(i, (int)category);
		EXPECT_NE(std::string(), std::string(showCategoryText((TShowCategory)i)));
		EXPECT_NE(std::string(), std::string(showCategoryToolTip((TShowCategory)i)));
	}
}

// A marker (a camera, a dummy, a target): the icon of its kind, shown by its own kind, with a line and a small square to
// each place it links to; picked at its icon and on its lines; its box takes the links with the handles alone. Each kind
// of helper is shown by one category of the view filter, and each marker kind has its icon in the picture
TEST(CUTMtledHelperOverlay, aMarkerHasItsIconAndItsLinks)
{
	const SCamera camera;
	CHelperOverlay overlay;
	SViewHelper dummy;
	dummy.ViewNode = HelperViewNodeBase + 4;
	dummy.Kind = HelperDummy;
	dummy.Position = NLMISC::CVector::Null;
	overlay.setHelpers(std::vector<SViewHelper>(1, dummy));
	overlay.setKindShown(HelperLight, true);
	overlay.setKindShown(HelperPacsBox, true);
	overlay.setKindShown(HelperCamera, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.counts().Helpers) << "a dummy is shown by its own kind";
	EXPECT_FALSE(overlay.isShown(dummy.ViewNode));
	overlay.setKindShown(HelperDummy, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Helpers);
	EXPECT_EQ(1u, overlay.counts().Icons);
	EXPECT_EQ(0u, overlay.counts().Lines) << "a marker without links is its icon";
	EXPECT_EQ(dummy.ViewNode, overlay.pick(200, 200));
	EXPECT_EQ(dummy.ViewNode, overlay.pick(200 + (int)CHelperOverlay::IconPixels / 2 - 1, 200));
	EXPECT_EQ(0u, overlay.pick(300, 200));

	// two links: a line and the four sides of a square each; the lines are picked as the icon is
	dummy.Links.push_back(NLMISC::CVector(5.f, 0.f, 0.f));
	dummy.Links.push_back(NLMISC::CVector(0.f, 0.f, 5.f));
	overlay.setHelpers(std::vector<SViewHelper>(1, dummy));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Icons);
	EXPECT_EQ(10u, overlay.counts().Lines);
	EXPECT_EQ(dummy.ViewNode, overlay.pick(260, 200)) << "on the line to the place 5 m to the right (100 pixels)";
	EXPECT_EQ(dummy.ViewNode, overlay.pick(200, 130)) << "on the line to the place 5 m up";
	EXPECT_EQ(0u, overlay.pick(260, 130));
	NLMISC::CAABBox box;
	ASSERT_TRUE(overlay.bounds(dummy.ViewNode, box, true));
	EXPECT_NEAR(5.f, box.getMax().x, 1e-4f);
	EXPECT_NEAR(5.f, box.getMax().z, 1e-4f);
	ASSERT_TRUE(overlay.bounds(dummy.ViewNode, box, false));
	EXPECT_LT(box.getMax().x, 1.f) << "without the handles the box is the marker alone";

	// something wrong (a name that names no node): a marker like any other to the counts and the pick
	dummy.Problem = true;
	overlay.setHelpers(std::vector<SViewHelper>(1, dummy));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Icons);
	EXPECT_EQ(dummy.ViewNode, overlay.pick(200, 200));

	// the one place that ties a kind of helper to its category, and a marker kind to its icon
	EXPECT_EQ(ShowLights, helperShowCategory(HelperLight));
	EXPECT_EQ(ShowPacs, helperShowCategory(HelperPacsBox));
	EXPECT_EQ(ShowPacs, helperShowCategory(HelperPacsCylinder));
	EXPECT_EQ(ShowCameras, helperShowCategory(HelperCamera));
	EXPECT_EQ(ShowCameras, helperShowCategory(HelperDummy));
	EXPECT_EQ(ShowCameras, helperShowCategory(HelperTarget));
	EXPECT_EQ(HelperIconCamera, helperMarkerIcon(HelperCamera));
	EXPECT_EQ(HelperIconDummy, helperMarkerIcon(HelperDummy));
	EXPECT_EQ(HelperIconTarget, helperMarkerIcon(HelperTarget));
	EXPECT_STREQ("cameras", showCategoryName(ShowCameras));
	// the markers of references by name: each kind its category and its icon
	EXPECT_EQ(ShowBoneScale, helperShowCategory(HelperBoneScale));
	EXPECT_EQ(ShowPivots, helperShowCategory(HelperPivot));
	EXPECT_EQ(HelperIconBoneScale, helperMarkerIcon(HelperBoneScale));
	EXPECT_EQ(HelperIconPivot, helperMarkerIcon(HelperPivot));
	EXPECT_STREQ("bone_scale", showCategoryName(ShowBoneScale));
	EXPECT_STREQ("pivots", showCategoryName(ShowPivots));
	{
		// a pivot with a line to each of two meshes is its icon and two lines with their squares, picked on a line
		SViewHelper pivot;
		pivot.ViewNode = HelperViewNodeBase + 7;
		pivot.Kind = HelperPivot;
		pivot.Links.push_back(NLMISC::CVector(3.f, 0.f, 0.f));
		pivot.Links.push_back(NLMISC::CVector(-3.f, 0.f, 0.f));
		CHelperOverlay pivots;
		pivots.setHelpers(std::vector<SViewHelper>(1, pivot));
		pivots.setKindShown(HelperDummy, true);
		pivots.build(camera.Matrix, camera.Frustum, 400, 400);
		EXPECT_EQ(0u, pivots.counts().Helpers) << "a pivot is shown by its own kind";
		pivots.setKindShown(HelperPivot, true);
		pivots.build(camera.Matrix, camera.Frustum, 400, 400);
		EXPECT_EQ(1u, pivots.counts().Icons);
		EXPECT_EQ(10u, pivots.counts().Lines);
		EXPECT_EQ(pivot.ViewNode, pivots.pick(160, 200)) << "on the line to the mesh 3 m to the left";
	}
}

// A bone: a diamond at its joint and a line to each of its children, no icon, shown by its own kind; the root has a ring
// around its diamond. A click on the diamond or on a line to a child selects the bone; its box takes the children with
// the handles alone
TEST(CUTMtledHelperOverlay, aBoneHasItsJointAndItsLines)
{
	const SCamera camera;
	CHelperOverlay overlay;
	SViewHelper bone;
	bone.ViewNode = HelperViewNodeBase + 5;
	bone.Kind = HelperBone;
	bone.Position = NLMISC::CVector::Null;
	bone.Links.push_back(NLMISC::CVector(3.f, 0.f, 0.f));
	bone.Links.push_back(NLMISC::CVector(0.f, 0.f, 3.f));
	SViewHelper root;
	root.ViewNode = HelperViewNodeBase + 6;
	root.Kind = HelperBoneRoot;
	root.Position = NLMISC::CVector(-5.f, 0.f, 0.f);
	overlay.setHelpers(std::vector<SViewHelper> { bone, root });
	overlay.setKindShown(HelperCamera, true);
	overlay.setKindShown(HelperDummy, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.counts().Helpers) << "a bone is shown by its own kind";
	overlay.setKindShown(HelperBone, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Helpers);
	EXPECT_EQ(0u, overlay.counts().Icons) << "a bone is lines";
	EXPECT_EQ(4u + 2u, overlay.counts().Lines) << "the four sides of the diamond and a line to each child";
	EXPECT_EQ(bone.ViewNode, overlay.pick(200, 200)) << "at the joint";
	EXPECT_EQ(bone.ViewNode, overlay.pick(240, 200)) << "on the line to the child 3 m to the right (60 pixels)";
	EXPECT_EQ(bone.ViewNode, overlay.pick(200, 160)) << "on the line to the child 3 m up";
	EXPECT_EQ(0u, overlay.pick(240, 160));
	EXPECT_EQ(0u, overlay.pick(100, 200)) << "the root is shown by its own kind";

	// the root: its diamond and a ring around it, here without children
	overlay.setKindShown(HelperBoneRoot, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(2u, overlay.counts().Helpers);
	EXPECT_EQ(6u + 4u + 32u, overlay.counts().Lines) << "the diamond of the root and its ring";
	EXPECT_EQ(root.ViewNode, overlay.pick(100, 200)) << "the root, 5 m to the left";
	EXPECT_EQ(root.ViewNode, overlay.pick(110, 200)) << "on its ring";
	NLMISC::CAABBox box;
	ASSERT_TRUE(overlay.bounds(bone.ViewNode, box, true));
	EXPECT_NEAR(3.f, box.getMax().x, 1e-4f);
	EXPECT_NEAR(3.f, box.getMax().z, 1e-4f);
	ASSERT_TRUE(overlay.bounds(bone.ViewNode, box, false));
	EXPECT_LT(box.getMax().x, 1.f) << "without the handles the box is the joint alone";

	EXPECT_EQ(ShowBones, helperShowCategory(HelperBone));
	EXPECT_EQ(ShowBones, helperShowCategory(HelperBoneRoot));
	EXPECT_STREQ("bones", showCategoryName(ShowBones));
}

// An instance of an instance group: the icon of its kind and a line along each axis of its node, shown by its own kind,
// picked on an axis; its box takes the axes with the handles alone. A particle system: a marker of its own kind and
// category, with the question mark where it names no file
TEST(CUTMtledHelperOverlay, anInstanceHasItsIconAndTheAxesOfItsNode)
{
	const SCamera camera;
	SViewHelper instance;
	instance.ViewNode = HelperViewNodeBase + 8;
	instance.Kind = HelperInstance;
	instance.Position = NLMISC::CVector::Null;
	instance.Axes.push_back(NLMISC::CVector(2.f, 0.f, 0.f));
	instance.Axes.push_back(NLMISC::CVector(0.f, 2.f, 0.f));
	instance.Axes.push_back(NLMISC::CVector(0.f, 0.f, 2.f));
	CHelperOverlay overlay;
	overlay.setHelpers(std::vector<SViewHelper>(1, instance));
	overlay.setKindShown(HelperDummy, true);
	overlay.setKindShown(HelperParticles, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.counts().Helpers) << "an instance is shown by its own kind";
	overlay.setKindShown(HelperInstance, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Helpers);
	EXPECT_EQ(1u, overlay.counts().Icons);
	EXPECT_EQ(3u, overlay.counts().Lines) << "a line along each axis";
	EXPECT_EQ(instance.ViewNode, overlay.pick(200, 200));
	EXPECT_EQ(instance.ViewNode, overlay.pick(236, 200)) << "on the X axis, past the icon";
	EXPECT_EQ(instance.ViewNode, overlay.pick(200, 164)) << "on the Z axis, past the icon";
	EXPECT_EQ(0u, overlay.pick(236, 164));
	NLMISC::CAABBox box;
	ASSERT_TRUE(overlay.bounds(instance.ViewNode, box, true));
	EXPECT_NEAR(2.f, box.getMax().x, 1e-4f);
	EXPECT_NEAR(2.f, box.getMax().z, 1e-4f);
	ASSERT_TRUE(overlay.bounds(instance.ViewNode, box, false));
	EXPECT_LT(box.getMax().x, 1.f) << "without the handles the box is the marker alone";
	EXPECT_EQ(ShowInstances, helperShowCategory(HelperInstance));
	EXPECT_EQ(HelperIconInstance, helperMarkerIcon(HelperInstance));
	EXPECT_STREQ("instances", showCategoryName(ShowInstances));

	// a particle system 5 m to the left: its icon alone, also with the question mark
	SViewHelper particles;
	particles.ViewNode = HelperViewNodeBase + 9;
	particles.Kind = HelperParticles;
	particles.Position = NLMISC::CVector(-5.f, 0.f, 0.f);
	overlay.setHelpers(std::vector<SViewHelper> { instance, particles });
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(2u, overlay.counts().Helpers);
	EXPECT_EQ(2u, overlay.counts().Icons);
	EXPECT_EQ(3u, overlay.counts().Lines);
	EXPECT_EQ(particles.ViewNode, overlay.pick(100, 200));
	particles.Problem = true;
	overlay.setHelpers(std::vector<SViewHelper> { instance, particles });
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(2u, overlay.counts().Icons);
	EXPECT_EQ(particles.ViewNode, overlay.pick(100, 200));
	overlay.setKindShown(HelperParticles, false);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Helpers) << "a particle system is shown by its own kind";
	EXPECT_EQ(ShowParticles, helperShowCategory(HelperParticles));
	EXPECT_EQ(HelperIconParticles, helperMarkerIcon(HelperParticles));
	EXPECT_STREQ("particles", showCategoryName(ShowParticles));
}

// The row of the levels of a multi-LOD shape: a numbered mark for each, to the right of the first at a constant step on the screen, the
// one of the level the shape draws bright; picked at its mark; shown by LOD Nodes
TEST(CUTMtledHelperOverlay, theLevelsOfAShapeAreARowOfNumberedMarks)
{
	const SCamera camera;
	CHelperOverlay overlay;
	std::vector<SViewHelper> helpers;
	for (uint level = 1; level <= 3; ++level)
	{
		SViewHelper mark;
		mark.Kind = HelperLodLevel;
		mark.ViewNode = HelperViewNodeBase + 10 + level;
		mark.Position = NLMISC::CVector::Null;
		mark.Level = level;
		mark.Group = 5;
		mark.Color = NLMISC::CRGBA(235, 235, 235);
		helpers.push_back(mark);
	}
	overlay.setHelpers(helpers);
	overlay.setKindShown(HelperLight, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.counts().Helpers) << "the marks are shown by their own kind";
	EXPECT_EQ(ShowLods, helperShowCategory(HelperLodLevel));
	EXPECT_STREQ("lods", showCategoryName(ShowLods));
	overlay.setKindShown(HelperLodLevel, true);
	std::map<quint32, uint> drawn;
	drawn[5] = 2;
	overlay.setLodShown(drawn);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(3u, overlay.counts().Helpers);
	EXPECT_EQ(3u, overlay.counts().Icons);
	EXPECT_EQ(0u, overlay.counts().Lines);
	// the first mark at the place of the shape, the others one step of the size of a mark and two pixels to the right, whatever the
	// distance (the shape at 10 m: a metre is 20 pixels)
	const int step = (int)CHelperOverlay::IconPixels + 2;
	EXPECT_EQ(HelperViewNodeBase + 11, overlay.pick(200, 200));
	EXPECT_EQ(HelperViewNodeBase + 12, overlay.pick(200 + step, 200));
	EXPECT_EQ(HelperViewNodeBase + 13, overlay.pick(200 + 2 * step, 200));
	EXPECT_EQ(0u, overlay.pick(200 + 4 * step, 200));
}

// The words of the level of detail: finest, distance, the number of a level from 2, in both directions; no other word is a level
TEST(CUTMtledHelperOverlay, theWordsOfTheLevelOfDetail)
{
	EXPECT_EQ(std::string("finest"), lodText(LodFinest));
	EXPECT_EQ(std::string("distance"), lodText(LodByDistance));
	EXPECT_EQ(std::string("2"), lodText(2));
	EXPECT_EQ(std::string("12"), lodText(12));
	for (sint32 lod : { LodFinest, LodByDistance, (sint32)2, (sint32)3, (sint32)11 })
	{
		sint32 back = 77;
		ASSERT_TRUE(lodFromText(lodText(lod), back)) << lodText(lod);
		EXPECT_EQ(lod, back);
	}
	sint32 lod = 77;
	for (const char *word : { "", "1", "0", "-1", "level2", "2 ", "a", "FINEST", "10000", "3.5" })
	{
		EXPECT_FALSE(lodFromText(word, lod)) << "'" << word << "'";
		EXPECT_EQ(77, lod) << "a word that is no level changes nothing";
	}
}

// The cells of the ligo grid of a brick: each cell's edges on the ground in the color of the helper, the edge two cells share
// once, the number of a cell on a disc at its middle (in red for a cell that stands for something missing); picked at the
// disc and on the edges; its box takes the cells; shown by Ligo Zones
TEST(CUTMtledHelperOverlay, theCellsOfTheLigoGridAreOutlinedWithTheirNumbers)
{
	const SCamera camera;
	CHelperOverlay overlay;
	SViewHelper ligo;
	ligo.ViewNode = HelperViewNodeBase + 7;
	ligo.Kind = HelperLigo;
	ligo.Color = NLMISC::CRGBA(150, 225, 150);
	// (cells of 2 m: the camera sees 20 pixels a metre at the depth of the cells' middle)
	ligo.CellSize = 2.f;
	ligo.Position = NLMISC::CVector(1.f, 1.f, 0.f);
	SViewCell first, second;
	first.X = 0;
	first.Y = 0;
	first.Number = 3;
	second.X = 1;
	second.Y = 0;
	ligo.Cells.push_back(first);
	ligo.Cells.push_back(second);
	overlay.setHelpers(std::vector<SViewHelper>(1, ligo));
	overlay.setKindShown(HelperLight, true);
	overlay.setKindShown(HelperCamera, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.counts().Helpers) << "the cells are shown by their own kind";
	EXPECT_EQ(ShowLigo, helperShowCategory(HelperLigo));
	EXPECT_STREQ("ligo", showCategoryName(ShowLigo));
	overlay.setKindShown(HelperLigo, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Helpers);
	EXPECT_EQ(7u, overlay.counts().Lines) << "the edges of two cells side by side: the one they share is drawn once";
	EXPECT_EQ(1u, overlay.counts().Icons) << "the number of the first cell; the second has none";
	// the disc of the first cell is at its middle (1, 0, 1)... in the plane of the cells, which the camera sees edge on: the middle of
	// the view
	EXPECT_EQ(ligo.ViewNode, overlay.pick(220, 200)) << "the disc";
	EXPECT_EQ(ligo.ViewNode, overlay.pick(270, 200)) << "the edge of the second cell, 3 m to the right";
	EXPECT_EQ(0u, overlay.pick(320, 200));
	EXPECT_EQ(0u, overlay.pick(250, 300));
	NLMISC::CAABBox box;
	ASSERT_TRUE(overlay.bounds(ligo.ViewNode, box, false));
	EXPECT_NEAR(0.f, box.getMin().x, 1e-4f);
	EXPECT_NEAR(4.f, box.getMax().x, 1e-4f) << "the box takes every cell";
	EXPECT_NEAR(2.f, box.getMax().y, 1e-4f);

	// a cell that stands for something missing: its number too, in red
	ligo.Cells[1].Number = 5;
	ligo.Cells[1].Problem = true;
	overlay.setHelpers(std::vector<SViewHelper>(1, ligo));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(2u, overlay.counts().Icons);
	EXPECT_EQ(ligo.ViewNode, overlay.pick(260, 200)) << "the disc of the second cell, 3 m to the right";

	// two cells apart: nothing is shared
	ligo.Cells[1].X = 3;
	overlay.setHelpers(std::vector<SViewHelper>(1, ligo));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(8u, overlay.counts().Lines);
	// an eye that hides the node
	std::set<quint32> hidden;
	hidden.insert(ligo.ViewNode);
	overlay.setHidden(hidden);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.counts().Helpers);
	EXPECT_EQ(0u, overlay.pick(220, 200));
}

// The numbers of the icon picture: a disc with each number of 0 to HelperIconNumbers - 1 in its own cell, no two the same
TEST(CUTMtledHelperOverlay, theNumberIconsAreEachTheirOwn)
{
	const uint cell = 32;
	std::vector<uint8> rgba;
	paintHelperIcons(rgba, cell);
	ASSERT_EQ((size_t)cell * HelperIconColumns * cell * 4, rgba.size());
	const auto pixels = [&](uint icon) {
		std::vector<uint8> out;
		for (uint y = 0; y < cell; ++y)
			for (uint x = 0; x < cell * 4; ++x)
				out.push_back(rgba[((size_t)y * cell * HelperIconColumns + icon * cell) * 4 + x]);
		return out;
	};
	for (uint a = 0; a < HelperIconNumbers; ++a)
	{
		for (uint b = a + 1; b < HelperIconNumbers; ++b)
			EXPECT_NE(pixels((uint)HelperIconNumber0 + a), pixels((uint)HelperIconNumber0 + b)) << "the numbers " << a << " and " << b;
	}
	EXPECT_EQ((uint)HelperIconNumber0 + HelperIconNumbers, (uint)HelperIconCount);
}

// Two helpers of one node, of different kinds: each is shown by its own kind, the node is drawn while either is, its eye
// hides both, a click on either gives the node, and its box is that of the helpers shown
TEST(CUTMtledHelperOverlay, aNodeMayHaveSeveralHelpers)
{
	const SCamera camera;
	CHelperOverlay overlay;
	const quint32 node = HelperViewNodeBase + 9;
	std::vector<SViewHelper> helpers;
	helpers.push_back(pointLight(node, NLMISC::CVector::Null));
	SViewHelper dummy;
	dummy.ViewNode = node;
	dummy.Kind = HelperDummy;
	dummy.Position = NLMISC::CVector(2.f, 0.f, 0.f);
	helpers.push_back(dummy);
	overlay.setHelpers(helpers);
	EXPECT_FALSE(overlay.isShown(node));
	NLMISC::CAABBox box;
	EXPECT_FALSE(overlay.bounds(node, box, true)) << "no kind of the node is shown";

	// the second kind alone: the node is drawn, by its dummy
	overlay.setKindShown(HelperDummy, true);
	EXPECT_TRUE(overlay.isShown(node));
	EXPECT_TRUE(overlay.isDrawn(node));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Helpers);
	EXPECT_EQ(node, overlay.pick(240, 200)) << "the dummy, 2 m to the right";
	EXPECT_EQ(0u, overlay.pick(200, 200)) << "the light of the node is not shown";
	ASSERT_TRUE(overlay.bounds(node, box, true));
	EXPECT_GT(box.getMin().x, 1.f) << "the box of the helper that is shown";

	// both
	overlay.setKindShown(HelperLight, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(2u, overlay.counts().Helpers);
	EXPECT_EQ(node, overlay.pick(200, 200));
	EXPECT_EQ(node, overlay.pick(240, 200));
	ASSERT_TRUE(overlay.bounds(node, box, true));
	EXPECT_LT(box.getMin().x, 0.f);
	EXPECT_GT(box.getMax().x, 2.f);

	// the eye of the node hides both
	std::set<quint32> hidden;
	hidden.insert(node);
	overlay.setHidden(hidden);
	EXPECT_TRUE(overlay.isShown(node));
	EXPECT_FALSE(overlay.isDrawn(node));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.counts().Helpers);
	EXPECT_EQ(0u, overlay.pick(200, 200));
}

// The picture of the icons: a row of HelperIconColumns cells, one for each icon, none of them empty, and nothing in the
// cells no icon has
TEST(CUTMtledHelperOverlay, everyIconHasItsCell)
{
	ASSERT_LE((uint)HelperIconCount, HelperIconColumns);
	EXPECT_EQ(0u, HelperIconColumns & (HelperIconColumns - 1)) << "the picture is a power of two wide";
	const uint cell = 32;
	std::vector<uint8> rgba;
	paintHelperIcons(rgba, cell);
	ASSERT_EQ((size_t)cell * HelperIconColumns * cell * 4, rgba.size());
	std::vector<uint> opaque(HelperIconColumns, 0);
	for (uint y = 0; y < cell; ++y)
		for (uint x = 0; x < cell * HelperIconColumns; ++x)
			opaque[x / cell] += rgba[((size_t)y * cell * HelperIconColumns + x) * 4 + 3] > 128 ? 1 : 0;
	for (uint icon = 0; icon < HelperIconColumns; ++icon)
	{
		if (icon < (uint)HelperIconCount)
			EXPECT_GT(opaque[icon], 60u) << "icon " << icon << " is empty";
		else
			EXPECT_EQ(0u, opaque[icon]) << "cell " << icon << " has no icon";
	}
}

// A helper is built only while its kind is shown and it is not hidden; a light has its icon, a light that could not be
// read its icon alone, and each kind of light the handles it has
TEST(CUTMtledHelperOverlay, whatIsBuiltOfALight)
{
	const SCamera camera;
	CHelperOverlay overlay;
	SViewHelper point = pointLight(HelperViewNodeBase + 1, NLMISC::CVector::Null);
	overlay.setHelpers(std::vector<SViewHelper>(1, point));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.counts().Helpers) << "no kind is shown until the filter says so";
	EXPECT_FALSE(overlay.isDrawn(point.ViewNode));
	overlay.setKindShown(HelperLight, true);
	EXPECT_TRUE(overlay.isShown(point.ViewNode));
	EXPECT_TRUE(overlay.isDrawn(point.ViewNode));
	EXPECT_FALSE(overlay.isDrawn(point.ViewNode + 1)) << "a view node that is no helper";
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Helpers);
	EXPECT_EQ(1u, overlay.counts().Icons);
	EXPECT_EQ(0u, overlay.counts().Lines) << "a point light without attenuation has no range to draw";

	// its range: a level ring at the end of the attenuation; of the selected light a ring in each plane, and one where
	// the attenuation begins
	point.AttenuationBegin = 1.f;
	point.AttenuationEnd = 3.f;
	overlay.setHelpers(std::vector<SViewHelper>(1, point));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	const uint ring = overlay.counts().Lines;
	EXPECT_GT(ring, 8u);
	std::set<quint32> selected;
	selected.insert(point.ViewNode);
	overlay.setSelected(selected);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(4 * ring, overlay.counts().Lines);
	overlay.setSelected(std::set<quint32>());

	// a light the decode could not read: its icon alone
	point.Dim = true;
	overlay.setHelpers(std::vector<SViewHelper>(1, point));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Icons);
	EXPECT_EQ(0u, overlay.counts().Lines);

	// a spot: the circle of the falloff and of the hotspot, four lines of the cone, its axis; with a target the line to it
	// and the mark at it
	SViewHelper spot = pointLight(HelperViewNodeBase + 2, NLMISC::CVector::Null);
	spot.Light = HelperLightSpot;
	spot.Direction = NLMISC::CVector(0.f, 0.f, -1.f);
	spot.AttenuationEnd = 4.f;
	spot.SpotAngleBegin = 0.3f;
	spot.SpotAngleEnd = 0.5f;
	overlay.setHelpers(std::vector<SViewHelper>(1, spot));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(2 * ring + 5, overlay.counts().Lines);
	spot.HasTarget = true;
	spot.Target = NLMISC::CVector(0.f, 0.f, -2.f);
	overlay.setHelpers(std::vector<SViewHelper>(1, spot));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(2 * ring + 5 + 5, overlay.counts().Lines) << "the cone ends at the target: what lies beyond it is drawn for the selected light alone";
	selected.clear();
	selected.insert(spot.ViewNode);
	overlay.setSelected(selected);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(3 * ring + 5 + 5, overlay.counts().Lines) << "of the selected light the end of the range, beyond the target, is a circle across the cone";
	overlay.setSelected(std::set<quint32>());

	// a directional light: an arrow with its head and four more beside it
	SViewHelper sun = pointLight(HelperViewNodeBase + 3, NLMISC::CVector::Null);
	sun.Light = HelperLightDirectional;
	overlay.setHelpers(std::vector<SViewHelper>(1, sun));
	overlay.setArrowLength(2.f);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(9u, overlay.counts().Lines);
	NLMISC::CAABBox box;
	ASSERT_TRUE(overlay.bounds(sun.ViewNode, box, false));
	EXPECT_LT(box.getHalfSize().norm(), 1.f) << "without its handles a light is a small box at its place";

	// hidden: not built
	std::set<quint32> hidden;
	hidden.insert(sun.ViewNode);
	overlay.setHidden(hidden);
	EXPECT_TRUE(overlay.isShown(sun.ViewNode));
	EXPECT_FALSE(overlay.isDrawn(sun.ViewNode));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.counts().Helpers);
}

// A PACS primitive is drawn as the collision takes it: a box turned about Z from its position up by its height, a
// cylinder of its radius
TEST(CUTMtledHelperOverlay, whatIsBuiltOfAPacsPrimitive)
{
	const SCamera camera;
	CHelperOverlay overlay;
	SViewHelper box;
	box.ViewNode = HelperViewNodeBase + 7;
	box.Kind = HelperPacsBox;
	box.Position = NLMISC::CVector(1.f, 2.f, 3.f);
	box.Length[0] = 4.f;
	box.Length[1] = 2.f;
	box.Height = 5.f;
	box.Orientation = (float)(NLMISC::Pi / 2.0);
	SViewHelper cylinder;
	cylinder.ViewNode = HelperViewNodeBase + 8;
	cylinder.Kind = HelperPacsCylinder;
	cylinder.Length[0] = 1.5f;
	cylinder.Height = 2.f;
	std::vector<SViewHelper> helpers;
	helpers.push_back(box);
	helpers.push_back(cylinder);
	overlay.setHelpers(helpers);
	overlay.setKindShown(HelperPacsBox, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Helpers) << "the cylinders are another kind";
	EXPECT_EQ(14u, overlay.counts().Lines) << "the twelve edges of a box and the cross on its floor";
	EXPECT_EQ(0u, overlay.counts().Icons);
	overlay.setKindShown(HelperPacsCylinder, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(2u, overlay.counts().Helpers);

	// the box turned a quarter: its width of 4 lies along Y, its length of 2 along X, and it stands on its position
	NLMISC::CAABBox bounds;
	ASSERT_TRUE(overlay.bounds(box.ViewNode, bounds, true));
	EXPECT_NEAR(3.f, bounds.getMin().z, 1e-4f);
	EXPECT_NEAR(8.f, bounds.getMax().z, 1e-4f);
	ASSERT_TRUE(overlay.bounds(cylinder.ViewNode, bounds, true));
	EXPECT_NEAR(-1.5f, bounds.getMin().x, 1e-4f);
	EXPECT_NEAR(1.5f, bounds.getMax().y, 1e-4f);
	EXPECT_NEAR(2.f, bounds.getMax().z, 1e-4f);
	EXPECT_FALSE(overlay.bounds(HelperViewNodeBase + 99, bounds, true));
}

// A helper is found at a pixel by its icon and by its lines; the nearest to the camera when two are there
TEST(CUTMtledHelperOverlay, aHelperIsPickedByItsIconAndItsLines)
{
	const SCamera camera;
	CHelperOverlay overlay;
	// a light at the centre of the view, a cylinder of a radius of 2 m around a point 5 m to its right
	const SViewHelper light = pointLight(HelperViewNodeBase + 1, NLMISC::CVector::Null);
	SViewHelper cylinder;
	cylinder.ViewNode = HelperViewNodeBase + 2;
	cylinder.Kind = HelperPacsCylinder;
	cylinder.Position = NLMISC::CVector(5.f, 0.f, 0.f);
	cylinder.Length[0] = 2.f;
	cylinder.Height = 1.f;
	std::vector<SViewHelper> helpers;
	helpers.push_back(light);
	helpers.push_back(cylinder);
	overlay.setHelpers(helpers);
	overlay.setKindShown(HelperLight, true);
	overlay.setKindShown(HelperPacsCylinder, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);

	float x = 0.f, y = 0.f, depth = 0.f;
	ASSERT_TRUE(overlay.project(NLMISC::CVector::Null, x, y, depth));
	EXPECT_NEAR(200.f, x, 0.01f);
	EXPECT_NEAR(200.f, y, 0.01f);
	EXPECT_NEAR(10.f, depth, 0.001f);
	ASSERT_TRUE(overlay.project(NLMISC::CVector(1.f, 0.f, 1.f), x, y, depth));
	EXPECT_NEAR(220.f, x, 0.01f) << "a metre to the right is 20 pixels at 10 m";
	EXPECT_NEAR(180.f, y, 0.01f) << "up is toward the top row";
	EXPECT_FALSE(overlay.project(NLMISC::CVector(0.f, -20.f, 0.f), x, y, depth)) << "behind the camera";

	// the icon: a square of IconPixels around the light
	EXPECT_EQ(light.ViewNode, overlay.pick(200, 200));
	EXPECT_EQ(light.ViewNode, overlay.pick(200 + (int)CHelperOverlay::IconPixels / 2 - 1, 200));
	EXPECT_EQ(0u, overlay.pick(200 + (int)CHelperOverlay::IconPixels, 200 + (int)CHelperOverlay::IconPixels));
	// the cylinder: its lines, not what is inside them (the side line nearest to the light is at x = 3)
	ASSERT_TRUE(overlay.project(NLMISC::CVector(3.f, 0.f, 0.5f), x, y, depth));
	EXPECT_EQ(cylinder.ViewNode, overlay.pick((int)x, (int)y));
	ASSERT_TRUE(overlay.project(NLMISC::CVector(5.f, 0.f, 0.5f), x, y, depth));
	EXPECT_EQ(0u, overlay.pick((int)x, (int)y - 30)) << "above the cylinder";
	// a kind that is not shown is not picked
	overlay.setKindShown(HelperLight, false);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(0u, overlay.pick(200, 200));
}

// The picture of the icons: a cell per kind of light at the start of its row, each with something drawn in it and
// nothing at its corners
TEST(CUTMtledHelperOverlay, thePictureOfTheIcons)
{
	std::vector<uint8> rgba;
	const uint cell = 32;
	paintHelperIcons(rgba, cell);
	ASSERT_EQ((size_t)cell * HelperIconColumns * cell * 4, rgba.size());
	for (uint kind = 0; kind < HelperLightCount; ++kind)
	{
		uint opaque = 0;
		for (uint y = 0; y < cell; ++y)
			for (uint x = 0; x < cell; ++x)
				opaque += rgba[((size_t)y * cell * HelperIconColumns + kind * cell + x) * 4 + 3] > 128 ? 1 : 0;
		EXPECT_GT(opaque, cell * cell / 8) << "the icon of kind " << kind << " is nearly empty";
		EXPECT_LT(opaque, cell * cell) << "the icon of kind " << kind << " fills its cell";
		EXPECT_EQ(0, (int)rgba[((size_t)kind * cell) * 4 + 3]) << "the top left corner of kind " << kind;
	}
}

// What has a size on the screen is that many device pixels larger at a display scale: the icon of a light, the mark at
// its target, and how near a pixel is to a line to pick it
TEST(CUTMtledHelperOverlay, theSizesOfTheScreenFollowTheDisplayScale)
{
	const SCamera camera;
	CHelperOverlay overlay;
	// a light at the centre of the view that looks at a target 5 m to its right, a cylinder 5 m to its left
	SViewHelper light = pointLight(HelperViewNodeBase + 1, NLMISC::CVector::Null);
	light.HasTarget = true;
	light.Target = NLMISC::CVector(5.f, 0.f, 0.f);
	SViewHelper cylinder;
	cylinder.ViewNode = HelperViewNodeBase + 2;
	cylinder.Kind = HelperPacsCylinder;
	cylinder.Position = NLMISC::CVector(-5.f, 0.f, 0.f);
	cylinder.Length[0] = 2.f;
	cylinder.Height = 1.f;
	std::vector<SViewHelper> helpers;
	helpers.push_back(light);
	helpers.push_back(cylinder);
	overlay.setHelpers(helpers);
	overlay.setKindShown(HelperLight, true);
	overlay.setKindShown(HelperPacsCylinder, true);

	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	// the icon is 24 pixels: 11 above its middle is on it, 20 is not
	EXPECT_EQ(light.ViewNode, overlay.pick(200, 189));
	EXPECT_EQ(0u, overlay.pick(200, 180));
	// the mark at the target (at 300, 200) has its corners 5 pixels from it, and a line is picked 5 pixels around it
	EXPECT_EQ(light.ViewNode, overlay.pick(308, 200));
	EXPECT_EQ(0u, overlay.pick(314, 200));
	// the foot of the cylinder is a line on row 200
	EXPECT_EQ(cylinder.ViewNode, overlay.pick(100, 204));
	EXPECT_EQ(0u, overlay.pick(100, 208));

	overlay.build(camera.Matrix, camera.Frustum, 400, 400, 2.f);
	EXPECT_EQ(light.ViewNode, overlay.pick(200, 180)) << "the icon is 48 device pixels at a display scale of 2";
	EXPECT_EQ(0u, overlay.pick(200, 170));
	EXPECT_EQ(light.ViewNode, overlay.pick(314, 200)) << "the mark and the reach of a pick are twice as large";
	EXPECT_EQ(0u, overlay.pick(324, 200));
	EXPECT_EQ(cylinder.ViewNode, overlay.pick(100, 208));
	EXPECT_EQ(0u, overlay.pick(100, 215));
	// (a scale that is none is 1)
	overlay.build(camera.Matrix, camera.Frustum, 400, 400, 0.f);
	EXPECT_EQ(0u, overlay.pick(200, 180));
}

// A light no export of the file reads is drawn dim, with its icon, and with the line to its target and the mark at it:
// the target is that of its node, whatever reads the light
TEST(CUTMtledHelperOverlay, aLightNoExportReadsKeepsItsTarget)
{
	const SCamera camera;
	CHelperOverlay overlay;
	SViewHelper light = pointLight(HelperViewNodeBase + 1, NLMISC::CVector::Null);
	light.Light = HelperLightSpot;
	light.Dim = true;
	light.AttenuationEnd = 3.f;
	light.SpotAngleEnd = 0.5f;
	overlay.setHelpers(std::vector<SViewHelper>(1, light));
	overlay.setKindShown(HelperLight, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Icons);
	EXPECT_EQ(0u, overlay.counts().Lines) << "its cone and its range are not known";
	light.HasTarget = true;
	light.Target = NLMISC::CVector(0.f, 0.f, -2.f);
	overlay.setHelpers(std::vector<SViewHelper>(1, light));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(1u, overlay.counts().Icons);
	EXPECT_EQ(5u, overlay.counts().Lines) << "the line to the target and the four lines of the mark at it";
}

// A directional light has no range: no export reads one of it. Its arrow goes to its target, else it has the length the
// view gives, whatever radii the decode of the file gives a light without attenuation
TEST(CUTMtledHelperOverlay, theArrowOfADirectionalLightIsNoRange)
{
	const SCamera camera;
	CHelperOverlay overlay;
	SViewHelper sun = pointLight(HelperViewNodeBase + 1, NLMISC::CVector::Null);
	sun.Light = HelperLightDirectional;
	sun.Direction = NLMISC::CVector(1.f, 0.f, 0.f);
	sun.AttenuationBegin = 10.f;
	sun.AttenuationEnd = 10.f;
	overlay.setHelpers(std::vector<SViewHelper>(1, sun));
	overlay.setKindShown(HelperLight, true);
	overlay.setArrowLength(2.f);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	float x = 0.f, y = 0.f, depth = 0.f;
	ASSERT_TRUE(overlay.project(NLMISC::CVector(1.5f, 0.f, 0.f), x, y, depth));
	EXPECT_EQ(sun.ViewNode, overlay.pick((int)x, (int)y)) << "the arrow, 2 m long";
	ASSERT_TRUE(overlay.project(NLMISC::CVector(6.f, 0.f, 0.f), x, y, depth));
	EXPECT_EQ(0u, overlay.pick((int)x, (int)y)) << "the arrow is as long as the radii of a light without attenuation";
	// framed with its arrow, not with a range
	NLMISC::CAABBox box;
	ASSERT_TRUE(overlay.bounds(sun.ViewNode, box, true));
	EXPECT_NEAR(2.f, box.getMax().x, 1e-4f);
	// with a target: to the target
	sun.HasTarget = true;
	sun.Target = NLMISC::CVector(8.f, 0.f, 0.f);
	overlay.setHelpers(std::vector<SViewHelper>(1, sun));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(sun.ViewNode, overlay.pick((int)x, (int)y));
}

// The cone of a spot with a target ends at the target. Of the selected spot it goes on to the end of its attenuation
// where that lies beyond the target: its four lines and its axis reach the circle there. A scene may have tens of lamps
// whose range is several times the way to their target
TEST(CUTMtledHelperOverlay, theConeOfTheSelectedSpotGoesOnToTheEndOfItsAttenuation)
{
	const SCamera camera;
	CHelperOverlay overlay;
	// 4 m up, shining down at a target 2 m below it; no light beyond 6 m
	SViewHelper spot = pointLight(HelperViewNodeBase + 1, NLMISC::CVector(0.f, 0.f, 4.f));
	spot.Light = HelperLightSpot;
	spot.Direction = NLMISC::CVector(0.f, 0.f, -1.f);
	spot.HasTarget = true;
	spot.Target = NLMISC::CVector(0.f, 0.f, 2.f);
	spot.AttenuationBegin = 3.f;
	spot.AttenuationEnd = 6.f;
	spot.SpotAngleEnd = 0.3f;
	overlay.setHelpers(std::vector<SViewHelper>(1, spot));
	overlay.setKindShown(HelperLight, true);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	// a point of the cone 4 m from the light, on its side toward -X (between the target and the end of the attenuation),
	// one of its axis 5 m from the light, one of the circle where the attenuation begins (3 m from the light, beyond the
	// target) and one of the circle where it ends
	const NLMISC::CVector onCone(-4.f * tanf(0.3f), 0.f, 0.f), onAxis(0.f, 0.f, -1.f), onBegin(0.f, 3.f * tanf(0.3f), 1.f), onEnd(0.f, 6.f * tanf(0.3f), -2.f);
	const NLMISC::CVector beyond[4] = { onCone, onAxis, onBegin, onEnd };
	const char *what[4] = { "a line of the cone", "the axis", "the circle where the attenuation begins", "the circle where the attenuation ends" };
	const uint notSelected = overlay.counts().Lines;
	for (uint i = 0; i < 4; ++i)
	{
		float x = 0.f, y = 0.f, depth = 0.f;
		ASSERT_TRUE(overlay.project(beyond[i], x, y, depth));
		EXPECT_EQ(0u, overlay.pick((int)x, (int)y)) << what[i] << " goes on beyond the target of a spot that is not selected";
	}
	// up to the target the cone is there: a point of it 1 m from the light, and the circle of the falloff at the target
	{
		float x = 0.f, y = 0.f, depth = 0.f;
		ASSERT_TRUE(overlay.project(NLMISC::CVector(-1.f * tanf(0.3f), 0.f, 3.f), x, y, depth));
		EXPECT_EQ(spot.ViewNode, overlay.pick((int)x, (int)y)) << "a line of the cone before the target";
		ASSERT_TRUE(overlay.project(NLMISC::CVector(0.f, 2.f * tanf(0.3f), 2.f), x, y, depth));
		EXPECT_EQ(spot.ViewNode, overlay.pick((int)x, (int)y)) << "the circle of the falloff at the target";
	}
	std::set<quint32> selected;
	selected.insert(spot.ViewNode);
	overlay.setSelected(selected);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	for (uint i = 0; i < 4; ++i)
	{
		float x = 0.f, y = 0.f, depth = 0.f;
		ASSERT_TRUE(overlay.project(beyond[i], x, y, depth));
		EXPECT_EQ(spot.ViewNode, overlay.pick((int)x, (int)y)) << what[i] << " of the selected spot ends at the target";
	}
	EXPECT_GT(overlay.counts().Lines, notSelected) << "the two circles of the attenuation, beyond the target";
	// a spot whose attenuation ends before its target has its circles within the cone, selected or not
	overlay.setSelected(std::set<quint32>());
	spot.AttenuationBegin = 0.5f;
	spot.AttenuationEnd = 1.5f;
	overlay.setHelpers(std::vector<SViewHelper>(1, spot));
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	const uint within = overlay.counts().Lines;
	overlay.setSelected(selected);
	overlay.build(camera.Matrix, camera.Frustum, 400, 400);
	EXPECT_EQ(within, overlay.counts().Lines);
	EXPECT_GT(within, notSelected) << "the circles where the attenuation begins and ends, before the target";
}

// The lines of a buffer are given to a driver in parts of no more than ViewLinesPerDraw lines, each from its own first
// vertex: the Direct3D driver takes fewer primitives a call than the cap of its device
TEST(CUTMtledHelperOverlay, theLinesOfABufferAreDrawnInParts)
{
	EXPECT_LT(ViewLinesPerDraw, 65535u) << "the least cap of a Direct3D device, which a draw must stay under";
	EXPECT_TRUE(viewLineDraws(0, 0).empty());
	std::vector<SLineDraw> draws = viewLineDraws(0, 10);
	ASSERT_EQ(1u, draws.size());
	EXPECT_EQ(0u, draws[0].FirstVertex);
	EXPECT_EQ(10u, draws[0].Lines);
	draws = viewLineDraws(0, ViewLinesPerDraw);
	ASSERT_EQ(1u, draws.size());
	EXPECT_EQ(ViewLinesPerDraw, draws[0].Lines);
	// from a vertex that is not the first: the second half of a buffer
	const uint lines = 2 * ViewLinesPerDraw + 5;
	draws = viewLineDraws(2 * lines, lines);
	ASSERT_EQ(3u, draws.size());
	uint total = 0;
	for (size_t i = 0; i < draws.size(); ++i)
	{
		EXPECT_LE(draws[i].Lines, ViewLinesPerDraw);
		EXPECT_EQ(2 * lines + 2 * total, draws[i].FirstVertex) << "part " << i << " starts at the vertex after the lines before it";
		total += draws[i].Lines;
	}
	EXPECT_EQ(lines, total);
	EXPECT_EQ(5u, draws[2].Lines);
	draws = viewLineDraws(0, 10, 4);
	ASSERT_EQ(3u, draws.size());
	EXPECT_EQ(16u, draws[2].FirstVertex) << "the third part starts after the eight lines of the two before it";
	EXPECT_EQ(2u, draws[2].Lines);
}
