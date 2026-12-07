/**
 * \file ut_mtled_scene.it.cpp
 * \brief The document in the view, drawn by each driver in a hidden window: live materials,
 * textures from the resolved files, texture sets, picking, and the samples of the panels.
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
#include <QDir>
#include <QFont>
#include <QImage>
#include <QListView>
#include <QSettings>
#include <QUndoStack>

#include "editor_settings.h"
#include "viewport/hidden_window.h"
#include "review_support.h"
#include "test_events.h"
#include "test_tree.h"
#include "ui/material_list_model.h"
#include "ui/materials_panel.h"
#include "memory_document.h"
#include "ui/multi_sub_panel.h"
#include "ui/sample_cache.h"
#include "viewport/preview_material.h"
#include "viewport/sample_renderer.h"
#include "viewport/scene_binding.h"
#include "viewport/test_sphere.h"
#include "viewport/viewport_core.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/path.h>
#include <nel/misc/system_info.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>

#include <gtest/gtest.h>

using namespace NLMTL;

namespace {

const uint32 s_Size = 256;

#ifdef NL_OS_WINDOWS

/// A view in a hidden window with a memory document bound to it.
class CSceneFixture
{
public:
	explicit CSceneFixture(TViewportDriver driver)
	    : m_Window(s_Size, s_Size)
	    , Document(m_Scratch.filePath("project/graphics/model.max"))
	    , Binding(&Core)
	{
		makeTestProject(m_Scratch);
		SViewportOptions options;
		Core.setOptions(options);
		if (!m_Window.isValid())
			Error = "the hidden window could not be made";
		else
			Ready = Core.init(driver, m_Window.child(), s_Size, s_Size, Error);
		Graphics = m_Scratch.filePath("project/graphics");
		QString error;
		Document.setGraphicsFolder(Graphics, QStringList() << "textures", error);
	}
	~CSceneFixture()
	{
		Binding.setDocument(nullptr);
		Core.release();
	}

	/// Draws a frame and reads it back.
	bool frame(NLMISC::CBitmap &bitmap)
	{
		if (!Core.render(false))
			return false;
		Core.readBack(bitmap);
		return bitmap.getWidth() == s_Size && bitmap.getHeight() == s_Size;
	}

	/// The pixel of a point of the scene.
	QPoint pixelOf(const NLMISC::CVector &world)
	{
		Core.updateFrustum();
		const NLMISC::CMatrix view = Core.navigation().getViewMatrix().inverted();
		const NLMISC::CVector p = Core.frustum().project(view * world);
		return QPoint((int)(p.x * (float)s_Size), (int)((1.f - p.y) * (float)s_Size));
	}

	IMaterialEditTarget *target(TMaterialId id) { return Document.materials()->editTarget(id); }
	const CScratchDir &scratch() const { return m_Scratch; }

private:
	CScratchDir m_Scratch;
	CHiddenWindow m_Window;

public:
	CViewportCore Core;
	CMemoryDocument Document;
	CSceneBinding Binding;
	QString Graphics;
	bool Ready = false;
	std::string Error;
};

#define SCENE_OR_SKIP(f)                                             \
	if (!(f).Ready)                                                  \
	{                                                                \
		if ((f).Error.find("cannot be loaded") != std::string::npos) \
			GTEST_SKIP() << (f).Error;                               \
		FAIL() << (f).Error;                                         \
	}

#endif

/// An unlit material of a colour, no texture.
CMaterialParams flatMaterial(const char *name, const CColorF &colour)
{
	CMaterialParams params = newMaterialParams(name);
	params.bUnlighted = true;
	params.cDiffuse = colour;
	params.Slots[0].Enabled = false;
	return params;
}

int countPixels(const NLMISC::CBitmap &frame, const QRect &area, const std::function<bool(const NLMISC::CRGBA &)> &test)
{
	int count = 0;
	for (int y = area.top(); y <= area.bottom(); ++y)
	{
		for (int x = area.left(); x <= area.right(); ++x)
			count += test(frame.getPixelColor(x, y)) ? 1 : 0;
	}
	return count;
}

void savePicture(const NLMISC::CBitmap &frame, const QString &name)
{
	saveReview(CSampleRenderer::toImage(frame), name);
}

/// The grid seen through a blended surface that writes no depth: under it (the surface blends over the lines),
/// not drawn over it. The lines show as their own colours around it.
void theGridIsUnderABlendedSurface(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CSceneFixture f(driver);
	SCENE_OR_SKIP(f);
	CMaterialParams glass = flatMaterial("glass", CColorF(0.9f, 0.1f, 0.1f));
	glass.bAlphaBlend = true;
	applyAlphaPreset(glass, AlphaPresetBlend);
	glass.pOpacity = 0.5f;
	const TMaterialId id = f.Document.addMaterial(glass);
	NLMISC::CMatrix matrix;
	matrix.identity();
	f.Document.addNode("glass_ball", buildSphereMesh(0.5f, 32, 16, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, id));
	f.Binding.setDocument(&f.Document);
	f.Core.frameAll();
	SViewportOptions options = f.Core.options();
	options.Grid = false;
	f.Core.setOptions(options);
	NLMISC::CBitmap plain, grid;
	ASSERT_TRUE(f.frame(plain));
	options.Grid = true;
	f.Core.setOptions(options);
	ASSERT_TRUE(f.frame(grid));
	savePicture(grid, QString("grid_under_glass_%1.png").arg(QString::fromLatin1(viewportDriverName(driver))));
	const NLMISC::CRGBA background = options.Background;
	NLMISC::CRGBA lines[3];
	CViewportCore::gridColours(background, lines[0], lines[1], lines[2]);
	int inside = 0, insideLineColour = 0, outsideLineColour = 0;
	for (uint32 y = 0; y < s_Size; ++y)
	{
		for (uint32 x = 0; x < s_Size; ++x)
		{
			const NLMISC::CRGBA a = plain.getPixelColor((sint)x, (sint)y), b = grid.getPixelColor((sint)x, (sint)y);
			if (a == b)
				continue;
			bool lineColour = false;
			for (const NLMISC::CRGBA &line : lines)
				lineColour = lineColour || (std::abs((int)b.R - line.R) <= 2 && std::abs((int)b.G - line.G) <= 2 && std::abs((int)b.B - line.B) <= 2);
			const bool inGlass = !(std::abs((int)a.R - background.R) <= 2 && std::abs((int)a.G - background.G) <= 2 && std::abs((int)a.B - background.B) <= 2);
			if (inGlass)
			{
				++inside;
				insideLineColour += lineColour ? 1 : 0;
			}
			else
			{
				outsideLineColour += lineColour ? 1 : 0;
			}
		}
	}
	EXPECT_GT(outsideLineColour, 100) << "the grid shows around the ball";
	EXPECT_GT(inside, 50) << "the grid shows through the ball";
	EXPECT_EQ(insideLineColour, 0) << "a line drawn over the blended surface instead of under it";
#else
	(void)driver;
	GTEST_SKIP() << "the hidden window of the views is made on Windows";
#endif
}

void materialChangeChangesTheImage(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CSceneFixture f(driver);
	SCENE_OR_SKIP(f);
	const TMaterialId id = f.Document.addMaterial(flatMaterial("flat", CColorF(0.5f, 0.5f, 0.5f)));
	NLMISC::CMatrix matrix;
	matrix.identity();
	f.Document.addNode("ball", buildSphereMesh(0.5f, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, id));
	f.Binding.setDocument(&f.Document);
	EXPECT_EQ(f.Binding.placesOf(id).size(), 1);
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	const NLMISC::CRGBA before = frame.getPixelColor(s_Size / 2, s_Size / 2);
	EXPECT_NEAR(before.R, 128, 12);
	EXPECT_NEAR(before.G, 128, 12);

	// an edit through the target: the view's material follows
	const int assigned = f.Binding.assignCount();
	f.target(id)->requestEdit(CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(1.f, 0.1f, 0.f)), SInteraction::single());
	EXPECT_GT(f.Binding.assignCount(), assigned);
	ASSERT_TRUE(f.frame(frame));
	const NLMISC::CRGBA after = frame.getPixelColor(s_Size / 2, s_Size / 2);
	EXPECT_GT(after.R, 230);
	EXPECT_LT(after.G, 50);
	savePicture(frame, QString("scene_colour_%1.png").arg(viewportDriverName(driver)));

	// undo brings the grey back
	f.Document.undoStack()->undo();
	ASSERT_TRUE(f.frame(frame));
	EXPECT_NEAR(frame.getPixelColor(s_Size / 2, s_Size / 2).G, 128, 12);
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

void textureChangeLoadsTheResolvedFile(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CSceneFixture f(driver);
	SCENE_OR_SKIP(f);
	// the texture, and a file of the same name elsewhere on the search paths of NeL: the view must
	// take the resolved one, never the other
	ASSERT_TRUE(writeTestTexture(f.Graphics + "/textures/checks.tga", QColor(220, 20, 20), QColor(255, 255, 255)));
	ASSERT_TRUE(writeTestTexture(f.Graphics + "/decoy/checks.tga", QColor(20, 200, 20), QColor(0, 0, 0)));
	ASSERT_TRUE(writeTestTexture(f.Graphics + "/textures/blue.tga", QColor(20, 20, 220), QColor(255, 255, 255)));
	NLMISC::CPath::addSearchPath((f.Graphics + "/decoy").toUtf8().constData(), false, false);

	CMaterialParams params = flatMaterial("textured", CColorF(1.f, 1.f, 1.f));
	params.Slots[0].Enabled = true;
	const TMaterialId id = f.Document.addMaterial(params);
	NLMISC::CMatrix matrix;
	matrix.identity();
	f.Document.addNode("ball", buildSphereMesh(0.5f, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, id));
	f.Binding.setDocument(&f.Document);

	STextureChange change;
	change.Kind = STextureChange::SetFile;
	change.Slot = 0;
	change.AbsolutePath = f.Graphics + "/textures/checks.tga";
	f.target(id)->requestTextureChange(change);
	ASSERT_EQ(f.Document.params(id)->Slots[0].Kind, TexMapBitmap);
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	savePicture(frame, QString("scene_texture_%1.png").arg(viewportDriverName(driver)));
	const QRect middle(s_Size / 2 - 40, s_Size / 2 - 40, 80, 80);
	const int red = countPixels(frame, middle, [](const NLMISC::CRGBA &c) { return c.R > 180 && c.G < 80 && c.B < 80; });
	const int white = countPixels(frame, middle, [](const NLMISC::CRGBA &c) { return c.R > 200 && c.G > 200 && c.B > 200; });
	const int green = countPixels(frame, middle, [](const NLMISC::CRGBA &c) { return c.G > 150 && c.R < 80; });
	EXPECT_GT(red, 300);
	EXPECT_GT(white, 300);
	EXPECT_EQ(green, 0) << "the file of the same name on the search paths was taken";

	// a texture that does not resolve: the placeholder checks
	f.target(id)->requestEdit(CParamKey(textureParam(0), TexFieldFile), CParamValue::fromString("R:\\graphics\\textures\\missing.tga"),
	    SInteraction::single());
	ASSERT_TRUE(f.frame(frame));
	const int magenta = countPixels(frame, middle, [](const NLMISC::CRGBA &c) {
		return std::abs((int)c.R - CPlaceholderTexture::Light.R) < 30 && c.G < 50 && std::abs((int)c.B - CPlaceholderTexture::Light.B) < 30;
	});
	EXPECT_GT(magenta, 300);
	savePicture(frame, QString("scene_placeholder_%1.png").arg(viewportDriverName(driver)));

	// a multi bitmap: the texture set chooses the file
	f.target(id)->requestEdit(CParamKey(textureParam(0), TexFieldFile), CParamValue::fromString("R:\\graphics\\textures\\checks.tga"),
	    SInteraction::single());
	change.Kind = STextureChange::SetKind;
	change.NewKind = TexMapMultiBitmap;
	f.target(id)->requestTextureChange(change);
	change.Kind = STextureChange::SetMultiFile;
	change.MultiIndex = 1;
	change.AbsolutePath = f.Graphics + "/textures/blue.tga";
	f.target(id)->requestTextureChange(change);
	ASSERT_EQ(f.Document.params(id)->Slots[0].Kind, TexMapMultiBitmap);
	ASSERT_TRUE(f.frame(frame));
	EXPECT_GT(countPixels(frame, middle, [](const NLMISC::CRGBA &c) { return c.R > 180 && c.B < 80; }), 300) << "the first set";
	f.Binding.setTextureSet(1);
	ASSERT_TRUE(f.frame(frame));
	EXPECT_GT(countPixels(frame, middle, [](const NLMISC::CRGBA &c) { return c.B > 180 && c.R < 80; }), 300) << "the second set";
	savePicture(frame, QString("scene_texture_set_%1.png").arg(viewportDriverName(driver)));
	f.Binding.setTextureSet(5);
	ASSERT_TRUE(f.frame(frame));
	EXPECT_GT(countPixels(frame, middle, [](const NLMISC::CRGBA &c) { return c.R > 180 && c.B < 80; }), 300) << "an empty set shows the first";
	NLMISC::CPath::clearMap();
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

void pickingReturnsTheMaterialUnderAPixel(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CSceneFixture f(driver);
	SCENE_OR_SKIP(f);
	const TMaterialId left = f.Document.addMaterial(flatMaterial("left", CColorF(0.8f, 0.2f, 0.2f)));
	QVector<CMaterialParams> subs;
	subs << flatMaterial("top", CColorF(0.2f, 0.8f, 0.2f)) << flatMaterial("bottom", CColorF(0.2f, 0.2f, 0.8f));
	const TMaterialId multi = f.Document.addMultiSub("right", subs);
	const QVector<TMaterialId> parts = f.Document.subMaterialIds(multi);
	NLMISC::CMatrix matrix;
	matrix.identity();
	matrix.setPos(NLMISC::CVector(-0.6f, 0.f, 0.f));
	f.Document.addNode("left_ball", buildSphereMesh(0.5f, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, left));
	matrix.setPos(NLMISC::CVector(0.6f, 0.f, 0.f));
	f.Document.addNode("right_ball", buildBandedSphereMesh(0.5f, 24, 12, std::vector<NL3D::CMaterial>(2, testObjectMaterial())), matrix,
	    std::vector<TMaterialId>(parts.begin(), parts.end()));
	f.Binding.setDocument(&f.Document);

	const QPoint leftCentre = f.pixelOf(NLMISC::CVector(-0.6f, 0.f, 0.f));
	const QPoint rightTop = f.pixelOf(NLMISC::CVector(0.6f, -0.2f, 0.3f));
	const QPoint rightBottom = f.pixelOf(NLMISC::CVector(0.6f, -0.2f, -0.3f));
	EXPECT_EQ(f.Binding.pick(leftCentre.x(), leftCentre.y()), left);
	EXPECT_EQ(f.Binding.pick(rightTop.x(), rightTop.y()), parts[0]);
	EXPECT_EQ(f.Binding.pick(rightBottom.x(), rightBottom.y()), parts[1]);
	EXPECT_EQ(f.Binding.pick(2, 2), 0u) << "the background";
	EXPECT_EQ(f.Binding.pick(-1, 10), 0u);

	// the picking pass leaves the view as it was
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	const NLMISC::CRGBA shown = frame.getPixelColor(leftCentre.x(), leftCentre.y());
	EXPECT_GT(shown.R, 150);
	EXPECT_LT(shown.G, 90);
	EXPECT_TRUE(f.Core.options().Background == frame.getPixelColor(2, 2));
	savePicture(frame, QString("scene_pick_%1.png").arg(viewportDriverName(driver)));

	// the flash of a selection lights the material up for a moment, then puts it back
	f.Binding.setHighlightEnabled(true);
	f.Binding.flash(left);
	EXPECT_TRUE(f.Binding.isFlashing());
	waitFor(CSceneBinding::FlashDuration / 2);
	f.Binding.beforeFrame();
	ASSERT_TRUE(f.frame(frame));
	const NLMISC::CRGBA flashed = frame.getPixelColor(leftCentre.x(), leftCentre.y());
	EXPECT_GT(flashed.G, shown.G + 40);
	waitFor(CSceneBinding::FlashDuration);
	f.Binding.beforeFrame();
	EXPECT_FALSE(f.Binding.isFlashing());
	ASSERT_TRUE(f.frame(frame));
	EXPECT_EQ(frame.getPixelColor(leftCentre.x(), leftCentre.y()), shown);
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

void nodesInTheView(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CSceneFixture f(driver);
	SCENE_OR_SKIP(f);
	const TMaterialId left = f.Document.addMaterial(flatMaterial("left", CColorF(0.8f, 0.2f, 0.2f)));
	QVector<CMaterialParams> subs;
	subs << flatMaterial("top", CColorF(0.2f, 0.8f, 0.2f)) << flatMaterial("bottom", CColorF(0.2f, 0.2f, 0.8f));
	const TMaterialId multi = f.Document.addMultiSub("right", subs);
	const QVector<TMaterialId> parts = f.Document.subMaterialIds(multi);
	NLMISC::CMatrix matrix;
	matrix.identity();
	matrix.setPos(NLMISC::CVector(-0.6f, 0.f, 0.f));
	const quint32 leftNode = f.Document.addNode("left_ball", buildSphereMesh(0.5f, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, left));
	matrix.setPos(NLMISC::CVector(0.6f, 0.f, 0.f));
	const quint32 rightNode = f.Document.addNode("right_ball", buildBandedSphereMesh(0.5f, 24, 12, std::vector<NL3D::CMaterial>(2, testObjectMaterial())), matrix,
	    std::vector<TMaterialId>(parts.begin(), parts.end()));
	f.Binding.setDocument(&f.Document);

	// a pick gives the node, the material index of the face and its material
	const QPoint leftCentre = f.pixelOf(NLMISC::CVector(-0.6f, 0.f, 0.f));
	const QPoint rightBottom = f.pixelOf(NLMISC::CVector(0.6f, -0.2f, -0.3f));
	quint32 node = 0;
	uint index = 9;
	TMaterialId material = 0;
	ASSERT_TRUE(f.Binding.pickPlace(leftCentre.x(), leftCentre.y(), node, index, material));
	EXPECT_EQ(leftNode, node);
	EXPECT_EQ(0u, index);
	EXPECT_EQ(left, material);
	ASSERT_TRUE(f.Binding.pickPlace(rightBottom.x(), rightBottom.y(), node, index, material));
	EXPECT_EQ(rightNode, node);
	EXPECT_EQ(1u, index) << "the face of the second sub-material";
	EXPECT_EQ(parts[1], material);
	EXPECT_FALSE(f.Binding.pickPlace(2, 2, node, index, material)) << "the background";

	// a hidden node is not drawn and not picked; shown again it is as it was
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	const NLMISC::CRGBA shown = frame.getPixelColor(leftCentre.x(), leftCentre.y());
	f.Binding.setNodeVisible(leftNode, false);
	EXPECT_FALSE(f.Binding.isNodeVisible(leftNode));
	ASSERT_TRUE(f.frame(frame));
	EXPECT_EQ(f.Core.options().Background, frame.getPixelColor(leftCentre.x(), leftCentre.y()));
	savePicture(frame, QString("scene_hidden_node_%1.png").arg(viewportDriverName(driver)));
	EXPECT_FALSE(f.Binding.pickPlace(leftCentre.x(), leftCentre.y(), node, index, material));
	ASSERT_TRUE(f.frame(frame));
	EXPECT_EQ(f.Core.options().Background, frame.getPixelColor(leftCentre.x(), leftCentre.y())) << "the picking pass keeps it hidden";
	f.Binding.setNodeVisible(leftNode, true);
	ASSERT_TRUE(f.frame(frame));
	EXPECT_EQ(shown, frame.getPixelColor(leftCentre.x(), leftCentre.y()));

	// the flash of a selection of nodes: every material of the right ball, the left one as it is
	const QPoint rightTop = f.pixelOf(NLMISC::CVector(0.6f, -0.2f, 0.3f));
	const NLMISC::CRGBA top = frame.getPixelColor(rightTop.x(), rightTop.y());
	const NLMISC::CRGBA bottom = frame.getPixelColor(rightBottom.x(), rightBottom.y());
	f.Binding.setHighlightEnabled(true);
	f.Binding.flashNodes(QVector<quint32>() << rightNode);
	EXPECT_TRUE(f.Binding.isFlashingNodes());
	waitFor(CSceneBinding::FlashDuration / 2);
	f.Binding.beforeFrame();
	ASSERT_TRUE(f.frame(frame));
	EXPECT_GT(frame.getPixelColor(rightTop.x(), rightTop.y()).R, top.R + 40);
	EXPECT_GT(frame.getPixelColor(rightBottom.x(), rightBottom.y()).R, bottom.R + 40);
	EXPECT_EQ(shown, frame.getPixelColor(leftCentre.x(), leftCentre.y()));
	savePicture(frame, QString("scene_flash_nodes_%1.png").arg(viewportDriverName(driver)));
	waitFor(CSceneBinding::FlashDuration);
	f.Binding.beforeFrame();
	EXPECT_FALSE(f.Binding.isFlashingNodes());
	ASSERT_TRUE(f.frame(frame));
	EXPECT_EQ(top, frame.getPixelColor(rightTop.x(), rightTop.y()));
	EXPECT_EQ(bottom, frame.getPixelColor(rightBottom.x(), rightBottom.y()));

	// the grid at z = 0: its lines differ from the background where no ball covers them, the picking
	// ignores it, and off the view is as it was
	float step, half;
	NLMISC::CVector centre;
	uint lines;
	f.Core.gridLayout(step, centre, half, lines);
	EXPECT_GT(step, 0.f);
	EXPECT_GE(lines, 3u);
	NLMISC::CBitmap before;
	ASSERT_TRUE(f.frame(before));
	SViewportOptions options = f.Core.options();
	options.Grid = true;
	f.Core.setOptions(options);
	ASSERT_TRUE(f.frame(frame));
	savePicture(frame, QString("scene_grid_%1.png").arg(viewportDriverName(driver)));
	// points on grid lines, in front of the balls (toward the camera) and beside them, where the lines have not
	// faded much into the background
	int differing = 0, probed = 0;
	for (int k = -(int)(lines / 2); k <= (int)(lines / 2); ++k)
	{
		for (float t = -half; t <= half; t += step * 0.5f)
		{
			const NLMISC::CVector world(centre.x + (float)k * step, centre.y + t, 0.f);
			if (f.Core.gridFade((world - centre).norm()) > 0.5f)
				continue;
			const QPoint p = f.pixelOf(world);
			if (p.x() < 2 || p.y() < 2 || p.x() >= (int)s_Size - 2 || p.y() >= (int)s_Size - 2)
				continue;
			// not where a ball is drawn
			if (!(before.getPixelColor(p.x(), p.y()) == f.Core.options().Background))
				continue;
			++probed;
			bool near = false;
			for (int dy = -1; dy <= 1 && !near; ++dy)
				for (int dx = -1; dx <= 1 && !near; ++dx)
					near = !(frame.getPixelColor(p.x() + dx, p.y() + dy) == f.Core.options().Background);
			differing += near ? 1 : 0;
		}
	}
	EXPECT_GT(probed, 10);
	EXPECT_GT(differing, probed * 9 / 10) << "the pixels on the grid lines show them";
	EXPECT_FALSE(f.Binding.pickPlace(2, 2, node, index, material)) << "the grid is not picked";
	ASSERT_TRUE(f.Binding.pickPlace(leftCentre.x(), leftCentre.y(), node, index, material));
	EXPECT_EQ(leftNode, node);
	options.Grid = false;
	f.Core.setOptions(options);
	ASSERT_TRUE(f.frame(frame));
	uint same = 0;
	for (uint y = 0; y < s_Size; ++y)
		for (uint x = 0; x < s_Size; ++x)
			same += frame.getPixelColor(x, y) == before.getPixelColor(x, y) ? 1 : 0;
	EXPECT_EQ(s_Size * s_Size, same) << "without the grid the view is as it was";
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// A shape whose LOD distance is shorter than the distance of the camera is drawn all the same: the scene
/// would skip it (the LOD distance of its node, the last level of a multi LOD mesh), the view shows the whole
/// scene
void farShapesAreDrawn(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CSceneFixture f(driver);
	SCENE_OR_SKIP(f);
	const TMaterialId id = f.Document.addMaterial(flatMaterial("flat", CColorF(1.f, 0.1f, 0.f)));
	NL3D::CMesh *mesh = buildSphereMesh(0.5f, 24, 12, testObjectMaterial());
	mesh->setDistMax(0.25f);
	NLMISC::CMatrix matrix;
	matrix.identity();
	f.Document.addNode("far_ball", mesh, matrix, std::vector<TMaterialId>(1, id));
	f.Binding.setDocument(&f.Document);
	f.Core.frameAll();
	ASSERT_GT((f.Core.navigation().getViewMatrix().getPos() - matrix.getPos()).norm(), 0.25f) << "the camera is beyond the LOD distance";
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	savePicture(frame, QString("scene_far_shape_%1.png").arg(viewportDriverName(driver)));
	const NLMISC::CRGBA centre = frame.getPixelColor(s_Size / 2, s_Size / 2);
	EXPECT_GT(centre.R, 230) << "the ball beyond its LOD distance is not drawn";
	EXPECT_LT(centre.G, 50);
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// A mesh without a vertex (what an open spline converts to) beside a ball: the view draws the ball frame after
/// frame, and its memory stays where it was (the scene once drew such a mesh by a matrix block it does not have,
/// and the release of the scene after that failure grew without bound)
void emptyShapesAreDrawn(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CSceneFixture f(driver);
	SCENE_OR_SKIP(f);
	const TMaterialId id = f.Document.addMaterial(flatMaterial("flat", CColorF(1.f, 0.1f, 0.f)));
	NLMISC::CMatrix matrix;
	matrix.identity();
	f.Document.addNode("ball", buildSphereMesh(0.5f, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, id));
	// a ball built again without geometry: the flags of its first build must not survive the empty one (the view then
	// drew it by a matrix block it no longer has), which makes the test independent of what the heap holds
	NL3D::CMeshBase::CMeshBaseBuild noMaterials;
	NL3D::CMesh::CMeshBuild noGeometry;
	NL3D::CMesh *empty = buildSphereMesh(0.2f, 8, 4, testObjectMaterial());
	ASSERT_TRUE(empty->getMeshGeom().supportMeshBlockRendering()) << "the precondition: the ball takes the mesh block rendering";
	empty->build(noMaterials, noGeometry);
	ASSERT_EQ(0u, empty->getMeshGeom().getNbMatrixBlock());
	NLMISC::CMatrix beside;
	beside.identity();
	beside.setPos(NLMISC::CVector(0.3f, -0.4f, 0.2f));
	f.Document.addNode("open_spline", empty, beside, std::vector<TMaterialId>());
	f.Binding.setDocument(&f.Document);
	f.Core.frameAll();
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	const uint64 before = NLMISC::CSystemInfo::virtualMemory();
	for (uint i = 0; i < 30; ++i)
		ASSERT_TRUE(f.frame(frame));
	const uint64 after = NLMISC::CSystemInfo::virtualMemory();
	EXPECT_LT(after, before + 64 * 1024 * 1024) << "the memory grows while the view draws a mesh without a vertex: " << (after - before) / (1024 * 1024) << " MiB";
	savePicture(frame, QString("scene_empty_shape_%1.png").arg(viewportDriverName(driver)));
	const NLMISC::CRGBA centre = frame.getPixelColor(s_Size / 2, s_Size / 2);
	EXPECT_GT(centre.R, 230) << "the ball beside the empty mesh is not drawn";
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

} // namespace

TEST(CUTMtledScene, farShapesAreDrawnOpenGl)
{
	farShapesAreDrawn(ViewportOpenGl);
}

TEST(CUTMtledScene, farShapesAreDrawnOpenGl3)
{
	farShapesAreDrawn(ViewportOpenGl3);
}

TEST(CUTMtledScene, farShapesAreDrawnDirect3d)
{
	farShapesAreDrawn(ViewportDirect3d);
}

TEST(CUTMtledScene, emptyShapesAreDrawnOpenGl)
{
	emptyShapesAreDrawn(ViewportOpenGl);
}

TEST(CUTMtledScene, emptyShapesAreDrawnOpenGl3)
{
	emptyShapesAreDrawn(ViewportOpenGl3);
}

TEST(CUTMtledScene, emptyShapesAreDrawnDirect3d)
{
	emptyShapesAreDrawn(ViewportDirect3d);
}

TEST(CUTMtledScene, materialChangeChangesTheImageOpenGl)
{
	materialChangeChangesTheImage(ViewportOpenGl);
}

TEST(CUTMtledScene, materialChangeChangesTheImageOpenGl3)
{
	materialChangeChangesTheImage(ViewportOpenGl3);
}

TEST(CUTMtledScene, materialChangeChangesTheImageDirect3d)
{
	materialChangeChangesTheImage(ViewportDirect3d);
}

TEST(CUTMtledScene, theGridIsUnderABlendedSurfaceOpenGl)
{
	theGridIsUnderABlendedSurface(ViewportOpenGl);
}

TEST(CUTMtledScene, theGridIsUnderABlendedSurfaceOpenGl3)
{
	theGridIsUnderABlendedSurface(ViewportOpenGl3);
}

TEST(CUTMtledScene, theGridIsUnderABlendedSurfaceDirect3d)
{
	theGridIsUnderABlendedSurface(ViewportDirect3d);
}

TEST(CUTMtledScene, textureChangeLoadsTheResolvedFileOpenGl)
{
	textureChangeLoadsTheResolvedFile(ViewportOpenGl);
}

TEST(CUTMtledScene, textureChangeLoadsTheResolvedFileOpenGl3)
{
	textureChangeLoadsTheResolvedFile(ViewportOpenGl3);
}

TEST(CUTMtledScene, textureChangeLoadsTheResolvedFileDirect3d)
{
	textureChangeLoadsTheResolvedFile(ViewportDirect3d);
}

TEST(CUTMtledScene, pickingOpenGl)
{
	pickingReturnsTheMaterialUnderAPixel(ViewportOpenGl);
}

TEST(CUTMtledScene, pickingOpenGl3)
{
	pickingReturnsTheMaterialUnderAPixel(ViewportOpenGl3);
}

TEST(CUTMtledScene, pickingDirect3d)
{
	pickingReturnsTheMaterialUnderAPixel(ViewportDirect3d);
}

/// The two presets of the view filter, the exported shapes alone and everything: the geometry the export writes no
/// shape of is drawn, picked, outlined and framed only when the view shows its category; nothing is built again and
/// the camera stays
void showExportedOrEverything(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CSceneFixture f(driver);
	SCENE_OR_SKIP(f);
	const TMaterialId red = f.Document.addMaterial(flatMaterial("exported", CColorF(0.8f, 0.2f, 0.2f)));
	const TMaterialId green = f.Document.addMaterial(flatMaterial("flagged_off", CColorF(0.2f, 0.8f, 0.2f)));
	const TMaterialId blue = f.Document.addMaterial(flatMaterial("collision", CColorF(0.2f, 0.2f, 0.8f)));
	NLMISC::CMatrix matrix;
	matrix.identity();
	matrix.setPos(NLMISC::CVector(-0.6f, 0.f, 0.f));
	const quint32 exported = f.Document.addNode("exported", buildSphereMesh(0.5f, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, red));
	matrix.setPos(NLMISC::CVector(0.6f, 0.f, 0.f));
	const quint32 flaggedOff = f.Document.addNode("flagged_off", buildSphereMesh(0.5f, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, green));
	f.Document.setNodeRole(flaggedOff, NLMTLDOC::ShapeNotExported);
	// far above, so that framing it changes the box of the scene
	matrix.setPos(NLMISC::CVector(0.f, 0.f, 40.f));
	const quint32 collision = f.Document.addNode("collision", buildSphereMesh(0.5f, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, blue));
	f.Document.setNodeRole(collision, NLMTLDOC::ShapeCollision);
	f.Binding.setDocument(&f.Document);

	// Exported, the default: the exported node alone
	EXPECT_EQ(ShowExportedOnly, f.Binding.shown());
	EXPECT_TRUE(f.Binding.isNodeDrawn(exported));
	EXPECT_FALSE(f.Binding.isNodeDrawn(flaggedOff));
	EXPECT_FALSE(f.Binding.isNodeInShow(flaggedOff));
	EXPECT_TRUE(f.Binding.isNodeVisible(flaggedOff)) << "the eye of the Scene panel is not what leaves it out";
	EXPECT_FALSE(f.Binding.isNodeDrawn(collision));
	const QPoint left = f.pixelOf(NLMISC::CVector(-0.6f, 0.f, 0.f));
	const QPoint right = f.pixelOf(NLMISC::CVector(0.6f, 0.f, 0.f));
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	EXPECT_NE(f.Core.options().Background, frame.getPixelColor(left.x(), left.y()));
	EXPECT_EQ(f.Core.options().Background, frame.getPixelColor(right.x(), right.y()));
	quint32 node = 0;
	uint index = 0;
	TMaterialId material = 0;
	EXPECT_FALSE(f.Binding.pickPlace(right.x(), right.y(), node, index, material)) << "what is not shown is not picked";
	// the first view is on the exported node alone: the nodes left out did not widen it
	NLMISC::CAABBox box;
	ASSERT_TRUE(f.Core.sceneBounds(box));
	EXPECT_NEAR(-0.6f, box.getCenter().x, 0.01f);
	EXPECT_NEAR(0.5f, box.getHalfSize().z, 0.01f);
	EXPECT_FALSE(f.Binding.boundsOfNodes(QVector<quint32>() << flaggedOff, box));
	const NLMISC::CMatrix camera = f.Core.navigation().getViewMatrix();
	// the nodes of the lightmap preview are the exported ones
	EXPECT_EQ(1u, f.Binding.shownNodes().size());

	// Everything: the node the export leaves out too, at the next frame of the view, with the instances the view
	// has and without moving the camera
	const uint32 instance = f.Binding.instanceOfNode(flaggedOff);
	EXPECT_NE(0u, instance);
	int changes = 0;
	QObject::connect(&f.Binding, &CSceneBinding::shownNodesChanged, [&changes]() { ++changes; });
	SViewportOptions options = f.Core.options();
	options.Shown = ShowEverything;
	f.Core.setOptions(options);
	f.Binding.beforeFrame();
	EXPECT_EQ(1, changes);
	EXPECT_EQ(ShowEverything, f.Binding.shown());
	EXPECT_TRUE(f.Binding.isNodeDrawn(flaggedOff));
	EXPECT_TRUE(f.Binding.isNodeDrawn(collision));
	EXPECT_EQ(instance, f.Binding.instanceOfNode(flaggedOff)) << "the node was made again";
	EXPECT_TRUE(camera.getPos() == f.Core.navigation().getViewMatrix().getPos());
	ASSERT_TRUE(f.frame(frame));
	EXPECT_NE(f.Core.options().Background, frame.getPixelColor(left.x(), left.y()));
	EXPECT_NE(f.Core.options().Background, frame.getPixelColor(right.x(), right.y()));
	savePicture(frame, QString("scene_show_everything_%1.png").arg(viewportDriverName(driver)));
	ASSERT_TRUE(f.Binding.pickPlace(right.x(), right.y(), node, index, material));
	EXPECT_EQ(flaggedOff, node);
	EXPECT_EQ(green, material);
	ASSERT_TRUE(f.Core.sceneBounds(box));
	EXPECT_NEAR(0.f, box.getCenter().x, 0.01f) << "Frame All frames what is shown";
	EXPECT_NEAR(20.5f, box.getHalfSize().z, 0.01f);
	EXPECT_TRUE(f.Binding.boundsOfNodes(QVector<quint32>() << flaggedOff, box));
	// hidden by its eye, a node is in the show, not drawn and not framed
	f.Binding.setNodeVisible(collision, false);
	EXPECT_TRUE(f.Binding.isNodeInShow(collision));
	EXPECT_FALSE(f.Binding.isNodeDrawn(collision));
	ASSERT_TRUE(f.Core.sceneBounds(box));
	EXPECT_NEAR(0.5f, box.getHalfSize().z, 0.01f);
	f.Binding.setNodeVisible(collision, true);

	// and back
	options.Shown = ShowExportedOnly;
	f.Core.setOptions(options);
	f.Binding.applyShown();
	EXPECT_EQ(2, changes);
	EXPECT_FALSE(f.Binding.isNodeDrawn(flaggedOff));
	ASSERT_TRUE(f.frame(frame));
	EXPECT_EQ(f.Core.options().Background, frame.getPixelColor(right.x(), right.y()));
	f.Binding.applyShown();
	EXPECT_EQ(2, changes) << "nothing changed";
#else
	Q_UNUSED(driver);
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

TEST(CUTMtledScene, showExportedOrEverythingOpenGl)
{
	showExportedOrEverything(ViewportOpenGl);
}

TEST(CUTMtledScene, showExportedOrEverythingOpenGl3)
{
	showExportedOrEverything(ViewportOpenGl3);
}

TEST(CUTMtledScene, showExportedOrEverythingDirect3d)
{
	showExportedOrEverything(ViewportDirect3d);
}

TEST(CUTMtledScene, nodesInTheViewOpenGl)
{
	nodesInTheView(ViewportOpenGl);
}

TEST(CUTMtledScene, nodesInTheViewOpenGl3)
{
	nodesInTheView(ViewportOpenGl3);
}

TEST(CUTMtledScene, nodesInTheViewDirect3d)
{
	nodesInTheView(ViewportDirect3d);
}

TEST(CUTMtledScene, previewTexturesWithoutADriver)
{
	// the placeholder is a picture of its own; an exact file that cannot be read becomes it
	NLMISC::CBitmap bitmap;
	CPlaceholderTexture::makePicture(bitmap);
	EXPECT_EQ(bitmap.getWidth(), 16u);
	EXPECT_TRUE(bitmap.getPixelColor(0, 0) == CPlaceholderTexture::Light);
	std::string error;
	EXPECT_FALSE(CPreviewTextureFile::loadFile(bitmap, "Z:/nowhere/missing.tga", error));
	EXPECT_NE(error.find("missing.tga"), std::string::npos);

	// the build of a parameter set: the textures read the resolver's files, a miss the placeholder
	class CResolver : public IPreviewTextureResolver
	{
	public:
		bool resolvePreviewTexture(const std::string &authored, std::string &path, std::string &message) const override
		{
			if (authored == "known.tga")
			{
				path = "C:/somewhere/known.tga";
				return true;
			}
			message = "not found: " + authored;
			return false;
		}
	} resolver;
	CMaterialParams params = newMaterialParams("two");
	params.Slots[0].Kind = TexMapBitmap;
	params.Slots[0].File = "known.tga";
	params.Slots[1].Enabled = true;
	params.Slots[1].Kind = TexMapBitmap;
	params.Slots[1].File = "unknown.tga";
	NL3D::CMaterial material;
	std::vector<std::string> errors, problems;
	ASSERT_TRUE(buildPreviewMaterial(params, resolver, material, nullptr, errors, &problems));
	CPreviewTextureFile *first = dynamic_cast<CPreviewTextureFile *>(material.getTexture(0));
	ASSERT_TRUE(first);
	EXPECT_EQ(first->path(), std::string("C:/somewhere/known.tga"));
	EXPECT_TRUE(dynamic_cast<CPlaceholderTexture *>(material.getTexture(1)));
	ASSERT_EQ(problems.size(), 1u);
	EXPECT_NE(problems[0].find("unknown.tga"), std::string::npos);

	// values NeL would stop on are refused with the reason
	params.iShaderType = 42;
	NL3D::CMaterial refused;
	errors.clear();
	EXPECT_FALSE(buildPreviewMaterial(params, resolver, refused, nullptr, errors, nullptr));
	EXPECT_FALSE(errors.empty());
}

TEST(CUTMtledScene, panelsWithDrawnSamples)
{
#ifdef NL_OS_WINDOWS
	CSceneFixture f(ViewportOpenGl);
	SCENE_OR_SKIP(f);
	CScratchDir scratch;
	std::unique_ptr<CMemoryDocument> document(createReviewDocument(scratch, "stuff/house.max"));
	CSampleRenderer renderer;
	renderer.setDriver(f.Core.driver(), ViewportOpenGl);
	CSampleCache cache;
	cache.setRenderer([&](TMaterialId id, int size, QImage &image, QString &error) {
		NL3D::CMaterial material;
		if (!document->materials()->previewMaterial(id, material, error))
			return false;
		image = renderer.renderImage(material, size, error);
		return !image.isNull();
	});

	for (int percent : { 100, 125 })
	{
		const double scale = percent / 100.0;
		QFont font = QApplication::font();
		font.setPointSizeF(font.pointSizeF() * scale);

		QSettings store(scratch.filePath(QString("panel_%1.ini").arg(percent)), QSettings::IniFormat);
		CEditorSettings settings(&store);
		CMaterialsPanel grid(&settings);
		grid.setFont(font);
		grid.setSamples(&cache);
		grid.setSampleSize(qRound(64 * scale));
		grid.setList(document->materials());
		grid.resize(qRound(300 * scale), qRound(250 * scale));
		grid.show();
		processEvents();
		grid.selectMaterial(document->findMaterial("building"));
		processEvents();
		cache.flush();
		processEvents();
		const QImage gridImage = grid.grab().toImage();
		saveReview(gridImage, QString("materials_grid_%1.png").arg(percent));
		// drawn samples, not placeholders
		EXPECT_FALSE(cache.hasPending());
		EXPECT_TRUE(cache.error(document->findMaterial("stone_wall")).isEmpty()) << cache.error(document->findMaterial("stone_wall")).toStdString();

		CMultiSubPanel multi(&cache);
		multi.setFont(font);
		multi.setMaterial(document->materials(), document->findMaterial("building"));
		multi.setSelectedSlot(1);
		multi.resize(qRound(480 * scale), qRound(170 * scale));
		multi.show();
		processEvents();
		cache.flush();
		processEvents();
		saveReview(multi.grab().toImage(), QString("multi_sub_panel_%1.png").arg(percent));
		EXPECT_EQ(multi.rowCount(), 3);
	}

	// the demo model in the view
	f.Binding.setDocument(document.get());
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	savePicture(frame, "scene_demo_opengl.png");
	f.Binding.setDocument(nullptr);
#else
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}
