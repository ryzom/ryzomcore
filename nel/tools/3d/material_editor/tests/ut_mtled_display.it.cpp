/**
 * \file ut_mtled_display.it.cpp
 * \brief The display switches of the view and the selection outline: the checker and the textures it replaces, the options,
 * the settings and the window's entries, and the frames of the three drivers (the outline around the selected nodes, the
 * wireframe, the checker at the size of the textures, the textures off, picking and the samples in every mode).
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

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QToolButton>
#include <QUndoStack>

#include "doc/document.h"
#include "doc/particle_system.h"
#include "doc/scene_node.h"
#include "editor_settings.h"
#include "integration_support.h"
#include "memory_document.h"
#include "review_support.h"
#include "test_tree.h"
#include "ui/lighting_controller.h"
#include "ui/lighting_panel.h"
#include "ui/main_window.h"
#include "widgets/tabbed_panel.h"
#include "ui/material_panel.h"
#include "ui/notice_bar.h"
#include "ui/material_rollouts.h"
#include "ui/messages_panel.h"
#include "ui/note_list.h"
#include "ui/scene_panel.h"
#include "ui/scene_tree_model.h"
#include "ui/session_controller.h"
#include "viewport/display_modes.h"
#include "viewport/hidden_window.h"
#include "viewport/panoply_view.h"
#include "viewport/preview_material.h"
#include "viewport/sample_renderer.h"
#include "viewport/scene_binding.h"
#include "viewport/test_sphere.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"
#include "widgets/map_button.h"
#include "widgets/rollout.h"
#include "widgets/rollout_layout.h"
#include "widgets/spinner.h"

#include "../../pipeline_max/builtin/nel_mtl.h"

#include <nel/misc/aabbox.h>
#include <nel/misc/bitmap.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base_instance.h>
#include <nel/3d/particle_system_model.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_mem.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <iostream>

#include <gtest/gtest.h>

using namespace NLMTL;

namespace {

const uint32 s_Size = 256;

bool near(const NLMISC::CRGBA &a, const NLMISC::CRGBA &b, int tolerance)
{
	return std::abs((int)a.R - b.R) <= tolerance && std::abs((int)a.G - b.G) <= tolerance && std::abs((int)a.B - b.B) <= tolerance;
}

bool samePixels(const NLMISC::CBitmap &a, const NLMISC::CBitmap &b)
{
	return a.getWidth() == b.getWidth() && a.getHeight() == b.getHeight() && a.getPixels().size() == b.getPixels().size()
	    && std::memcmp(&a.getPixels()[0], &b.getPixels()[0], a.getPixels().size()) == 0;
}

int luminance(const NLMISC::CRGBA &c)
{
	return (299 * c.R + 587 * c.G + 114 * c.B) / 1000;
}

/// A picture file of a size (PNG), one colour.
bool writePicture(const QString &path, int width, int height, const QColor &colour, bool transparentRight = false)
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QImage image(width, height, QImage::Format_ARGB32);
	image.fill(colour);
	if (transparentRight)
	{
		for (int y = 0; y < height; ++y)
			for (int x = width / 2; x < width; ++x)
				image.setPixelColor(x, y, QColor(colour.red(), colour.green(), colour.blue(), 0));
	}
	return image.save(path, "PNG");
}

/// A quad of one metre in the plane y = 0, facing -Y, mapped 0 to 1 (u to the right, v down).
NL3D::CMesh *buildQuadMesh()
{
	NL3D::CMesh::CMeshBuild build;
	build.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag;
	for (uint stage = 0; stage < NL3D::CVertexBuffer::MaxStage; ++stage)
	{
		build.NumCoords[stage] = 2;
		build.UVRouting[stage] = (uint8)stage;
	}
	build.Vertices.push_back(NLMISC::CVector(-0.5f, 0.f, 0.5f));
	build.Vertices.push_back(NLMISC::CVector(0.5f, 0.f, 0.5f));
	build.Vertices.push_back(NLMISC::CVector(0.5f, 0.f, -0.5f));
	build.Vertices.push_back(NLMISC::CVector(-0.5f, 0.f, -0.5f));
	const float uvs[4][2] = { { 0.f, 0.f }, { 1.f, 0.f }, { 1.f, 1.f }, { 0.f, 1.f } };
	const int triangles[2][3] = { { 0, 2, 1 }, { 0, 3, 2 } };
	build.Faces.resize(2);
	for (int t = 0; t < 2; ++t)
	{
		NL3D::CMesh::CFace &face = build.Faces[t];
		face.MaterialId = 0;
		face.SmoothGroup = 1;
		for (int k = 0; k < 3; ++k)
		{
			const int v = triangles[t][k];
			face.Corner[k].Vertex = v;
			face.Corner[k].Normal = NLMISC::CVector(0.f, -1.f, 0.f);
			face.Corner[k].Uvws[0] = NLMISC::CUVW(uvs[v][0], uvs[v][1], 0.f);
		}
	}
	NL3D::CMeshBase::CMeshBaseBuild base;
	base.Materials.push_back(testObjectMaterial());
	NL3D::CMesh *mesh = new NL3D::CMesh();
	mesh->build(base, build);
	return mesh;
}

/// An unlit material of a colour, no texture.
CMaterialParams flatParams(const char *name, const CColorF &colour)
{
	CMaterialParams params = newMaterialParams(name);
	params.bUnlighted = true;
	params.cDiffuse = colour;
	params.Slots[0].Enabled = false;
	return params;
}

/// An unlit white material of a texture of the graphics folder.
CMaterialParams texturedParams(const char *name, const char *file)
{
	CMaterialParams params = flatParams(name, CColorF(1.f, 1.f, 1.f));
	params.Slots[0].Enabled = true;
	params.Slots[0].Kind = TexMapBitmap;
	params.Slots[0].File = file;
	return params;
}

#ifdef NL_OS_WINDOWS

/// A view in a hidden window with a memory document bound to it.
class CDisplayFixture
{
public:
	explicit CDisplayFixture(TViewportDriver driver, uint32 size = s_Size)
	    : m_Window(size, size)
	    , Document(m_Scratch.filePath("project/graphics/model.max"))
	    , Binding(&Core)
	{
		makeTestProject(m_Scratch);
		SViewportOptions options;
		Core.setOptions(options);
		if (!m_Window.isValid())
			Error = "the hidden window could not be made";
		else
			Ready = Core.init(driver, m_Window.child(), size, size, Error);
		Size = size;
		Graphics = m_Scratch.filePath("project/graphics");
		QString error;
		Document.setGraphicsFolder(Graphics, QStringList() << "textures", error);
		Driver = driver;
	}
	~CDisplayFixture()
	{
		Binding.setDocument(nullptr);
		Core.release();
	}

	/// The texture folder of the project again, once the test has written its pictures into it.
	void texturesWritten()
	{
		QString error;
		Document.setGraphicsFolder(Graphics, QStringList() << "textures", error);
	}

	void setOptions(const std::function<void(SViewportOptions &)> &change)
	{
		SViewportOptions options = Core.options();
		change(options);
		Core.setOptions(options);
		Binding.beforeFrame();
	}

	/// Draws a frame (after the binding's work of a frame) and reads it back.
	bool frame(NLMISC::CBitmap &bitmap)
	{
		Binding.beforeFrame();
		if (!Core.render(false))
			return false;
		Core.readBack(bitmap);
		return bitmap.getWidth() == Size && bitmap.getHeight() == Size;
	}

	QPoint pixelOf(const NLMISC::CVector &world)
	{
		Core.updateFrustum();
		const NLMISC::CMatrix view = Core.navigation().getViewMatrix().inverted();
		const NLMISC::CVector p = Core.frustum().project(view * world);
		return QPoint((int)(p.x * (float)Size), (int)((1.f - p.y) * (float)Size));
	}

	/// The camera on the axis -Y, looking at the origin from a distance.
	void lookFromFront(float distance, float targetDistance = -1.f)
	{
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setRot(NLMISC::CVector::I, NLMISC::CVector::J, NLMISC::CVector::K, true);
		camera.setPos(NLMISC::CVector(0.f, -distance, 0.f));
		Core.navigation().setMatrix(camera);
		// the target at the origin, or nearer on the line of sight (the near plane follows the target distance)
		Core.navigation().setTarget(NLMISC::CVector(0.f, targetDistance < 0.f ? 0.f : targetDistance - distance, 0.f));
		Core.updateFrustum();
	}

	NL3D::CMeshBaseInstance *meshOf(quint32 node)
	{
		NL3D::UInstance instance = Core.instance(Binding.instanceOfNode(node));
		return instance.empty() ? nullptr : dynamic_cast<NL3D::CMeshBaseInstance *>(instance.getObjectPtr());
	}

	void save(const NLMISC::CBitmap &frame, const QString &name)
	{
		saveReview(CSampleRenderer::toImage(frame), QString("display_%1_%2.png").arg(name, QString::fromLatin1(viewportDriverName(Driver))));
	}

private:
	CScratchDir m_Scratch;
	CHiddenWindow m_Window;

public:
	CViewportCore Core;
	CMemoryDocument Document;
	CSceneBinding Binding;
	QString Graphics;
	uint32 Size = s_Size;
	TViewportDriver Driver = ViewportOpenGl;
	bool Ready = false;
	std::string Error;
};

#define DISPLAY_OR_SKIP(f)                                           \
	if (!(f).Ready)                                                  \
	{                                                                \
		if ((f).Error.find("cannot be loaded") != std::string::npos) \
			GTEST_SKIP() << (f).Error;                               \
		FAIL() << (f).Error;                                         \
	}

/// The pixels of a colour in an area.
int countColour(const NLMISC::CBitmap &frame, const QRect &area, const NLMISC::CRGBA &colour, int tolerance)
{
	int count = 0;
	const QRect clipped = area.intersected(QRect(0, 0, (int)frame.getWidth(), (int)frame.getHeight()));
	for (int y = clipped.top(); y <= clipped.bottom(); ++y)
		for (int x = clipped.left(); x <= clipped.right(); ++x)
			count += near(frame.getPixelColor(x, y), colour, tolerance) ? 1 : 0;
	return count;
}

/// The pixels of a colour inside the disk a box holds, a margin inside its edge.
int countInDisk(const NLMISC::CBitmap &frame, const QRect &box, int margin, const NLMISC::CRGBA &colour)
{
	const double cx = box.left() + box.width() / 2.0, cy = box.top() + box.height() / 2.0, r = box.width() / 2.0 - margin;
	int count = 0;
	for (int y = box.top(); y <= box.bottom(); ++y)
		for (int x = box.left(); x <= box.right(); ++x)
			if ((x + 0.5 - cx) * (x + 0.5 - cx) + (y + 0.5 - cy) * (y + 0.5 - cy) < r * r)
				count += near(frame.getPixelColor(x, y), colour, 2) ? 1 : 0;
	return count;
}

/// The box of the pixels that are not the background.
QRect drawnBox(const NLMISC::CBitmap &frame, const NLMISC::CRGBA &background, const QRect &within)
{
	QRect box;
	for (int y = within.top(); y <= within.bottom(); ++y)
		for (int x = within.left(); x <= within.right(); ++x)
			if (!near(frame.getPixelColor(x, y), background, 3))
				box = box.united(QRect(x, y, 1, 1));
	return box;
}

#endif

} // namespace

// ---------------------------------------------------------------------------------------------
// The checker, the textures it replaces, the options

TEST(CUTMtledDisplay, theCheckerIsTheTramePictureAtASize)
{
	NLMISC::CBitmap a, b;
	CCheckerTexture::makePicture(a, 256, 128);
	CCheckerTexture::makePicture(b, 256, 128);
	ASSERT_EQ(a.getWidth(), 256u);
	ASSERT_EQ(a.getHeight(), 128u);
	EXPECT_TRUE(samePixels(a, b)) << "deterministic";
	// square cells of CellTexels texels, light and dark in turn: the mean of a cell row is light, dark, light...
	const uint cell = CCheckerTexture::CellTexels;
	const auto cellLuminance = [&a, cell](uint cx, uint cy) {
		int sum = 0;
		for (uint y = cy * cell; y < (cy + 1) * cell; ++y)
			for (uint x = cx * cell; x < (cx + 1) * cell; ++x)
				sum += luminance(a.getPixelColor((sint)x, (sint)y));
		return sum / (int)(cell * cell);
	};
	for (uint cy = 0; cy < 128 / cell; ++cy)
	{
		for (uint cx = 0; cx + 1 < 256 / cell; ++cx)
		{
			const bool light = CCheckerTexture::lightCell(cx * cell, cy * cell);
			EXPECT_EQ(light, ((cx + cy) & 1) == 0);
			if (light)
				EXPECT_GT(cellLuminance(cx, cy), cellLuminance(cx + 1, cy) + 20) << cx << "," << cy;
			else
				EXPECT_LT(cellLuminance(cx, cy) + 20, cellLuminance(cx + 1, cy)) << cx << "," << cy;
		}
	}
	// the corners in their colours: orange at the top left, magenta at the top right, blue at the bottom left, green at the
	// bottom right (light cells at the top left and the bottom right, dark ones at the others)
	const auto mean = [&a](uint x0, uint y0) {
		int r = 0, g = 0, bl = 0;
		for (uint y = y0; y < y0 + 8; ++y)
			for (uint x = x0; x < x0 + 8; ++x)
			{
				const NLMISC::CRGBA c = a.getPixelColor((sint)x, (sint)y);
				r += c.R;
				g += c.G;
				bl += c.B;
			}
		return NLMISC::CRGBA((uint8)(r / 64), (uint8)(g / 64), (uint8)(bl / 64));
	};
	const NLMISC::CRGBA topLeft = mean(0, 0), topRight = mean(248, 0), bottomLeft = mean(0, 120);
	EXPECT_GT(topLeft.R, topLeft.B + 60) << "orange";
	EXPECT_GT(topRight.B, topRight.G + 40) << "magenta";
	EXPECT_GT(bottomLeft.B, bottomLeft.R + 40) << "blue";
	const NLMISC::CRGBA bottomRight = mean(248, 120);
	EXPECT_GT(bottomRight.G, bottomRight.R) << "green";
	EXPECT_GT(bottomRight.G, bottomRight.B) << "green";
	// the trame's noise: every texel in one of two tones of its cell, about half of them the darker one, well apart
	int sum = 0;
	for (uint x = 0; x < cell; ++x)
		sum += luminance(a.getPixelColor((sint)x, 5));
	int darker = 0, darkerSum = 0, lighterSum = 0;
	for (uint x = 0; x < cell; ++x)
	{
		const int l = luminance(a.getPixelColor((sint)x, 5));
		const bool below = l * (int)cell < sum;
		darker += below ? 1 : 0;
		(below ? darkerSum : lighterSum) += l;
	}
	ASSERT_GT(darker, 20);
	ASSERT_LT(darker, 44);
	EXPECT_GT(lighterSum / ((int)cell - darker), darkerSum / darker + 25) << "two tones";
	// the picture of a trame's size beside the trame, to look at
	NLMISC::CBitmap trameSize;
	CCheckerTexture::makePicture(trameSize, 512, 512);
	saveReview(CSampleRenderer::toImage(trameSize), "display_checker_512.png");
	// shared by size
	EXPECT_EQ(CCheckerTexture(256, 128).getShareName(), CCheckerTexture(256, 128).getShareName());
	EXPECT_NE(CCheckerTexture(256, 128).getShareName(), CCheckerTexture(128, 256).getShareName());
}

TEST(CUTMtledDisplay, theTexturesSwitchReplacesTheTexturesMappedOnTheMesh)
{
	CScratchDir scratch;
	const QString file = scratch.filePath("pictures/wide.png");
	ASSERT_TRUE(writePicture(file, 128, 64, QColor(200, 30, 30)));
	const std::string path = file.toUtf8().constData();
	CTextureModes modes;

	// a Normal material: a file on stage 0, an environment cube on stage 1, generated coordinates on stage 2
	NL3D::CMaterial material;
	material.initUnlit();
	material.setTexture(0, new CPreviewTextureFile(path));
	material.getTexture(0)->setWrapS(NL3D::ITexture::Clamp);
	material.setTexture(1, new NL3D::CTextureCube());
	material.setTexture(2, new CPreviewTextureFile(path));
	material.setTexCoordGen(2, true);
	material.setTexture(3, new CPlaceholderTexture());
	NL3D::CMaterial shown = material;
	modes.apply(shown, TexturesShown);
	EXPECT_EQ(shown.getTexture(0), material.getTexture(0)) << "textured: as it is";
	shown = material;
	modes.apply(shown, TexturesChecker);
	const CCheckerTexture *checker = dynamic_cast<const CCheckerTexture *>(shown.getTexture(0));
	ASSERT_TRUE(checker);
	EXPECT_EQ(checker->checkerWidth(), 128u);
	EXPECT_EQ(checker->checkerHeight(), 64u);
	EXPECT_FALSE(checker->keepsAlpha()) << "an opaque material";
	EXPECT_EQ(checker->getShareName(), CCheckerTexture(128, 64).getShareName()) << "shared by size";
	EXPECT_EQ(checker->getWrapS(), NL3D::ITexture::Clamp) << "the wrapping of the texture it stands for";
	EXPECT_EQ(shown.getTexture(1), material.getTexture(1)) << "an environment map stays";
	EXPECT_EQ(shown.getTexture(2), material.getTexture(2)) << "generated coordinates stay";
	EXPECT_TRUE(dynamic_cast<const CPlaceholderTexture *>(shown.getTexture(3))) << "a texture not found keeps its placeholder";
	// a file that is not there keeps the texture, which draws the placeholder
	NL3D::CMaterial missing;
	missing.initUnlit();
	missing.setTexture(0, new CPreviewTextureFile(scratch.filePath("pictures/missing.png").toUtf8().constData()));
	NL3D::CMaterial missingShown = missing;
	modes.apply(missingShown, TexturesChecker);
	EXPECT_EQ(missingShown.getTexture(0), missing.getTexture(0));
	shown = material;
	modes.apply(shown, TexturesOff);
	const CWhiteTexture *white = dynamic_cast<const CWhiteTexture *>(shown.getTexture(0));
	ASSERT_TRUE(white);
	EXPECT_EQ(white->standInWidth(), 1u) << "one white texel for an opaque material";
	EXPECT_TRUE(dynamic_cast<const CWhiteTexture *>(shown.getTexture(3))) << "off: the placeholder goes too";
	EXPECT_EQ(shown.getTexture(1), material.getTexture(1));
	// applied again on what it made: nothing more changes
	NL3D::CMaterial again = shown;
	modes.apply(again, TexturesChecker);
	EXPECT_EQ(again.getTexture(0), shown.getTexture(0));

	// a LightMap material: its diffuse texture replaced, its lightmaps kept
	NL3D::CMaterial lightmapped;
	lightmapped.initLighted();
	lightmapped.setShader(NL3D::CMaterial::LightMap);
	lightmapped.setTexture(0, new CPreviewTextureFile(path));
	lightmapped.setLightMap(0, new NL3D::CTextureMem());
	modes.apply(lightmapped, TexturesChecker);
	EXPECT_TRUE(dynamic_cast<const CCheckerTexture *>(lightmapped.getTexture(0)));
	ASSERT_EQ(lightmapped._LightMaps.size(), 1u);
	EXPECT_TRUE(lightmapped._LightMaps[0].Texture != nullptr);
}

TEST(CUTMtledDisplay, theStandInsKeepTheAlphaTheMaterialReads)
{
	CScratchDir scratch;
	// 64 x 32, the right half transparent
	const std::string half = scratch.filePath("pictures/half.png").toUtf8().constData();
	ASSERT_TRUE(writePicture(QString::fromUtf8(half.c_str()), 64, 32, QColor(200, 30, 30), true));
	const std::string opaque = scratch.filePath("pictures/opaque.png").toUtf8().constData();
	ASSERT_TRUE(writePicture(QString::fromUtf8(opaque.c_str()), 64, 32, QColor(200, 30, 30)));
	const std::string other = scratch.filePath("pictures/other.png").toUtf8().constData();
	ASSERT_TRUE(writePicture(QString::fromUtf8(other.c_str()), 64, 32, QColor(30, 200, 30), true));
	const auto picture = [](NL3D::ITexture *texture) {
		texture->generate();
		NLMISC::CBitmap bitmap = static_cast<const NLMISC::CBitmap &>(*texture);
		texture->release();
		return bitmap;
	};
	const auto normal = [](const std::string &file, bool alphaTest) {
		NL3D::CMaterial material;
		material.initUnlit();
		material.setTexture(0, new CPreviewTextureFile(file));
		material.setAlphaTest(alphaTest);
		return material;
	};
	CTextureModes modes;

	// an alpha-tested material: the checker with the texture's alpha, texel for texel
	NL3D::CMaterial cut = normal(half, true);
	modes.apply(cut, TexturesChecker);
	const CCheckerTexture *checker = dynamic_cast<const CCheckerTexture *>(cut.getTexture(0));
	ASSERT_TRUE(checker);
	EXPECT_TRUE(checker->keepsAlpha());
	const NLMISC::CBitmap checks = picture(cut.getTexture(0));
	ASSERT_EQ(checks.getWidth(), 64u);
	EXPECT_EQ(checks.getPixelColor(10, 5).A, 255);
	EXPECT_EQ(checks.getPixelColor(50, 5).A, 0);
	const NLMISC::CRGBA texel = CCheckerTexture::texel(50, 5, 64, 32);
	EXPECT_TRUE(near(checks.getPixelColor(50, 5), texel, 0)) << "the checker's colours";
	EXPECT_EQ(modes.alphaTexels(), 64u * 32u);
	// the same texture in another material that reads its alpha: the same stand-in; opaque, another one shared by size
	NL3D::CMaterial cutToo = normal(half, true);
	modes.apply(cutToo, TexturesChecker);
	EXPECT_EQ(cutToo.getTexture(0)->getShareName(), cut.getTexture(0)->getShareName());
	EXPECT_EQ(modes.alphaTexels(), 64u * 32u) << "read once";
	NL3D::CMaterial plain = normal(half, false);
	modes.apply(plain, TexturesChecker);
	EXPECT_FALSE(dynamic_cast<const CStandInTexture *>(plain.getTexture(0))->keepsAlpha()) << "an opaque material reads no alpha";
	EXPECT_EQ(plain.getTexture(0)->getShareName(), CCheckerTexture(64, 32).getShareName());
	EXPECT_NE(plain.getTexture(0)->getShareName(), cut.getTexture(0)->getShareName());
	// a texture opaque everywhere: shared by size, also where the material reads its alpha
	NL3D::CMaterial full = normal(opaque, true);
	modes.apply(full, TexturesChecker);
	EXPECT_FALSE(dynamic_cast<const CStandInTexture *>(full.getTexture(0))->keepsAlpha());

	// Textures Off: white at the texture's size with its alpha
	NL3D::CMaterial off = normal(half, true);
	modes.apply(off, TexturesOff);
	const CWhiteTexture *white = dynamic_cast<const CWhiteTexture *>(off.getTexture(0));
	ASSERT_TRUE(white && white->keepsAlpha());
	const NLMISC::CBitmap whites = picture(off.getTexture(0));
	EXPECT_EQ(whites.getPixelColor(10, 5), NLMISC::CRGBA(255, 255, 255, 255));
	EXPECT_EQ(whites.getPixelColor(50, 5), NLMISC::CRGBA(255, 255, 255, 0));

	// the shaders whose stage 0 alpha is a mask: Specular (its cube stays), UserColor (stage 1 is stage 0)
	// (setShader takes the textures away: they are set after it)
	NL3D::CMaterial specular;
	specular.initLighted();
	specular.setShader(NL3D::CMaterial::Specular);
	specular.setTexture(0, new CPreviewTextureFile(half));
	specular.setTexture(1, new NL3D::CTextureCube());
	NL3D::ITexture *cube = specular.getTexture(1);
	modes.apply(specular, TexturesChecker);
	EXPECT_TRUE(dynamic_cast<const CStandInTexture *>(specular.getTexture(0))->keepsAlpha()) << "the specular mask";
	EXPECT_EQ(specular.getTexture(1), cube);
	NL3D::CMaterial userColor;
	userColor.initUnlit();
	userColor.setShader(NL3D::CMaterial::UserColor);
	userColor.setTexture(0, new CPreviewTextureFile(half));
	modes.apply(userColor, TexturesOff);
	EXPECT_TRUE(dynamic_cast<const CStandInTexture *>(userColor.getTexture(0))->keepsAlpha()) << "the user color mask";
	EXPECT_EQ(userColor.getTexture(1), userColor.getTexture(0));
	// a Normal material whose second stage mixes by the alpha of the first
	NL3D::CMaterial mixed = normal(half, false);
	mixed.setTexture(1, new CPreviewTextureFile(opaque));
	mixed.texEnvOpRGB(1, NL3D::CMaterial::InterpolatePrevious);
	EXPECT_TRUE(CTextureModes::readsAlpha(mixed, 0));
	EXPECT_FALSE(CTextureModes::readsAlpha(mixed, 1));
	EXPECT_FALSE(CTextureModes::readsAlpha(normal(half, false), 0));

	// a texture put in place of the file before the switch (as the panoply's colors are): its own size and alpha
	uint8 *pixels = new uint8[8 * 4 * 4];
	for (uint i = 0; i < 8 * 4; ++i)
	{
		pixels[i * 4] = pixels[i * 4 + 1] = pixels[i * 4 + 2] = 128;
		pixels[i * 4 + 3] = (i % 8) < 2 ? 0 : 255;
	}
	NL3D::CTextureMem *replaced = new NL3D::CTextureMem(pixels, 8 * 4 * 4, true, false, 8, 4);
	replaced->setShareName("test:replaced");
	NL3D::CMaterial composed;
	composed.initUnlit();
	composed.setAlphaTest(true);
	composed.setTexture(0, replaced);
	modes.apply(composed, TexturesChecker);
	const CCheckerTexture *composedChecker = dynamic_cast<const CCheckerTexture *>(composed.getTexture(0));
	ASSERT_TRUE(composedChecker);
	EXPECT_EQ(composedChecker->checkerWidth(), 8u);
	EXPECT_EQ(composedChecker->checkerHeight(), 4u);
	ASSERT_TRUE(composedChecker->keepsAlpha());
	const NLMISC::CBitmap composedPicture = picture(composed.getTexture(0));
	EXPECT_EQ(composedPicture.getPixelColor(1, 2).A, 0);
	EXPECT_EQ(composedPicture.getPixelColor(5, 2).A, 255);

	// the budget: past it a texture gets an opaque stand-in, and the user is told
	CTextureModes small(64 * 32 + 16);
	NL3D::CMaterial first = normal(half, true), second = normal(other, true);
	small.apply(first, TexturesChecker);
	small.apply(second, TexturesChecker);
	EXPECT_TRUE(dynamic_cast<const CStandInTexture *>(first.getTexture(0))->keepsAlpha());
	EXPECT_FALSE(dynamic_cast<const CStandInTexture *>(second.getTexture(0))->keepsAlpha()) << "beyond the budget";
	EXPECT_EQ(small.droppedAlpha(), 1u);
	EXPECT_NE(small.problem().find("1 texture of the scene is shown without its alpha channel"), std::string::npos) << small.problem();
	// a pass of the switch that shows the second texture alone: the first gives its alpha back, the second is read again and
	// keeps its alpha
	small.beginPass();
	NL3D::CMaterial secondAgain = normal(other, true);
	small.apply(secondAgain, TexturesChecker);
	small.endPass();
	EXPECT_TRUE(dynamic_cast<const CStandInTexture *>(secondAgain.getTexture(0))->keepsAlpha()) << "within the budget now";
	EXPECT_EQ(small.droppedAlpha(), 0u);
	EXPECT_TRUE(small.problem().empty());
	EXPECT_EQ(small.alphaTexels(), 64u * 32u);
	// the first shown again in a pass after the second: beyond the budget, in its turn
	small.beginPass();
	NL3D::CMaterial secondThird = normal(other, true), firstAgain = normal(half, true);
	small.apply(secondThird, TexturesChecker);
	small.apply(firstAgain, TexturesChecker);
	small.endPass();
	EXPECT_TRUE(dynamic_cast<const CStandInTexture *>(secondThird.getTexture(0))->keepsAlpha());
	EXPECT_FALSE(dynamic_cast<const CStandInTexture *>(firstAgain.getTexture(0))->keepsAlpha());
	EXPECT_EQ(small.droppedAlpha(), 1u);
	small.clear();
	EXPECT_TRUE(small.problem().empty());
	EXPECT_EQ(small.alphaTexels(), 0u);
}

TEST(CUTMtledDisplay, theCheckerStandsForThePanoplyVariantShown)
{
	// a file of 64 x 32 without an alpha, and the variant the panoply colors put in its place: 32 x 16, its left quarter
	// transparent (the stand-in takes the size and the alpha of the texture shown, not of the file)
	CScratchDir scratch;
	const std::string file = scratch.filePath("pictures/armour.png").toUtf8().constData();
	ASSERT_TRUE(writePicture(QString::fromUtf8(file.c_str()), 64, 32, QColor(200, 30, 30)));
	std::shared_ptr<NLMISC::CBitmap> variant = std::make_shared<NLMISC::CBitmap>();
	variant->resize(32, 16, NLMISC::CBitmap::RGBA);
	NLMISC::CRGBA *texels = (NLMISC::CRGBA *)&variant->getPixels()[0];
	for (uint i = 0; i < 32 * 16; ++i)
		texels[i] = NLMISC::CRGBA(90, 120, 60, (i % 32) < 8 ? 0 : 255);
	NL3D::CMaterial material;
	material.initUnlit();
	material.setAlphaTest(true);
	CPreviewTextureFile *original = new CPreviewTextureFile(file);
	material.setTexture(0, original);
	// as CPanoplyView::apply does after the texture set
	NL3D::ITexture *shown = new CPanoplyTexture(variant, "nl_material_editor:panoply:test_variant");
	(NL3D::ITexture &)*shown = (NL3D::ITexture &)*original;
	material.setTexture(0, shown);
	CTextureModes modes;
	modes.apply(material, TexturesChecker);
	const CCheckerTexture *checker = dynamic_cast<const CCheckerTexture *>(material.getTexture(0));
	ASSERT_TRUE(checker);
	EXPECT_EQ(checker->checkerWidth(), 32u) << "the variant's size";
	EXPECT_EQ(checker->checkerHeight(), 16u);
	ASSERT_TRUE(checker->keepsAlpha()) << "the variant's alpha";
	EXPECT_NE(checker->getShareName().find("nl_material_editor:panoply:test_variant"), std::string::npos) << checker->getShareName();
	NL3D::ITexture *made = material.getTexture(0);
	made->generate();
	const NLMISC::CBitmap picture = static_cast<const NLMISC::CBitmap &>(*made);
	made->release();
	EXPECT_EQ(picture.getPixelColor(3, 5).A, 0);
	EXPECT_EQ(picture.getPixelColor(20, 5).A, 255);
	// Textures Off: white at the variant's size with its alpha
	NL3D::CMaterial off;
	off.initUnlit();
	off.setAlphaTest(true);
	off.setTexture(0, new CPanoplyTexture(variant, "nl_material_editor:panoply:test_variant"));
	modes.apply(off, TexturesOff);
	const CWhiteTexture *white = dynamic_cast<const CWhiteTexture *>(off.getTexture(0));
	ASSERT_TRUE(white && white->keepsAlpha());
	EXPECT_EQ(white->standInWidth(), 32u);
}

TEST(CUTMtledDisplay, theOptionsHaveNamesAndTheSettingsKeepThem)
{
	for (int i = 0; i < SurfaceModeCount; ++i)
	{
		TSurfaceMode mode = SurfaceShaded;
		EXPECT_TRUE(surfaceModeFromName(surfaceModeName((TSurfaceMode)i), mode));
		EXPECT_EQ(mode, (TSurfaceMode)i);
	}
	for (int i = 0; i < TextureModeCount; ++i)
	{
		TTextureMode mode = TexturesShown;
		EXPECT_TRUE(textureModeFromName(textureModeName((TTextureMode)i), mode));
		EXPECT_EQ(mode, (TTextureMode)i);
	}
	EXPECT_STREQ(surfaceModeName(SurfaceShadedWire), "shaded_wire");
	EXPECT_STREQ(textureModeName(TexturesChecker), "checker");
	const SViewportOptions defaults;
	EXPECT_EQ(defaults.Surface, SurfaceShaded);
	EXPECT_EQ(defaults.Textures, TexturesShown);
	EXPECT_TRUE(defaults.Outline) << "the outline is on by default";

	CScratchDir scratch;
	{
		QSettings store(scratch.filePath("settings.ini"), QSettings::IniFormat);
		CEditorSettings settings(&store);
		SViewportOptions options = settings.viewportOptions();
		EXPECT_TRUE(options == defaults);
		options.Surface = SurfaceWire;
		options.Textures = TexturesOff;
		options.Outline = false;
		settings.setViewportOptions(options);
	}
	{
		QSettings store(scratch.filePath("settings.ini"), QSettings::IniFormat);
		CEditorSettings settings(&store);
		const SViewportOptions options = settings.viewportOptions();
		EXPECT_EQ(options.Surface, SurfaceWire);
		EXPECT_EQ(options.Textures, TexturesOff);
		EXPECT_FALSE(options.Outline);
		store.setValue("viewport/surface", "solid");
		store.setValue("viewport/textures", "plaid");
		const SViewportOptions bad = settings.viewportOptions();
		EXPECT_EQ(bad.Surface, SurfaceShaded);
		EXPECT_EQ(bad.Textures, TexturesShown);
		const QString problems = settings.takeProblems().join("\n");
		EXPECT_TRUE(problems.contains("'solid'")) << problems.toStdString();
		EXPECT_TRUE(problems.contains("'plaid'")) << problems.toStdString();
	}
}

TEST(CUTMtledDisplay, theViewsProblemsReachTheStatusBar)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("settings.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CMainWindow window(&settings, ViewportOpenGl);
	// what a frame could not draw (a selection outline the driver cannot draw into a render target)
	const QString outline("The Direct3D driver cannot draw the selection outline of a view of 800x600 pixels: the selection is not outlined.");
	emit window.viewport()->viewProblem(outline);
	EXPECT_EQ(window.errorText(), outline);
}

/// The view's problem said once, then the load summary of a new scene and the notes of the Save As that made it: none
/// replaces another; Dismiss steps back through them, the newest first, and the window shows how many wait.
TEST(CUTMtledDisplay, anErrorShownOverAnotherKeepsItUntilItIsDismissed)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("settings.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CMainWindow window(&settings, ViewportOpenGl);
	const QString outline("The Direct3D driver cannot draw the selection outline of a view of 800x600 pixels: the selection is not outlined.");
	emit window.viewport()->viewProblem(outline);
	const QString load("door.gltf: 2 textures of the scene's materials are not found.");
	window.showError(load);
	const QString notes("door.gltf: Save As glTF of door.max said: WARNING: the node 'Box01' has no material.");
	window.showError(notes);
	EXPECT_EQ(window.errorText(), notes);
	EXPECT_EQ(window.pendingErrors(), QStringList({ notes, load, outline }));
	QLabel *more = window.findChild<QLabel *>("errorMore");
	ASSERT_TRUE(more);
	EXPECT_EQ(more->text().toStdString(), "+2");
	EXPECT_TRUE(more->toolTip().contains(load) && more->toolTip().contains(outline)) << more->toolTip().toStdString();
	// the same message again: on top, once
	window.showError(load);
	EXPECT_EQ(window.pendingErrors(), QStringList({ load, notes, outline }));
	// Dismiss: the one it was shown over comes back
	QToolButton *dismiss = window.findChild<QToolButton *>("dismissError");
	ASSERT_TRUE(dismiss);
	dismiss->click();
	EXPECT_EQ(window.errorText(), notes);
	dismiss->click();
	EXPECT_EQ(window.errorText(), outline) << "the view's problem, said once, is still there";
	EXPECT_TRUE(more->text().isEmpty());
	dismiss->click();
	EXPECT_TRUE(window.errorText().isEmpty());
	EXPECT_TRUE(window.pendingErrors().isEmpty());
	// at most MaxPendingErrors are kept, the newest
	for (int i = 0; i < CMainWindow::MaxPendingErrors + 5; ++i)
		window.showError(QString("message %1").arg(i));
	EXPECT_EQ(window.pendingErrors().size(), CMainWindow::MaxPendingErrors);
	EXPECT_EQ(window.errorText(), QString("message %1").arg(CMainWindow::MaxPendingErrors + 4));
	window.clearError();
	EXPECT_TRUE(window.pendingErrors().isEmpty());
}

#ifdef NL_OS_WINDOWS
TEST(CUTMtledDisplay, texturesBeyondTheAlphaBudgetAreSaid)
{
	CDisplayFixture f(ViewportOpenGl);
	DISPLAY_OR_SKIP(f);
	ASSERT_TRUE(writePicture(f.Graphics + "/textures/first.png", 64, 64, QColor(240, 240, 240), true));
	ASSERT_TRUE(writePicture(f.Graphics + "/textures/second.png", 64, 64, QColor(40, 240, 40), true));
	f.texturesWritten();
	CMaterialParams first = texturedParams("first", "first.png"), second = texturedParams("second", "second.png");
	first.bAlphaTest = second.bAlphaTest = true;
	const TMaterialId a = f.Document.addMaterial(first), b = f.Document.addMaterial(second);
	NLMISC::CMatrix left, right;
	left.identity();
	left.setPos(NLMISC::CVector(-0.6f, 0.f, 0.f));
	right.identity();
	right.setPos(NLMISC::CVector(0.6f, 0.f, 0.f));
	f.Document.addNode("first", buildQuadMesh(), left, std::vector<TMaterialId>(1, a));
	f.Document.addNode("second", buildQuadMesh(), right, std::vector<TMaterialId>(1, b));
	f.Binding.setTextureAlphaBudget(64 * 64);
	f.Binding.setDocument(&f.Document);
	QStringList said;
	QObject::connect(&f.Binding, &CSceneBinding::viewProblem, [&said](const QString &text) { said << text; });
	f.setOptions([](SViewportOptions &o) { o.Textures = TexturesChecker; });
	f.Binding.beforeFrame();
	ASSERT_EQ(said.size(), 1);
	EXPECT_TRUE(said[0].contains("1 texture of the scene is shown without its alpha channel")) << said[0].toStdString();
	EXPECT_EQ(f.Binding.textureModes().droppedAlpha(), 1u);
	// said once
	f.Binding.beforeFrame();
	EXPECT_EQ(said.size(), 1);
}

/// Play on a scene whose nodes have no animation (water alone moves in it): the frames do not copy the nodes of the document
/// to look for an animation each time; a change of its animations has them looked at again, once.
TEST(CUTMtledDisplay, playWithoutAnimationsOfTheNodesCopiesNoNodesPerFrame)
{
	CDisplayFixture f(ViewportOpenGl);
	DISPLAY_OR_SKIP(f);
	const TMaterialId stone = f.Document.addMaterial(flatParams("stone", CColorF(0.5f, 0.5f, 0.5f)));
	NLMISC::CMatrix matrix;
	matrix.identity();
	for (int i = 0; i < 3; ++i)
	{
		matrix.setPos(NLMISC::CVector(1.2f * (float)i, 0.f, 0.f));
		f.Document.addNode(QString("quad %1").arg(i), buildQuadMesh(), matrix, std::vector<TMaterialId>(1, stone));
	}
	f.Binding.setDocument(&f.Document);
	ASSERT_FALSE(f.Binding.hasAnimation());
	f.Binding.setAnimationPlaying(true);
	ASSERT_TRUE(f.Binding.isAnimationPlaying());
	const int before = f.Document.previewNodesCalls();
	for (int i = 0; i < 30; ++i)
		f.Binding.beforeFrame();
	EXPECT_EQ(f.Document.previewNodesCalls(), before) << "the nodes are copied by frames of Play";
	// the document read its animations again: looked at with that change, not by the frames after it
	emit f.Document.animationsChanged();
	f.Binding.beforeFrame();
	const int changed = f.Document.previewNodesCalls();
	EXPECT_GT(changed, before);
	for (int i = 0; i < 30; ++i)
		f.Binding.beforeFrame();
	EXPECT_EQ(f.Document.previewNodesCalls(), changed);
	EXPECT_FALSE(f.Binding.hasAnimation());
}
#endif

TEST(CUTMtledDisplay, theWindowsEntriesAreTheOptions)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("settings.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	SViewportOptions start;
	start.Textures = TexturesChecker;
	settings.setViewportOptions(start);
	CMainWindow window(&settings, ViewportOpenGl);
	int changes = 0;
	QObject::connect(&window, &CMainWindow::viewportOptionsChanged, [&changes]() { ++changes; });
	// as the settings had them
	EXPECT_TRUE(window.outlineAction()->isChecked());
	EXPECT_TRUE(window.surfaceAction(SurfaceShaded)->isChecked());
	EXPECT_TRUE(window.texturesAction(TexturesChecker)->isChecked());
	EXPECT_FALSE(window.texturesButton()->icon().isNull());
	// an entry, the option, the view and the settings
	window.surfaceAction(SurfaceShadedWire)->trigger();
	EXPECT_EQ(window.viewportOptions().Surface, SurfaceShadedWire);
	EXPECT_EQ(window.viewport()->core().options().Surface, SurfaceShadedWire);
	EXPECT_EQ(settings.viewportOptions().Surface, SurfaceShadedWire);
	EXPECT_EQ(window.surfaceButton()->text(), QString("Shaded + Wireframe"));
	EXPECT_EQ(changes, 1);
	// F3 between the wireframe and the shaded view it came from, F4 the edges on and off
	QAction *f3 = window.findChild<QAction *>("wireframeKeyAction");
	QAction *f4 = window.findChild<QAction *>("edgedFacesKeyAction");
	ASSERT_TRUE(f3 && f4);
	EXPECT_EQ(f3->shortcut(), QKeySequence(Qt::Key_F3));
	EXPECT_EQ(f4->shortcut(), QKeySequence(Qt::Key_F4));
	// keys of the view, not of the whole window: a combo box with the focus opens its list with F4
	for (QAction *key : { f3, f4 })
	{
		EXPECT_EQ(key->shortcutContext(), Qt::WidgetWithChildrenShortcut);
		EXPECT_TRUE(window.viewport()->actions().contains(key));
		EXPECT_FALSE(window.actions().contains(key));
	}
	EXPECT_TRUE(window.surfaceAction(SurfaceWire)->text().endsWith("\tF3")) << "the menu shows the key";
	EXPECT_TRUE(window.surfaceAction(SurfaceShadedWire)->text().endsWith("\tF4"));
	f3->trigger();
	EXPECT_EQ(window.viewportOptions().Surface, SurfaceWire);
	EXPECT_TRUE(window.surfaceAction(SurfaceWire)->isChecked());
	f3->trigger();
	EXPECT_EQ(window.viewportOptions().Surface, SurfaceShadedWire) << "back to the shaded view it came from";
	f4->trigger();
	EXPECT_EQ(window.viewportOptions().Surface, SurfaceShaded);
	f4->trigger();
	EXPECT_EQ(window.viewportOptions().Surface, SurfaceShadedWire);
	// the outline and the textures
	window.outlineAction()->trigger();
	EXPECT_FALSE(window.viewportOptions().Outline);
	EXPECT_FALSE(settings.viewportOptions().Outline);
	window.texturesAction(TexturesOff)->trigger();
	EXPECT_EQ(settings.viewportOptions().Textures, TexturesOff);
	// setViewportOptions (the endpoint) moves the entries
	SViewportOptions options = window.viewportOptions();
	options.Surface = SurfaceShaded;
	options.Textures = TexturesShown;
	options.Outline = true;
	window.setViewportOptions(options);
	EXPECT_TRUE(window.surfaceAction(SurfaceShaded)->isChecked());
	EXPECT_TRUE(window.texturesAction(TexturesShown)->isChecked());
	EXPECT_TRUE(window.outlineAction()->isChecked());
	const int before = changes;
	window.setViewportOptions(options);
	EXPECT_EQ(changes, before) << "no change, no signal";
}

// ---------------------------------------------------------------------------------------------
// The frames

namespace {

/// Two balls side by side, left and right, flat grey; the outline around the left one, then around both, hidden,
/// off. Then the left one blended (glass), and a quad whose texture's right half is cut out by its alpha.
void theOutlineGoesAroundTheSelectedNodes(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver);
	DISPLAY_OR_SKIP(f);
	const TMaterialId grey = f.Document.addMaterial(flatParams("grey", CColorF(0.5f, 0.5f, 0.5f)));
	CMaterialParams glassParams = flatParams("glass", CColorF(0.2f, 0.4f, 0.9f));
	glassParams.bAlphaBlend = true;
	applyAlphaPreset(glassParams, AlphaPresetBlend);
	glassParams.pOpacity = 0.5f;
	const TMaterialId glass = f.Document.addMaterial(glassParams);
	NLMISC::CMatrix left, right;
	left.identity();
	left.setPos(NLMISC::CVector(-0.7f, 0.f, 0.f));
	right.identity();
	right.setPos(NLMISC::CVector(0.7f, 0.f, 0.f));
	const quint32 leftNode = f.Document.addNode("left", buildSphereMesh(0.5f, 32, 16, testObjectMaterial()), left, std::vector<TMaterialId>(1, grey));
	const quint32 rightNode = f.Document.addNode("right", buildSphereMesh(0.5f, 32, 16, testObjectMaterial()), right, std::vector<TMaterialId>(1, grey));
	f.Binding.setDocument(&f.Document);
	f.lookFromFront(3.2f);
	const NLMISC::CRGBA background = f.Core.options().Background;
	const NLMISC::CRGBA outline = CViewportCore::outlineColour();

	NLMISC::CBitmap plain, framed;
	ASSERT_TRUE(f.frame(plain));
	EXPECT_EQ(countColour(plain, QRect(0, 0, s_Size, s_Size), outline, 2), 0) << "nothing selected, no outline";
	const QPoint leftCentre = f.pixelOf(left.getPos()), rightCentre = f.pixelOf(right.getPos());
	const QRect leftBox = drawnBox(plain, background, QRect(0, 0, s_Size / 2, s_Size));
	const QRect rightBox = drawnBox(plain, background, QRect(s_Size / 2, 0, s_Size / 2, s_Size));
	ASSERT_GT(leftBox.width(), 40);

	f.Binding.setOutlinedNodes(QVector<quint32>() << leftNode);
	ASSERT_TRUE(f.frame(framed));
	f.save(framed, "outline_left");
	EXPECT_EQ(f.Core.outlinedInLastFrame(), 1u);
	EXPECT_TRUE(f.Core.outlineProblem().empty()) << f.Core.outlineProblem();
	// around the left ball, all around, just outside its silhouette; nothing over the ball itself, nothing at the right one
	const int thickness = (int)f.Core.outlineThickness();
	EXPECT_EQ(thickness, 2);
	const QPoint around[4] = { QPoint(leftBox.left() - 1, leftCentre.y()), QPoint(leftBox.right() + 1, leftCentre.y()), QPoint(leftCentre.x(), leftBox.top() - 1),
		QPoint(leftCentre.x(), leftBox.bottom() + 1) };
	for (const QPoint &p : around)
		EXPECT_TRUE(near(framed.getPixelColor(p.x(), p.y()), outline, 2)) << "the outline at " << p.x() << "," << p.y();
	EXPECT_FALSE(near(framed.getPixelColor(leftBox.left() - thickness - 2, leftCentre.y()), outline, 2)) << "thicker than it should be";
	EXPECT_EQ(countInDisk(framed, leftBox, 3, outline), 0) << "the outline over the ball";
	EXPECT_TRUE(near(framed.getPixelColor(leftCentre.x(), leftCentre.y()), plain.getPixelColor(leftCentre.x(), leftCentre.y()), 2));
	EXPECT_EQ(countColour(framed, rightBox.adjusted(-6, -6, 6, 6), outline, 2), 0) << "the right ball is not selected";
	const int ring = countColour(framed, QRect(0, 0, s_Size, s_Size), outline, 2);
	// a ring of two pixels around the ball's circle
	const double circle = 3.14159 * (leftBox.width() + 2);
	EXPECT_GT(ring, (int)(circle * 1.5));
	EXPECT_LT(ring, (int)(circle * 3.0));

	// picking takes no outline
	quint32 node = 0;
	uint index = 0;
	TMaterialId material = 0;
	EXPECT_TRUE(f.Binding.pickPlace(leftCentre.x(), leftCentre.y(), node, index, material));
	EXPECT_EQ(node, leftNode);
	EXPECT_FALSE(f.Binding.pickPlace(leftBox.left() - 1, leftCentre.y(), node, index, material)) << "the outline is not a thing to pick";

	// both selected: both outlined; one hidden: only the other; the option off: none
	f.Binding.setOutlinedNodes(QVector<quint32>() << leftNode << rightNode);
	ASSERT_TRUE(f.frame(framed));
	EXPECT_EQ(f.Core.outlinedInLastFrame(), 2u);
	EXPECT_TRUE(near(framed.getPixelColor(rightBox.right() + 1, rightCentre.y()), outline, 2));
	EXPECT_TRUE(near(framed.getPixelColor(leftBox.left() - 1, leftCentre.y()), outline, 2));
	f.Binding.setNodeVisible(leftNode, false);
	ASSERT_TRUE(f.frame(framed));
	EXPECT_EQ(f.Core.outlinedInLastFrame(), 1u);
	EXPECT_EQ(countColour(framed, leftBox.adjusted(-6, -6, 6, 6), outline, 2), 0) << "a hidden node has no outline";
	EXPECT_TRUE(near(framed.getPixelColor(rightBox.right() + 1, rightCentre.y()), outline, 2));
	f.Binding.setNodeVisible(leftNode, true);
	f.setOptions([](SViewportOptions &o) { o.Outline = false; });
	ASSERT_TRUE(f.frame(framed));
	EXPECT_EQ(countColour(framed, QRect(0, 0, s_Size, s_Size), outline, 2), 0) << "the option off";
	EXPECT_EQ(f.Core.outlinedInLastFrame(), 0u);
	f.setOptions([](SViewportOptions &o) { o.Outline = true; });

	// a blended material is outlined as well
	QString assignError;
	ASSERT_TRUE(f.Document.scene()->assign(std::vector<quint32>(1, leftNode), glass, -1, assignError)) << assignError.toStdString();
	f.Binding.setOutlinedNodes(QVector<quint32>() << leftNode);
	ASSERT_TRUE(f.frame(framed));
	f.save(framed, "outline_glass");
	EXPECT_TRUE(near(framed.getPixelColor(leftBox.left() - 1, leftCentre.y()), outline, 2)) << "around the blended ball";
	EXPECT_EQ(countInDisk(framed, leftBox, 3, outline), 0);

	// an alpha-tested material without a texture whose opacity is below its alpha test: nothing is drawn, nothing outlined
	CMaterialParams hiddenParams = flatParams("below the alpha test", CColorF(0.5f, 0.5f, 0.5f));
	hiddenParams.bAlphaTest = true;
	hiddenParams.pOpacity = 0.1f;
	const TMaterialId below = f.Document.addMaterial(hiddenParams);
	ASSERT_TRUE(f.Document.scene()->assign(std::vector<quint32>(1, leftNode), below, -1, assignError)) << assignError.toStdString();
	ASSERT_TRUE(f.frame(framed));
	f.save(framed, "outline_below_alpha_test");
	EXPECT_TRUE(near(framed.getPixelColor(leftCentre.x(), leftCentre.y()), background, 3)) << "the ball is not drawn";
	EXPECT_EQ(countColour(framed, leftBox.adjusted(-6, -6, 6, 6), outline, 2), 0) << "and not outlined";
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// A ball well above the middle of the view and one below at the side: each outline is around its own ball, not at
/// the place mirrored across the middle (a render target read upside down).
void theOutlineIsAroundItsOwnNode(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver);
	DISPLAY_OR_SKIP(f);
	const TMaterialId grey = f.Document.addMaterial(flatParams("grey", CColorF(0.5f, 0.5f, 0.5f)));
	NLMISC::CMatrix up, low;
	up.identity();
	up.setPos(NLMISC::CVector(-0.6f, 0.f, 0.8f));
	low.identity();
	low.setPos(NLMISC::CVector(0.7f, 0.f, -0.5f));
	const quint32 upNode = f.Document.addNode("up", buildSphereMesh(0.35f, 32, 16, testObjectMaterial()), up, std::vector<TMaterialId>(1, grey));
	f.Document.addNode("low", buildSphereMesh(0.35f, 32, 16, testObjectMaterial()), low, std::vector<TMaterialId>(1, grey));
	f.Binding.setDocument(&f.Document);
	f.lookFromFront(3.6f);
	const NLMISC::CRGBA background = f.Core.options().Background;
	const NLMISC::CRGBA outline = CViewportCore::outlineColour();
	NLMISC::CBitmap plain, framed;
	ASSERT_TRUE(f.frame(plain));
	const QRect upBox = drawnBox(plain, background, QRect(0, 0, s_Size / 2, s_Size / 2));
	const QRect lowBox = drawnBox(plain, background, QRect(s_Size / 2, s_Size / 2, s_Size / 2, s_Size / 2));
	ASSERT_GT(upBox.width(), 20);
	ASSERT_GT(lowBox.width(), 20);
	f.Binding.setOutlinedNodes(QVector<quint32>() << upNode);
	ASSERT_TRUE(f.frame(framed));
	f.save(framed, "outline_off_centre");
	const QPoint centre = upBox.center();
	EXPECT_TRUE(near(framed.getPixelColor(centre.x(), upBox.top() - 1), outline, 2)) << "above the upper ball";
	EXPECT_TRUE(near(framed.getPixelColor(centre.x(), upBox.bottom() + 1), outline, 2)) << "below the upper ball";
	EXPECT_TRUE(near(framed.getPixelColor(upBox.left() - 1, centre.y()), outline, 2)) << "left of the upper ball";
	EXPECT_EQ(countColour(framed, QRect(0, s_Size / 2, s_Size, s_Size / 2), outline, 2), 0) << "no outline in the lower half";
	EXPECT_EQ(countInDisk(framed, upBox, 3, outline), 0);
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// A quad whose texture's right half is cut out by its alpha, alpha tested, then blended: the outline follows the half that is
/// drawn.
void theOutlineFollowsTheCutOutsOfATexture(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver);
	DISPLAY_OR_SKIP(f);
	ASSERT_TRUE(writePicture(f.Graphics + "/textures/half.png", 64, 64, QColor(240, 240, 240), true));
	f.texturesWritten();
	CMaterialParams tested = texturedParams("cut", "half.png");
	tested.bAlphaTest = true;
	CMaterialParams blended = texturedParams("leaf", "half.png");
	blended.bAlphaBlend = true;
	applyAlphaPreset(blended, AlphaPresetBlend);
	// a UserColor material blended by its alpha: the texture's alpha is its user color mask, the blend takes its opacity
	CMaterialParams userColor = texturedParams("user color", "half.png");
	applyShaderType(userColor, ShaderUserColor);
	userColor.bAlphaBlend = true;
	applyAlphaPreset(userColor, AlphaPresetBlend);
	const TMaterialId materials[3] = { f.Document.addMaterial(tested), f.Document.addMaterial(blended), f.Document.addMaterial(userColor) };
	NLMISC::CMatrix matrix;
	matrix.identity();
	const quint32 quad = f.Document.addNode("quad", buildQuadMesh(), matrix, std::vector<TMaterialId>(1, materials[0]));
	f.Binding.setDocument(&f.Document);
	f.lookFromFront(1.6f);
	f.Binding.setOutlinedNodes(QVector<quint32>() << quad);
	const NLMISC::CRGBA outline = CViewportCore::outlineColour();
	const QPoint topLeft = f.pixelOf(NLMISC::CVector(-0.5f, 0.f, 0.5f)), bottomRight = f.pixelOf(NLMISC::CVector(0.5f, 0.f, -0.5f));
	const QPoint middle = f.pixelOf(NLMISC::CVector(0.f, 0.f, 0.f));
	const int y = middle.y();
	const NLMISC::CRGBA background = f.Core.options().Background;
	// alpha tested with the textures, the checker and the textures off (their stand-ins keep the alpha), then blended
	// the last step edits the alpha-tested material in place into a blended one (no new instance: the material's textures are
	// new objects of the same files)
	struct SStep
	{
		int Material;
		TTextureMode Textures;
		const char *Name;
		bool BlendInPlace;
	};
	const SStep steps[] = { { 0, TexturesShown, "outline_cut_out", false }, { 0, TexturesChecker, "outline_cut_out_checker", false },
		{ 0, TexturesOff, "outline_cut_out_off", false }, { 1, TexturesShown, "outline_blended_cut_out", false }, { 2, TexturesShown, "outline_user_color", false },
		{ 2, TexturesChecker, "outline_user_color_checker", false }, { 0, TexturesShown, "outline_cut_out_again", false },
		{ 0, TexturesShown, "outline_blended_in_place", true } };
	int assigned = 0;
	for (const SStep &step : steps)
	{
		SCOPED_TRACE(step.Name);
		if (step.Material != assigned)
		{
			QString assignError;
			ASSERT_TRUE(f.Document.scene()->assign(std::vector<quint32>(1, quad), materials[step.Material], -1, assignError)) << assignError.toStdString();
			assigned = step.Material;
		}
		if (step.BlendInPlace)
		{
			IMaterialEditTarget *target = f.Document.materials()->editTarget(materials[step.Material]);
			ASSERT_TRUE(target);
			target->requestEdit(CParamKey(P_bAlphaTest), CParamValue::fromBool(false), SInteraction::single());
			target->requestEdit(CParamKey(P_bAlphaBlend), CParamValue::fromBool(true), SInteraction::single());
			target->requestPreset(PresetAlpha, AlphaPresetBlend);
		}
		f.setOptions([&step](SViewportOptions &o) { o.Textures = step.Textures; });
		// the first frame after the change, and a frame after a swap of the buffers, on every driver (the legacy OpenGL driver
		// drew the coverage without its texture when the active stage it left had the material's texture: see
		// CDriverGL::activeFrameBufferObject)
		const auto check = [&](const char *which) {
			SCOPED_TRACE(which);
			NLMISC::CBitmap frame;
			ASSERT_TRUE(f.frame(frame));
			if (std::strcmp(which, "the first frame") == 0)
				f.save(frame, step.Name);
			// the drawn half: its left edge and the cut in the middle are outlined; the right edge of the quad, where nothing
			// is drawn, is not
			int leftEdge = 0, cutEdge = 0, rightEdge = 0;
			for (int x = topLeft.x() - 4; x <= topLeft.x() + 1; ++x)
				leftEdge += near(frame.getPixelColor(x, y), outline, 2) ? 1 : 0;
			for (int x = middle.x() - 1; x <= middle.x() + 4; ++x)
				cutEdge += near(frame.getPixelColor(x, y), outline, 2) ? 1 : 0;
			for (int x = bottomRight.x() - 3; x <= bottomRight.x() + 4; ++x)
				rightEdge += near(frame.getPixelColor(x, y), outline, 2) ? 1 : 0;
			const int inCut = (middle.x() + bottomRight.x()) / 2, inDrawn = (topLeft.x() + middle.x()) / 2;
			EXPECT_GE(leftEdge, 1);
			EXPECT_FALSE(near(frame.getPixelColor(inDrawn, y + 10), background, 3)) << "the drawn half";
			if (step.Material == 2)
			{
				// the mask is no cut: all of the quad is drawn and outlined
				EXPECT_EQ(cutEdge, 0) << "no outline at the edge of the user color mask";
				EXPECT_GE(rightEdge, 1) << "the right edge of the quad";
				EXPECT_FALSE(near(frame.getPixelColor(inCut, y + 10), background, 3)) << "the half under the mask is drawn";
				return;
			}
			EXPECT_GE(cutEdge, 1) << "the cut of the alpha is outlined";
			EXPECT_EQ(rightEdge, 0) << "the edge of the quad where its texture is cut out";
			// the cut-out half is not drawn, the other is
			EXPECT_TRUE(near(frame.getPixelColor(inCut, y + 10), background, 3)) << "the cut-out half";
		};
		check("the first frame");
		// as the view's timer draws: a frame and the swap of the buffers, then the frame looked at
		ASSERT_TRUE(f.Core.render(true));
		check("after a swap");
	}
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// The quad of theOutlineFollowsTheCutOutsOfATexture whose material exports its texture matrix with an offset of half the
/// texture: the halves drawn and cut out change places, and the outline follows the half that is drawn, not the coordinates
/// of the mesh.
void theOutlineFollowsTheTextureMatrix(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver);
	DISPLAY_OR_SKIP(f);
	ASSERT_TRUE(writePicture(f.Graphics + "/textures/half.png", 64, 64, QColor(240, 240, 240), true));
	f.texturesWritten();
	CMaterialParams moved = texturedParams("moved", "half.png");
	moved.bAlphaTest = true;
	moved.bExportTextureMatrix = true;
	moved.Slots[0].UOffset = 0.5f;
	moved.Slots[0].WrapU = true;
	NLMISC::CMatrix matrix;
	matrix.identity();
	const quint32 quad = f.Document.addNode("quad", buildQuadMesh(), matrix, std::vector<TMaterialId>(1, f.Document.addMaterial(moved)));
	f.Binding.setDocument(&f.Document);
	f.lookFromFront(1.6f);
	f.Binding.setOutlinedNodes(QVector<quint32>() << quad);
	const NLMISC::CRGBA outline = CViewportCore::outlineColour();
	const QPoint topLeft = f.pixelOf(NLMISC::CVector(-0.5f, 0.f, 0.5f)), bottomRight = f.pixelOf(NLMISC::CVector(0.5f, 0.f, -0.5f));
	const QPoint middle = f.pixelOf(NLMISC::CVector(0.f, 0.f, 0.f));
	const int y = middle.y();
	const NLMISC::CRGBA background = f.Core.options().Background;
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	f.save(frame, "outline_texture_matrix");
	// the right half is drawn now, the left one cut out: the right edge and the cut in the middle are outlined, the left edge
	// of the quad is not
	int leftEdge = 0, cutEdge = 0, rightEdge = 0;
	for (int x = topLeft.x() - 4; x <= topLeft.x() + 3; ++x)
		leftEdge += near(frame.getPixelColor(x, y), outline, 2) ? 1 : 0;
	for (int x = middle.x() - 4; x <= middle.x() + 1; ++x)
		cutEdge += near(frame.getPixelColor(x, y), outline, 2) ? 1 : 0;
	for (int x = bottomRight.x() - 1; x <= bottomRight.x() + 4; ++x)
		rightEdge += near(frame.getPixelColor(x, y), outline, 2) ? 1 : 0;
	const int inLeft = (topLeft.x() + middle.x()) / 2, inRight = (middle.x() + bottomRight.x()) / 2;
	ASSERT_TRUE(near(frame.getPixelColor(inLeft, y + 10), background, 3)) << "the texture matrix moves the cut-out half to the left";
	EXPECT_FALSE(near(frame.getPixelColor(inRight, y + 10), background, 3)) << "the drawn half";
	EXPECT_GE(rightEdge, 1) << "the right edge of the drawn half";
	EXPECT_GE(cutEdge, 1) << "the cut of the alpha";
	EXPECT_EQ(leftEdge, 0) << "the edge of the quad where its texture is cut out";
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

#ifdef NL_OS_WINDOWS

/// The pixels of a colour in the disk of a ball of the scene, as it is seen (a margin of a few pixels inside its edge).
int countInBall(CDisplayFixture &f, const NLMISC::CBitmap &frame, const NLMISC::CVector &centre, float radius, const NLMISC::CRGBA &colour)
{
	const QPoint middle = f.pixelOf(centre), side = f.pixelOf(centre + NLMISC::CVector(radius, 0.f, 0.f));
	const int r = side.x() - middle.x();
	return countInDisk(frame, QRect(middle.x() - r, middle.y() - r, 2 * r + 1, 2 * r + 1), 3, colour);
}

/// The places along a line of the scene, from 15 % to 85 % of it, where no pixel of a colour is within a pixel of it: the
/// gaps of an edge drawn there.
int gapsAlong(CDisplayFixture &f, const NLMISC::CBitmap &frame, const NLMISC::CVector &from, const NLMISC::CVector &to, const NLMISC::CRGBA &colour)
{
	const QPoint a = f.pixelOf(from), b = f.pixelOf(to);
	const int steps = std::max(std::abs(b.x() - a.x()), std::abs(b.y() - a.y()));
	int gaps = 0;
	for (int i = steps * 15 / 100; i <= steps * 85 / 100; ++i)
	{
		const int x = a.x() + (b.x() - a.x()) * i / std::max(steps, 1), y = a.y() + (b.y() - a.y()) * i / std::max(steps, 1);
		gaps += countColour(frame, QRect(x - 1, y - 1, 3, 3), colour, 6) == 0 ? 1 : 0;
	}
	return gaps;
}

/// An edge of a ball of the scene as it is seen: its ends in the frame, and the angles to the line of sight of the triangles
/// it belongs to (90 degrees face on, below 0 facing away).
struct SBallEdge
{
	QPoint A, B;
	float LeastAngle = 0.f, MostAngle = 0.f;
};

/// The edges of a ball of the scene (buildSphereMesh at a place).
std::vector<SBallEdge> ballEdges(CDisplayFixture &f, const NLMISC::CVector &centre, float radius, uint slices, uint stacks)
{
	SSphereGeometry ball;
	buildSphereGeometry(radius, slices, stacks, ball);
	const NLMISC::CVector eye = f.Core.navigation().getViewMatrix().getPos();
	std::map<std::pair<uint32, uint32>, std::vector<size_t>> triangles;
	const size_t count = ball.Indices.size() / 3;
	for (size_t t = 0; t < count; ++t)
	{
		for (uint k = 0; k < 3; ++k)
		{
			const uint32 a = ball.Indices[t * 3 + k], b = ball.Indices[t * 3 + (k + 1) % 3];
			triangles[std::make_pair(std::min(a, b), std::max(a, b))].push_back(t);
		}
	}
	const auto angleOf = [&](size_t t) {
		const NLMISC::CVector middle = (ball.Positions[ball.Indices[t * 3]] + ball.Positions[ball.Indices[t * 3 + 1]] + ball.Positions[ball.Indices[t * 3 + 2]]) / 3.f;
		const float sine = middle.normed() * (eye - (centre + middle)).normed();
		return asinf(std::max(-1.f, std::min(1.f, sine))) * 180.f / (float)NLMISC::Pi;
	};
	std::vector<SBallEdge> edges;
	for (const std::pair<const std::pair<uint32, uint32>, std::vector<size_t>> &edge : triangles)
	{
		SBallEdge seen;
		seen.A = f.pixelOf(centre + ball.Positions[edge.first.first]);
		seen.B = f.pixelOf(centre + ball.Positions[edge.first.second]);
		seen.LeastAngle = 90.f;
		seen.MostAngle = -90.f;
		for (size_t t : edge.second)
		{
			seen.LeastAngle = std::min(seen.LeastAngle, angleOf(t));
			seen.MostAngle = std::max(seen.MostAngle, angleOf(t));
		}
		edges.push_back(seen);
	}
	return edges;
}

/// The places along the edges whose triangles all face the camera at between minAngle and maxAngle degrees to the line of
/// sight (negative: facing away), from a quarter to three quarters of each, where no pixel of a colour is within a pixel.
/// checked counts the places looked at.
int gapsOnEdges(const std::vector<SBallEdge> &edges, const NLMISC::CBitmap &frame, const NLMISC::CRGBA &colour, float minAngle, float maxAngle, int &checked)
{
	int gaps = 0;
	checked = 0;
	for (const SBallEdge &edge : edges)
	{
		if (edge.LeastAngle < minAngle || edge.MostAngle >= maxAngle)
			continue;
		const int steps = std::max(std::abs(edge.B.x() - edge.A.x()), std::abs(edge.B.y() - edge.A.y()));
		for (int i = steps / 4; i <= steps * 3 / 4 && steps >= 4; ++i)
		{
			const int x = edge.A.x() + (edge.B.x() - edge.A.x()) * i / steps, y = edge.A.y() + (edge.B.y() - edge.A.y()) * i / steps;
			++checked;
			gaps += countColour(frame, QRect(x - 1, y - 1, 3, 3), colour, 6) == 0 ? 1 : 0;
		}
	}
	return gaps;
}

/// The pixels of a colour in an area farther than 2 pixels from every edge that has a triangle facing the camera more than
/// minAngle degrees: lines drawn where the ball has no edge (another matrix, other triangles).
int strayPixels(const std::vector<SBallEdge> &edges, const NLMISC::CBitmap &frame, const QRect &area, const NLMISC::CRGBA &colour, float minAngle)
{
	int stray = 0;
	for (int y = area.top(); y <= area.bottom(); ++y)
	{
		for (int x = area.left(); x <= area.right(); ++x)
		{
			if (!near(frame.getPixelColor(x, y), colour, 6))
				continue;
			bool onEdge = false;
			for (size_t e = 0; e < edges.size() && !onEdge; ++e)
			{
				const SBallEdge &edge = edges[e];
				if (edge.MostAngle < minAngle)
					continue;
				const float ax = (float)edge.A.x(), ay = (float)edge.A.y(), dx = (float)(edge.B.x() - edge.A.x()), dy = (float)(edge.B.y() - edge.A.y());
				const float length = dx * dx + dy * dy;
				const float t = length > 0.f ? std::max(0.f, std::min(1.f, (((float)x - ax) * dx + ((float)y - ay) * dy) / length)) : 0.f;
				const float px = ax + t * dx - (float)x, py = ay + t * dy - (float)y;
				onEdge = px * px + py * py <= 4.f;
			}
			stray += onEdge ? 0 : 1;
		}
	}
	return stray;
}

#endif

/// The edges over the surfaces hide behind them as the surfaces do, framed and close up: a wall hides the edges of a ball
/// half a metre behind it and of one 5 cm behind it, and shows its own; close up the camera is inside the scene (two balls
/// far at its sides), where the near plane is a hundredth of the distance to the target. The edges between the triangles
/// of a ball, which face the camera at every angle, are unbroken.
void theWireframeOverTheSurfacesHidesWhatIsBehind(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	NLMISC::CRGBA dark;
	{
		CDisplayFixture f(driver, 512);
		DISPLAY_OR_SKIP(f);
		const TMaterialId grey = f.Document.addMaterial(flatParams("grey", CColorF(0.6f, 0.6f, 0.6f)));
		NLMISC::CMatrix wall;
		wall.identity();
		wall.scale(3.f);
		// the wall spans -1.5 to 1.5 in x and z, at y = 0; its diagonal runs from (-1.5, 1.5) to (1.5, -1.5) in x and z
		f.Document.addNode("wall", buildQuadMesh(), wall, std::vector<TMaterialId>(1, grey));
		const float radius = 0.4f;
		const NLMISC::CVector farBall(0.7f, 0.5f + radius, 0.7f), nearBall(-0.7f, 0.05f + radius, -0.7f);
		NLMISC::CMatrix matrix;
		matrix.identity();
		matrix.setPos(farBall);
		f.Document.addNode("half a metre behind", buildSphereMesh(radius, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, grey));
		matrix.setPos(nearBall);
		f.Document.addNode("5 cm behind", buildSphereMesh(radius, 24, 12, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, grey));
		f.Binding.setDocument(&f.Document);
		f.setOptions([](SViewportOptions &o) { o.Surface = SurfaceShadedWire; });
		dark = CViewportCore::wireColour(f.Core.options().Background, true);
		const NLMISC::CVector diagonalFrom(-1.5f, 0.f, 1.5f), diagonalTo(1.5f, 0.f, -1.5f);
		const auto check = [&](const char *name) {
			SCOPED_TRACE(name);
			NLMISC::CBitmap frame;
			ASSERT_TRUE(f.frame(frame));
			f.save(frame, name);
			EXPECT_EQ(countInBall(f, frame, farBall, radius, dark), 0) << "the edges of the ball half a metre behind the wall";
			EXPECT_EQ(countInBall(f, frame, nearBall, radius, dark), 0) << "the edges of the ball 5 cm behind the wall";
			EXPECT_EQ(gapsAlong(f, frame, diagonalFrom, diagonalTo, dark), 0) << "the wall's own edge";
		};
		// framed from outside the scene
		f.lookFromFront(6.f);
		check("wire_framed");
		// close up: 3 m from the wall, the target a metre ahead, the camera inside the scene
		matrix.setPos(NLMISC::CVector(-25.f, 0.f, 0.f));
		f.Document.addNode("far left", buildSphereMesh(0.2f, 8, 4, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, grey));
		matrix.setPos(NLMISC::CVector(25.f, 0.f, 0.f));
		f.Document.addNode("far right", buildSphereMesh(0.2f, 8, 4, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, grey));
		f.Binding.setDocument(&f.Document);
		f.setOptions([](SViewportOptions &o) { o.Surface = SurfaceShadedWire; });
		f.lookFromFront(3.f, 1.f);
		EXPECT_LT(f.Core.frustum().Near, 0.02f) << "the near plane of a camera inside the scene";
		check("wire_close");
	}

	// a ball, whose triangles are seen at every angle to the line of sight: the edges between them are not broken by their
	// depth down to 10 degrees (with no offset about a sixth of their length is, face on too). One view at a time: the
	// Direct3D driver counts its index buffers for the whole process and stops at its release while another of its devices
	// holds some.
	CDisplayFixture g(driver, 512);
	DISPLAY_OR_SKIP(g);
	const TMaterialId round = g.Document.addMaterial(flatParams("grey", CColorF(0.6f, 0.6f, 0.6f)));
	NLMISC::CMatrix origin;
	origin.identity();
	g.Document.addNode("ball", buildSphereMesh(0.5f, 16, 8, testObjectMaterial()), origin, std::vector<TMaterialId>(1, round));
	g.Binding.setDocument(&g.Document);
	g.setOptions([](SViewportOptions &o) { o.Surface = SurfaceShadedWire; });
	g.lookFromFront(1.6f);
	NLMISC::CBitmap frame;
	ASSERT_TRUE(g.frame(frame));
	g.save(frame, "wire_grazing");
	int checked = 0;
	EXPECT_EQ(gapsOnEdges(ballEdges(g, NLMISC::CVector::Null, 0.5f, 16, 8), frame, dark, 10.f, 91.f, checked), 0) << "the edges between triangles seen at 10 degrees or more";
	EXPECT_GT(checked, 600);
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// The edges of the triangles over the surfaces and alone, where the ball's edges are: over the surfaces those of the faces
/// toward the camera, alone those facing away too; the faces still picked, the samples untouched.
void theWireframeShowsTheTriangles(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver, 512);
	DISPLAY_OR_SKIP(f);
	const TMaterialId grey = f.Document.addMaterial(flatParams("grey", CColorF(0.6f, 0.6f, 0.6f)));
	NLMISC::CMatrix matrix;
	matrix.identity();
	const quint32 ball = f.Document.addNode("ball", buildSphereMesh(0.5f, 16, 8, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, grey));
	f.Binding.setDocument(&f.Document);
	f.lookFromFront(2.f);
	const NLMISC::CRGBA background = f.Core.options().Background;
	const NLMISC::CRGBA surface(153, 153, 153);
	const NLMISC::CRGBA dark = CViewportCore::wireColour(background, true), light = CViewportCore::wireColour(background, false);
	const std::vector<SBallEdge> edges = ballEdges(f, NLMISC::CVector::Null, 0.5f, 16, 8);
	CSampleRenderer samples;
	samples.setDriver(f.Core.driver(), driver);
	NL3D::CMaterial previewed;
	QString error;
	ASSERT_TRUE(f.Document.materials()->previewMaterial(grey, previewed, error)) << error.toStdString();
	NLMISC::CBitmap sampleBefore, sampleAfter;
	std::string sampleError;
	ASSERT_TRUE(samples.render(previewed, 64, sampleBefore, sampleError)) << sampleError;

	NLMISC::CBitmap shaded, overlay, wire;
	ASSERT_TRUE(f.frame(shaded));
	const QRect box = drawnBox(shaded, background, QRect(0, 0, (int)f.Size, (int)f.Size));
	ASSERT_GT(box.width(), 150);
	EXPECT_EQ(countColour(shaded, box, dark, 6), 0);

	// over the surfaces: every edge of the faces toward the camera, nothing elsewhere (the faces at the back hidden)
	f.setOptions([](SViewportOptions &o) { o.Surface = SurfaceShadedWire; });
	ASSERT_TRUE(f.frame(overlay));
	f.save(overlay, "shaded_wire");
	int checked = 0;
	EXPECT_EQ(gapsOnEdges(edges, overlay, dark, 10.f, 91.f, checked), 0) << "the edges toward the camera";
	EXPECT_GT(checked, 300);
	EXPECT_EQ(strayPixels(edges, overlay, box, dark, 0.f), 0) << "edges where the ball has none toward the camera";
	EXPECT_GT(countColour(overlay, box, surface, 6), countColour(overlay, box, dark, 6)) << "and the surface between them";

	// alone: the edges of the faces facing away too, through the ball, and no surface
	f.setOptions([](SViewportOptions &o) { o.Surface = SurfaceWire; });
	ASSERT_TRUE(f.frame(wire));
	f.save(wire, "wire");
	EXPECT_EQ(gapsOnEdges(edges, wire, light, 10.f, 91.f, checked), 0) << "the edges toward the camera";
	EXPECT_EQ(gapsOnEdges(edges, wire, light, -91.f, -10.f, checked), 0) << "the edges of the faces facing away";
	EXPECT_GT(checked, 200);
	EXPECT_EQ(strayPixels(edges, wire, box, light, -91.f), 0) << "edges where the ball has none";
	// the edges over the surfaces on the very pixels of the same edges alone: the nearer frustum moves no point on the
	// screen (a frustum made larger in x and y by its half percent would move the edges at the ball's rim by a pixel)
	int overlayEdge = 0, elsewhere = 0;
	for (int py = box.top(); py <= box.bottom(); ++py)
	{
		for (int px = box.left(); px <= box.right(); ++px)
		{
			if (!near(overlay.getPixelColor(px, py), dark, 6))
				continue;
			++overlayEdge;
			elsewhere += near(wire.getPixelColor(px, py), light, 6) ? 0 : 1;
		}
	}
	std::cout << "[ EDGES    ] " << viewportDriverName(driver) << ": " << overlayEdge << " pixels of edges over the surfaces, " << elsewhere
	          << " not on an edge drawn alone" << std::endl;
	EXPECT_LE(elsewhere, overlayEdge / 100) << "the edges over the surfaces where the edges alone are";
	EXPECT_EQ(countColour(wire, box, surface, 6), 0) << "no surface";
	EXPECT_GT(countColour(wire, box, background, 3), countColour(wire, box, light, 6)) << "the background between the edges";

	// the faces are picked as in the shaded view
	const QPoint centre = f.pixelOf(NLMISC::CVector::Null);
	quint32 node = 0;
	uint index = 0;
	TMaterialId material = 0;
	EXPECT_TRUE(f.Binding.pickPlace(centre.x(), centre.y(), node, index, material));
	EXPECT_EQ(node, ball);
	EXPECT_EQ(material, grey);
	// the next frame is the wireframe again (the pick drew its own frame)
	NLMISC::CBitmap again;
	ASSERT_TRUE(f.frame(again));
	EXPECT_EQ(countColour(again, box, light, 6), countColour(wire, box, light, 6));

	// a sample drawn after the wireframe is the same (the driver is back to filled polygons)
	ASSERT_TRUE(samples.render(previewed, 64, sampleAfter, sampleError)) << sampleError;
	EXPECT_TRUE(samePixels(sampleBefore, sampleAfter)) << "the samples are not drawn as lines";
	EXPECT_FALSE(f.Document.isDirty());
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

#ifdef NL_OS_WINDOWS

/// Whether the quad of buildQuadMesh, seen from the front, shows a checker of across x down cells (u to the right, v down):
/// the mean colour around the centre of each cell (a box of a quarter of the cell: the two tones of the texels averaged),
/// the light cells a fifth lighter than the dark ones beside them in the same row, the cell at the top left light, and each
/// cell of another colour than the one below it (the checker darkens toward the bottom, so on a texture of two cells down
/// the two differ in hue more than in lightness). why says what is not so.
bool showsCells(CDisplayFixture &f, const NLMISC::CBitmap &frame, int across, int down, std::string &why)
{
	std::vector<NLMISC::CRGBA> means;
	const QPoint topLeft = f.pixelOf(NLMISC::CVector(-0.5f, 0.f, 0.5f)), bottomRight = f.pixelOf(NLMISC::CVector(0.5f, 0.f, -0.5f));
	const int half = std::max(2, std::min((bottomRight.x() - topLeft.x()) / across, (bottomRight.y() - topLeft.y()) / down) / 8);
	for (int j = 0; j < down; ++j)
	{
		for (int i = 0; i < across; ++i)
		{
			const QPoint centre = f.pixelOf(NLMISC::CVector(-0.5f + ((float)i + 0.5f) / (float)across, 0.f, 0.5f - ((float)j + 0.5f) / (float)down));
			int sum[3] = { 0, 0, 0 }, n = 0;
			for (int y = centre.y() - half; y <= centre.y() + half; ++y)
			{
				for (int x = centre.x() - half; x <= centre.x() + half; ++x, ++n)
				{
					const NLMISC::CRGBA c = frame.getPixelColor(x, y);
					sum[0] += c.R;
					sum[1] += c.G;
					sum[2] += c.B;
				}
			}
			means.push_back(NLMISC::CRGBA((uint8)(sum[0] / n), (uint8)(sum[1] / n), (uint8)(sum[2] / n)));
		}
	}
	const auto name = [](int i, int j, const NLMISC::CRGBA &c) { return QString("cell %1,%2 (%3, %4, %5)").arg(i).arg(j).arg(c.R).arg(c.G).arg(c.B); };
	for (int j = 0; j < down; ++j)
	{
		for (int i = 0; i < across; ++i)
		{
			const NLMISC::CRGBA here = means[j * across + i];
			if (i + 1 < across)
			{
				const NLMISC::CRGBA right = means[j * across + i + 1];
				const bool light = ((i + j) & 1) == 0;
				if (light ? luminance(here) * 5 < luminance(right) * 6 : luminance(right) * 5 < luminance(here) * 6)
				{
					why = (name(i, j, here) + (light ? " is not lighter than " : " is not darker than ") + name(i + 1, j, right)).toStdString();
					return false;
				}
			}
			if (j + 1 < down)
			{
				const NLMISC::CRGBA below = means[(j + 1) * across + i];
				if (std::abs((int)here.R - below.R) + std::abs((int)here.G - below.G) + std::abs((int)here.B - below.B) < 40)
				{
					why = (name(i, j, here) + " has the colour of " + name(i, j + 1, below)).toStdString();
					return false;
				}
			}
		}
	}
	return true;
}

#endif

/// A quad mapped once with a texture: the checker's cells across it follow the size of the texture, square in texels; the
/// textures off show the material's colour; the document and the samples are untouched.
void theCheckerHasTheSizeOfTheTexture(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver);
	DISPLAY_OR_SKIP(f);
	ASSERT_TRUE(writePicture(f.Graphics + "/textures/wide.png", 256, 128, QColor(40, 160, 40)));
	ASSERT_TRUE(writePicture(f.Graphics + "/textures/small.png", 128, 128, QColor(40, 160, 40)));
	f.texturesWritten();
	CMaterialParams wideParams = texturedParams("wide", "wide.png");
	wideParams.cDiffuse = CColorF(0.9f, 0.7f, 0.3f);
	const TMaterialId wide = f.Document.addMaterial(wideParams);
	const TMaterialId small = f.Document.addMaterial(texturedParams("small", "small.png"));
	NLMISC::CMatrix matrix;
	matrix.identity();
	const quint32 quad = f.Document.addNode("quad", buildQuadMesh(), matrix, std::vector<TMaterialId>(1, wide));
	f.Binding.setDocument(&f.Document);
	// the quad about 200 pixels across
	f.lookFromFront(1.1f);
	const int undoSteps = f.Document.undoStack()->count();
	const QPoint topLeft = f.pixelOf(NLMISC::CVector(-0.5f, 0.f, 0.5f)), bottomRight = f.pixelOf(NLMISC::CVector(0.5f, 0.f, -0.5f));
	ASSERT_GT(bottomRight.x() - topLeft.x(), 150);
	const int inset = 6;
	const int y = (topLeft.y() + bottomRight.y()) / 2;
	const QPoint rowFrom(topLeft.x() + inset, y + 12), rowTo(bottomRight.x() - inset, y + 12);

	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	std::string why;
	EXPECT_FALSE(showsCells(f, frame, 4, 2, why)) << "the texture itself, one colour";

	f.setOptions([](SViewportOptions &o) { o.Textures = TexturesChecker; });
	EXPECT_EQ(f.Binding.shownTextures(), TexturesChecker);
	NL3D::CMeshBaseInstance *instance = f.meshOf(quad);
	ASSERT_TRUE(instance);
	const CCheckerTexture *checker = dynamic_cast<const CCheckerTexture *>(instance->Materials[0].getTexture(0));
	ASSERT_TRUE(checker);
	EXPECT_EQ(checker->checkerWidth(), 256u);
	EXPECT_EQ(checker->checkerHeight(), 128u);
	ASSERT_TRUE(f.frame(frame));
	f.save(frame, "checker_256x128");
	// 256 texels across: four cells; 128 down: two cells, the light one at the top left
	EXPECT_TRUE(showsCells(f, frame, 4, 2, why)) << why;
	EXPECT_FALSE(showsCells(f, frame, 2, 2, why)) << "not the cells of a texture of another size";
	// the 128 texture on the same quad: two cells across
	QString assignError;
	ASSERT_TRUE(f.Document.scene()->assign(std::vector<quint32>(1, quad), small, -1, assignError)) << assignError.toStdString();
	ASSERT_TRUE(f.frame(frame));
	f.save(frame, "checker_128x128");
	EXPECT_TRUE(showsCells(f, frame, 2, 2, why)) << why;
	EXPECT_FALSE(showsCells(f, frame, 4, 2, why)) << "not the cells of the other texture";
	// the corners in their colours (a white material): orange at the top left, magenta at the top right, blue at the bottom
	// left, green at the bottom right, so a checker mirrored, flipped or turned fails
	const auto cornerColour = [&f, &frame](float u, float v) {
		const QPoint at = f.pixelOf(NLMISC::CVector(-0.5f + u, 0.f, 0.5f - v));
		int sum[3] = { 0, 0, 0 }, n = 0;
		for (int dy = -3; dy <= 3; ++dy)
		{
			for (int dx = -3; dx <= 3; ++dx, ++n)
			{
				const NLMISC::CRGBA c = frame.getPixelColor(at.x() + dx, at.y() + dy);
				sum[0] += c.R;
				sum[1] += c.G;
				sum[2] += c.B;
			}
		}
		return NLMISC::CRGBA((uint8)(sum[0] / n), (uint8)(sum[1] / n), (uint8)(sum[2] / n));
	};
	const NLMISC::CRGBA topLeftColour = cornerColour(0.08f, 0.08f), topRightColour = cornerColour(0.92f, 0.08f);
	const NLMISC::CRGBA bottomLeftColour = cornerColour(0.08f, 0.92f), bottomRightColour = cornerColour(0.92f, 0.92f);
	EXPECT_GT(topLeftColour.R, topLeftColour.B + 60) << "orange at the top left";
	EXPECT_GT(topLeftColour.G, topLeftColour.B) << "orange at the top left";
	EXPECT_GT(topRightColour.B, topRightColour.G + 60) << "magenta at the top right";
	EXPECT_GT(topRightColour.R, topRightColour.G + 60) << "magenta at the top right";
	EXPECT_GT(bottomLeftColour.B, bottomLeftColour.R + 30) << "blue at the bottom left";
	EXPECT_GT(bottomRightColour.G, bottomRightColour.R + 40) << "green at the bottom right";
	EXPECT_GT(bottomRightColour.G, bottomRightColour.B + 40) << "green at the bottom right";
	f.Document.undoStack()->undo();

	// the textures off: the material's colour alone, all over the quad
	f.setOptions([](SViewportOptions &o) { o.Textures = TexturesOff; });
	ASSERT_TRUE(f.frame(frame));
	f.save(frame, "textures_off");
	const NLMISC::CRGBA colour(230, 179, 77);
	EXPECT_GT(countColour(frame, QRect(rowFrom, QPoint(rowTo.x(), rowTo.y() + 20)), colour, 6), (rowTo.x() - rowFrom.x()) * 20);

	// back: the texture
	f.setOptions([](SViewportOptions &o) { o.Textures = TexturesShown; });
	ASSERT_TRUE(f.frame(frame));
	EXPECT_TRUE(dynamic_cast<const CPreviewTextureFile *>(f.meshOf(quad)->Materials[0].getTexture(0)));
	EXPECT_EQ(f.Document.undoStack()->count(), undoSteps + 1) << "only the assignment of the test";
	// the material the samples are drawn from has its file whatever the switch says
	f.setOptions([](SViewportOptions &o) { o.Textures = TexturesChecker; });
	NL3D::CMaterial previewed;
	QString error;
	ASSERT_TRUE(f.Document.materials()->previewMaterial(wide, previewed, error));
	EXPECT_TRUE(dynamic_cast<const CPreviewTextureFile *>(previewed.getTexture(0)));
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// Many nodes, all of them or one of them outlined: the frame stays in the same order of time.
void manyNodesOutlined(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver);
	DISPLAY_OR_SKIP(f);
	const TMaterialId grey = f.Document.addMaterial(flatParams("grey", CColorF(0.5f, 0.5f, 0.5f)));
	QVector<quint32> nodes;
	const int side = 40;
	for (int i = 0; i < side * side; ++i)
	{
		NLMISC::CMatrix matrix;
		matrix.identity();
		matrix.setPos(NLMISC::CVector((float)(i % side) - side / 2.f, 0.f, (float)(i / side) - side / 2.f));
		nodes << f.Document.addNode(QString("ball%1").arg(i), buildSphereMesh(0.3f, 10, 5, testObjectMaterial()), matrix, std::vector<TMaterialId>(1, grey));
	}
	f.Binding.setDocument(&f.Document);
	f.lookFromFront(60.f);
	NLMISC::CBitmap frame;
	// the fastest of a few frames: the machine may be busy with something else for some of them
	const auto timeFrames = [&f, &frame]() {
		f.frame(frame);
		double best = 1e9;
		for (int i = 0; i < 8; ++i)
		{
			QElapsedTimer clock;
			clock.start();
			f.frame(frame);
			best = std::min(best, (double)clock.nsecsElapsed() / 1e6);
		}
		return best;
	};
	const double plain = timeFrames();
	f.Binding.setOutlinedNodes(nodes);
	const double all = timeFrames();
	EXPECT_EQ(f.Core.outlinedInLastFrame(), (uint)nodes.size());
	f.save(frame, "outline_1600_nodes");
	f.Binding.setOutlinedNodes(QVector<quint32>() << nodes[side * side / 2]);
	const double one = timeFrames();
	std::cout << "[ TIMING   ] " << viewportDriverName(driver) << ": " << nodes.size() << " nodes, a frame " << plain << " ms, all outlined " << all
	          << " ms, one outlined " << one << " ms" << std::endl;
	// the outline draws the outlined nodes once more and a few quads
	EXPECT_LT(all, plain * 3.0 + 25.0);
	EXPECT_LT(one, plain * 3.0 + 25.0);
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

} // namespace

TEST(CUTMtledDisplay, outlineLegacyOpenGl) { theOutlineGoesAroundTheSelectedNodes(ViewportOpenGl); }
TEST(CUTMtledDisplay, outlineOpenGl3) { theOutlineGoesAroundTheSelectedNodes(ViewportOpenGl3); }
TEST(CUTMtledDisplay, outlineDirect3d) { theOutlineGoesAroundTheSelectedNodes(ViewportDirect3d); }
TEST(CUTMtledDisplay, outlineOffCentreLegacyOpenGl) { theOutlineIsAroundItsOwnNode(ViewportOpenGl); }
TEST(CUTMtledDisplay, outlineOffCentreOpenGl3) { theOutlineIsAroundItsOwnNode(ViewportOpenGl3); }
TEST(CUTMtledDisplay, outlineOffCentreDirect3d) { theOutlineIsAroundItsOwnNode(ViewportDirect3d); }
TEST(CUTMtledDisplay, outlineCutOutLegacyOpenGl) { theOutlineFollowsTheCutOutsOfATexture(ViewportOpenGl); }
TEST(CUTMtledDisplay, outlineCutOutOpenGl3) { theOutlineFollowsTheCutOutsOfATexture(ViewportOpenGl3); }
TEST(CUTMtledDisplay, outlineCutOutDirect3d) { theOutlineFollowsTheCutOutsOfATexture(ViewportDirect3d); }
TEST(CUTMtledDisplay, outlineTextureMatrixLegacyOpenGl) { theOutlineFollowsTheTextureMatrix(ViewportOpenGl); }
TEST(CUTMtledDisplay, outlineTextureMatrixOpenGl3) { theOutlineFollowsTheTextureMatrix(ViewportOpenGl3); }
TEST(CUTMtledDisplay, outlineTextureMatrixDirect3d) { theOutlineFollowsTheTextureMatrix(ViewportDirect3d); }
TEST(CUTMtledDisplay, wireframeLegacyOpenGl) { theWireframeShowsTheTriangles(ViewportOpenGl); }
TEST(CUTMtledDisplay, wireframeOpenGl3) { theWireframeShowsTheTriangles(ViewportOpenGl3); }
TEST(CUTMtledDisplay, wireframeDirect3d) { theWireframeShowsTheTriangles(ViewportDirect3d); }
TEST(CUTMtledDisplay, wireframeDepthLegacyOpenGl) { theWireframeOverTheSurfacesHidesWhatIsBehind(ViewportOpenGl); }
TEST(CUTMtledDisplay, wireframeDepthOpenGl3) { theWireframeOverTheSurfacesHidesWhatIsBehind(ViewportOpenGl3); }
TEST(CUTMtledDisplay, wireframeDepthDirect3d) { theWireframeOverTheSurfacesHidesWhatIsBehind(ViewportDirect3d); }
TEST(CUTMtledDisplay, checkerLegacyOpenGl) { theCheckerHasTheSizeOfTheTexture(ViewportOpenGl); }
TEST(CUTMtledDisplay, checkerOpenGl3) { theCheckerHasTheSizeOfTheTexture(ViewportOpenGl3); }
TEST(CUTMtledDisplay, checkerDirect3d) { theCheckerHasTheSizeOfTheTexture(ViewportDirect3d); }
TEST(CUTMtledDisplay, manyNodesOutlinedLegacyOpenGl) { manyNodesOutlined(ViewportOpenGl); }
TEST(CUTMtledDisplay, manyNodesOutlinedOpenGl3) { manyNodesOutlined(ViewportOpenGl3); }
TEST(CUTMtledDisplay, manyNodesOutlinedDirect3d) { manyNodesOutlined(ViewportDirect3d); }

// ---------------------------------------------------------------------------------------------
// The review pictures on files of the graphics checkout: every display mode with selected nodes outlined

namespace {

QString reviewDisplayDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_APP_OUTPUT) + "/display";
	QDir().mkpath(dir);
	return dir;
}

/// The nodes of the shown model that draw, in the order of the file.
std::vector<quint32> drawingNodes(CEditorFixture &f)
{
	std::vector<quint32> nodes;
	NLMTLDOC::CDocument *doc = f.document();
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		// the nodes the view draws when it shows the exported shapes
		const NLMTLDOC::SSceneNode *node = doc->sceneNode(id);
		bool draws = false;
		for (size_t s = 0; node && s < node->Shapes.size() && !draws; ++s)
			draws = doc->shapes()[node->Shapes[s]].Role == NLMTLDOC::ShapeExported;
		if (draws)
			nodes.push_back((quint32)id);
	}
	return nodes;
}

/// The model with some of its nodes selected (the outline) in each display mode, the view's frame alone, and the whole
/// window once.
void reviewDisplay(const QString &file, const QString &name, const std::vector<int> &selected, bool inside = false)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	const std::vector<quint32> nodes = drawingNodes(f);
	ASSERT_FALSE(nodes.empty());
	std::vector<quint32> selection;
	for (int index : selected)
		selection.push_back(nodes[std::min((size_t)index, nodes.size() - 1)]);
	CMainWindow *window = f.window();
	f.controller()->selectNodes(selection);
	f.settle(300);
	const SViewportOptions start = window->viewportOptions();
	for (int t = 0; t < TextureModeCount; ++t)
	{
		for (int s = 0; s < SurfaceModeCount; ++s)
		{
			SViewportOptions options = start;
			options.Surface = (TSurfaceMode)s;
			options.Textures = (TTextureMode)t;
			window->setViewportOptions(options);
			f.settle(150);
			const QImage frame = f.frame();
			ASSERT_FALSE(frame.isNull());
			EXPECT_GT(window->viewport()->core().outlinedInLastFrame(), 0u) << "the selection is outlined";
			EXPECT_TRUE(frame.save(QString("%1/%2_%3_%4.png").arg(reviewDisplayDir(), name, QString::fromLatin1(surfaceModeName((TSurfaceMode)s)), QString::fromLatin1(textureModeName((TTextureMode)t)))));
		}
	}
	SViewportOptions options = start;
	options.Outline = false;
	window->setViewportOptions(options);
	f.settle(150);
	EXPECT_TRUE(f.frame().save(QString("%1/%2_no_outline.png").arg(reviewDisplayDir(), name)));
	options = start;
	options.Surface = SurfaceShadedWire;
	options.Textures = TexturesChecker;
	window->setViewportOptions(options);
	f.settle(150);
	EXPECT_TRUE(window->grabWindow().save(QString("%1/%2_window.png").arg(reviewDisplayDir(), name)));
	// close up on the selection (Frame Selection), the edges over the surfaces and the checker
	window->frameSelectionAction()->trigger();
	f.settle(150);
	EXPECT_TRUE(f.frame().save(QString("%1/%2_close_shaded_wire_checker.png").arg(reviewDisplayDir(), name)));
	options.Textures = TexturesShown;
	window->setViewportOptions(options);
	f.settle(150);
	EXPECT_TRUE(f.frame().save(QString("%1/%2_close_shaded_wire_textured.png").arg(reviewDisplayDir(), name)));
	if (inside)
	{
		// inside the building at the height of the eyes, looking along +Y, the target a metre ahead
		CViewportCore &core = window->viewport()->core();
		NLMISC::CAABBox box;
		ASSERT_TRUE(core.sceneBounds(box));
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setRot(NLMISC::CVector::I, NLMISC::CVector::J, NLMISC::CVector::K, true);
		const NLMISC::CVector eye(box.getCenter().x, box.getCenter().y, box.getMin().z + 1.6f);
		camera.setPos(eye);
		core.navigation().setMatrix(camera);
		core.navigation().setTarget(eye + NLMISC::CVector::J);
		f.settle(150);
		EXPECT_TRUE(f.frame().save(QString("%1/%2_inside_shaded_wire_textured.png").arg(reviewDisplayDir(), name)));
		options.Surface = SurfaceShaded;
		window->setViewportOptions(options);
		f.settle(150);
		EXPECT_TRUE(f.frame().save(QString("%1/%2_inside_shaded_textured.png").arg(reviewDisplayDir(), name)));
	}
	EXPECT_FALSE(f.active()->isDirty()) << "no display mode is an edit";
	window->setViewportOptions(start);
}

} // namespace

TEST(CUTMtledReviewDisplay, building)
{
	reviewDisplay(NLMTLCORPUS::Building, "building", std::vector<int>(1, 0), true);
}

// The view filter in the window (the Show button of the toolbar, View > Show), on a character whose face is flagged
// not to export: the view draws the face, picks and frames it only with Other Shapes checked; the Scene panel gives
// its node an eye and a place in Meshes Only only then; the two presets at the foot of the menu; the settings keep
// the choice; nothing of it is an edit, and nothing is loaded again
TEST(CUTMtledReviewDisplay, theViewFilterShowsTheOtherShapes)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/agents/actors/male/fy_hom_armor00.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	CScenePanel *panel = window->scenePanel();
	quint32 face = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Name == "FY_HOM_visage")
			face = (quint32)id;
	ASSERT_NE(0u, face) << "the character has no node FY_HOM_visage";
	ASSERT_NE(0u, doc->sceneNode(face)->Export & NLMTLDOC::ExportFlaggedOff);
	const QVector<quint32> views = scene->viewNodes(face, false);
	ASSERT_EQ(1, views.size()) << "the face has a shape of its own for the view";

	// Exported: as the game draws it, without the face
	EXPECT_EQ(ShowExportedOnly, window->viewportOptions().Shown);
	EXPECT_TRUE(window->showAction(ShowExported)->isChecked());
	EXPECT_FALSE(window->showAction(ShowOther)->isChecked());
	EXPECT_EQ(window->showButton()->menu(), window->showMenu()) << "the checks are under the Show button of the toolbar";
	EXPECT_EQ(QString("Show: Exported"), window->showButton()->text());
	EXPECT_TRUE(window->showAction(ShowOther)->text().contains("(")) << "the entry of a category the scene has nodes of carries their number: "
	                                                                 << window->showAction(ShowOther)->text().toStdString();
	// a category the open file holds nothing of says so, in its entry and at the end of its tooltip
	EXPECT_TRUE(window->showAction(ShowPacs)->text().endsWith("\t(none)")) << "the character has no PACS primitive: "
	                                                                       << window->showAction(ShowPacs)->text().toStdString();
	EXPECT_TRUE(window->showAction(ShowPacs)->toolTip().endsWith(". The open file has none.")) << window->showAction(ShowPacs)->toolTip().toStdString();
	EXPECT_TRUE(window->showAction(ShowPacs)->isEnabled()) << "no entry is disabled: the filter holds for the next file";
	EXPECT_FALSE(window->showAction(ShowOther)->toolTip().contains("has none")) << window->showAction(ShowOther)->toolTip().toStdString();
	// every entry of the menu has a key of its own: a key two entries share would only move between them
	{
		QStringList keys;
		for (QAction *action : window->showMenu()->actions())
		{
			if (action->isSeparator())
				continue;
			const int at = action->text().indexOf('&');
			ASSERT_GE(at, 0) << action->text().toStdString();
			const QString key = action->text().mid(at + 1, 1).toLower();
			EXPECT_FALSE(keys.contains(key)) << "two entries of the Show menu have the key " << key.toStdString() << ": " << action->text().toStdString();
			keys << key;
		}
		EXPECT_EQ(ShowCategoryCount + 2, (int)keys.size());
	}
	EXPECT_FALSE(binding->isNodeDrawn(views[0]));
	const QModelIndex row = panel->model()->indexOfNode(face);
	ASSERT_TRUE(row.isValid());
	const QModelIndex eye = row.sibling(row.row(), CSceneTreeModel::ColumnShown);
	EXPECT_FALSE(eye.data(CSceneTreeModel::DrawsRole).toBool()) << "a node the view leaves out has no eye";
	f.settle(300);
	const QImage exported = f.frame();
	ASSERT_FALSE(exported.isNull());
	EXPECT_TRUE(exported.save(QString("%1/show_exported.png").arg(reviewDisplayDir())));
	NLMISC::CAABBox exportedBox;
	ASSERT_TRUE(window->viewport()->core().sceneBounds(exportedBox));
	const bool dirty = doc->isDirty();
	QUndoStack *undo = doc->undoStack();
	const int undoSteps = undo->count();
	const std::vector<NLMTLDOC::SDocShape> shapesBefore = doc->shapes();
	panel->setMeshesOnly(true);
	const int rowsExported = panel->model()->rowsShown();
	EXPECT_FALSE(panel->model()->indexOfNode(face).isValid()) << "Meshes Only lists the nodes that draw";

	// Other shapes, by its check under the Show button: the face is drawn, with its eye, and the camera stays
	const NLMISC::CVector camera = window->viewport()->core().navigation().getViewMatrix().getPos();
	window->showAction(ShowOther)->trigger();
	EXPECT_EQ(ShowExportedOnly | showBit(ShowOther), window->viewportOptions().Shown);
	// (the exported shapes, the particle systems, the landscape zones and the other shapes)
	EXPECT_EQ(QString("Show: 4 of %1").arg((int)ShowCategoryCount), window->showButton()->text());
	EXPECT_EQ(window->viewportOptions().Shown, binding->shown()) << "the view follows at once";
	EXPECT_TRUE(binding->isNodeDrawn(views[0]));
	EXPECT_GT(panel->model()->rowsShown(), rowsExported);
	EXPECT_TRUE(panel->model()->indexOfNode(face).isValid());
	panel->setMeshesOnly(false);
	const QModelIndex rowNow = panel->model()->indexOfNode(face);
	EXPECT_TRUE(rowNow.sibling(rowNow.row(), CSceneTreeModel::ColumnShown).data(CSceneTreeModel::DrawsRole).toBool());
	EXPECT_TRUE(camera == window->viewport()->core().navigation().getViewMatrix().getPos());
	f.settle(300);
	const QImage everything = f.frame();
	ASSERT_FALSE(everything.isNull());
	EXPECT_TRUE(everything.save(QString("%1/show_everything.png").arg(reviewDisplayDir())));
	EXPECT_FALSE(everything == exported) << "the face shows";
	// the face is selected, outlined and framed as any node
	f.controller()->selectNodes(std::vector<quint32>(1, face));
	f.settle(300);
	f.frame();
	EXPECT_GT(window->viewport()->core().outlinedInLastFrame(), 0u);
	EXPECT_TRUE(f.controller()->frameSelection(&error)) << error.toStdString();
	// no edit, no load: the document is the one it was
	EXPECT_EQ(dirty, doc->isDirty());
	EXPECT_EQ(undoSteps, undo->count());
	EXPECT_EQ(doc, f.document());
	ASSERT_EQ(shapesBefore.size(), doc->shapes().size());
	for (size_t s = 0; s < shapesBefore.size(); ++s)
		EXPECT_EQ(shapesBefore[s].Revision, doc->shapes()[s].Revision);
	EXPECT_EQ(ShowExportedOnly | showBit(ShowOther), f.settings().viewportOptions().Shown) << "the settings keep it";

	// the two presets at the foot of the menu: everything, and back to the exported shapes alone
	window->showEverythingAction()->trigger();
	EXPECT_EQ(ShowEverything, window->viewportOptions().Shown);
	EXPECT_EQ(QString("Show: Everything"), window->showButton()->text());
	for (int i = 0; i < ShowCategoryCount; ++i)
		EXPECT_TRUE(window->showAction((TShowCategory)i)->isChecked() && window->showAction((TShowCategory)i)->isEnabled());
	EXPECT_TRUE(binding->isNodeDrawn(views[0]));
	window->showExportedOnlyAction()->trigger();
	EXPECT_FALSE(window->showAction(ShowOther)->isChecked());
	EXPECT_EQ(QString("Show: Exported"), window->showButton()->text());
	EXPECT_FALSE(binding->isNodeDrawn(views[0]));
	f.settle(300);
	f.frame();
	EXPECT_EQ(0u, window->viewport()->core().outlinedInLastFrame()) << "a node the view leaves out has no outline";
	EXPECT_FALSE(f.controller()->frameSelection(&error)) << "nor a place to frame";
	EXPECT_EQ(ShowExportedOnly, f.settings().viewportOptions().Shown);
}

// Everything is the scene as the modelling program shows it: a node the file itself hides starts hidden when it is one the export
// writes no shape of (the labels and the frames of an animation scene), with its eye off, and its eye shows it; a
// node the export writes is shown whether the file hides it or not
TEST(CUTMtledReviewDisplay, whatTheFileHidesStartsHidden)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/zorai/agents/actors/male/animation/anims/zo_hom_assi_loop.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	CScenePanel *panel = window->scenePanel();
	window->showEverythingAction()->trigger();
	ASSERT_EQ(ShowEverything, binding->shown());
	int hiddenViewOnly = 0, shownViewOnly = 0, exported = 0;
	quint32 one = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
		const QVector<quint32> views = scene->viewNodes((quint32)id, false);
		if (views.isEmpty() || !scene->nodeDraws((quint32)id, ShowEverything))
			continue;
		const bool viewOnly = !scene->nodeDraws((quint32)id, ShowExportedOnly);
		if (viewOnly && n->Hidden)
		{
			++hiddenViewOnly;
			one = (quint32)id;
			for (quint32 view : views)
				EXPECT_FALSE(binding->isNodeDrawn(view)) << n->Name.toStdString();
			EXPECT_FALSE(f.controller()->isNodeShown((quint32)id)) << n->Name.toStdString();
			const QModelIndex row = panel->model()->indexOfNode((quint32)id);
			ASSERT_TRUE(row.isValid());
			const QModelIndex eye = row.sibling(row.row(), CSceneTreeModel::ColumnShown);
			EXPECT_TRUE(eye.data(CSceneTreeModel::DrawsRole).toBool()) << n->Name.toStdString() << ": it has an eye";
			EXPECT_FALSE(eye.data(CSceneTreeModel::ShownRole).toBool()) << n->Name.toStdString() << ": the eye is off";
		}
		else
		{
			if (viewOnly)
				++shownViewOnly;
			else
				++exported;
			bool drawn = false;
			for (quint32 view : views)
				drawn = drawn || binding->isNodeDrawn(view);
			EXPECT_TRUE(drawn) << n->Name.toStdString() << (n->Hidden ? " (an exported node the file hides)" : "");
		}
	}
	EXPECT_GT(hiddenViewOnly, 0) << "the scene has no hidden node that the export does not write";
	EXPECT_GT(shownViewOnly, 0);
	std::cout << hiddenViewOnly << " nodes start hidden, " << shownViewOnly << " others of the view alone, " << exported << " exported" << std::endl;
	// the entries of the Show menu say how many of their nodes the file hides, and where they are shown again: a checked
	// category can show fewer nodes than it counts
	{
		uint others = 0, othersHidden = 0;
		for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		{
			if (!(scene->nodeShowCategories((quint32)id) & showBit(ShowOther)))
				continue;
			++others;
			othersHidden += (scene->nodeStartsHiddenCategories((quint32)id) & showBit(ShowOther)) ? 1 : 0;
		}
		ASSERT_GT(othersHidden, 0u);
		EXPECT_EQ(QString("&Other Shapes\t(%1, %2 hidden in the file)").arg(others).arg(othersHidden), window->showAction(ShowOther)->text());
		EXPECT_TRUE(window->showAction(ShowOther)->toolTip().contains(QString("%1 of these %2 are hidden in the file").arg(othersHidden).arg(others)))
		    << window->showAction(ShowOther)->toolTip().toStdString();
		EXPECT_TRUE(window->showAction(ShowOther)->toolTip().contains("Show All in the View")) << window->showAction(ShowOther)->toolTip().toStdString();
		EXPECT_FALSE(window->showAction(ShowExported)->text().contains("hidden")) << "an exported shape is shown whether the file hides it or not";
		// (the entry of the exported shapes says nothing of hidden nodes: what it says of itself, and, of a file without an
		// exported shape, that it has none)
		const QString exportedToolTip = QString::fromLatin1(showCategoryToolTip(ShowExported));
		EXPECT_EQ(exported == 0 ? exportedToolTip + ". The open file has none." : exportedToolTip, window->showAction(ShowExported)->toolTip());
		EXPECT_EQ(exported == 0, window->showAction(ShowExported)->text().endsWith("\t(none)")) << window->showAction(ShowExported)->text().toStdString();
	}
	// the eye shows one
	ASSERT_NE(0u, one);
	f.controller()->setNodesShown(std::vector<quint32>(1, one), true);
	for (quint32 view : scene->viewNodes(one, false))
		EXPECT_TRUE(binding->isNodeDrawn(view));
	const QModelIndex row = panel->model()->indexOfNode(one);
	EXPECT_TRUE(row.sibling(row.row(), CSceneTreeModel::ColumnShown).data(CSceneTreeModel::ShownRole).toBool());
	EXPECT_FALSE(doc->isDirty());
}

TEST(CUTMtledReviewDisplay, character)
{
	reviewDisplay(NLMTLCORPUS::Character, "character", std::vector<int>(1, 0));
}

TEST(CUTMtledReviewDisplay, multiBitmap)
{
	reviewDisplay(NLMTLCORPUS::MultiBitmap, "plant", std::vector<int>(1, 0));
}

TEST(CUTMtledReviewDisplay, tree)
{
	std::vector<int> three;
	for (int i = 0; i < 3; ++i)
		three.push_back(i);
	reviewDisplay("stuff/jungle/decors/vegetations/ju_s3_fantree.max", "tree", three);
}

TEST(CUTMtledReviewDisplay, smokehouse)
{
	std::vector<int> two;
	two.push_back(1);
	two.push_back(3);
	reviewDisplay("stuff/fyros/decors/constructions/fy_cn_smokehouse.max", "smokehouse", two, true);
}

// The Maps of the page of a Standard material whose Diffuse map is a Bitmap: the file on the map button, and the
// switch of the map used as a user uses it
TEST(CUTMtledReviewDisplay, standardMaterialMaps)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/agents/actors/male/animation/anims/fy_hom_pa_mort.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	// (a material a shape shows: the sub-material of a Multi/Sub-Object here, selected as in the Materials panel)
	NLMTLDOC::TNodeId material = NLMTLDOC::NoNode;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *m = doc->node(id);
		if (m->kind() == NLMTLDOC::NodeStandard && doc->canEdit(id) && !doc->shapesUsing(id).empty() && m->params().Slots[0].Kind == NLMTL::TexMapBitmap
		    && m->params().Slots[0].Enabled)
		{
			material = id;
			break;
		}
	}
	ASSERT_NE(NLMTLDOC::NoNode, material) << "no Standard material on a shape that takes edits and has a Diffuse map that is a Bitmap, switched on";
	ASSERT_TRUE(f.controller()->selectMaterial((TMaterialId)material));
	f.settle(300);
	CMaterialPanel *panel = window->materialPanel();
	CMaterialRollouts *rollouts = panel->rollouts();
	IMaterialEditTarget *target = f.controller()->activeDocument()->materials()->editTarget((TMaterialId)material);
	ASSERT_TRUE(target);
	ASSERT_TRUE(target->isStandardInPlace());
	ASSERT_TRUE(rollouts->standardOnly());
	ASSERT_TRUE(rollouts->standardMapsRollout()->isVisibleTo(panel));
	rollouts->standardMapsRollout()->setOpen(true);
	QCheckBox *diffuse = rollouts->standardMapCheck(CMaterialRollouts::StandardMapDiffuse);
	NLMTLUI::CMapButton *button = rollouts->standardDiffuseButton();
	ASSERT_TRUE(diffuse && button);
	EXPECT_TRUE(diffuse->isChecked());
	ASSERT_TRUE(diffuse->isEnabled()) << diffuse->toolTip().toStdString();
	EXPECT_TRUE(button->isVisibleTo(panel));
	EXPECT_TRUE(button->isExpandable());
	// the controls of the keys the document holds the Diffuse map in are those of the Maps on this page
	EXPECT_EQ((QWidget *)button, rollouts->control(NLMTL::CParamKey(NLMTL::textureParam(0))));
	EXPECT_EQ((QWidget *)diffuse, rollouts->control(NLMTL::CParamKey(NLMTL::enableSlotParam(0))));
	// the placement of the map opens under its row, with the values of the Bitmap
	EXPECT_FALSE(rollouts->standardPlacementPanel()->isVisibleTo(panel));
	rollouts->setPlacementOpen(0, true);
	f.settle(100);
	EXPECT_TRUE(rollouts->standardPlacementPanel()->isVisibleTo(panel));
	QString why;
	EXPECT_TRUE(target->canEditParam(NLMTL::CParamKey(NLMTL::textureParam(0), NLMTL::TexFieldUTiling), why)) << why.toStdString();
	EXPECT_TRUE(target->canChangeTexture(0, STextureChange::SetFile, why)) << why.toStdString();
	EXPECT_FALSE(target->canChangeTexture(0, STextureChange::Clear, why));
	EXPECT_TRUE(why.contains("take it out or replace it")) << why.toStdString();
	EXPECT_TRUE(window->grabWindow().save(QString("%1/standard_material_maps.png").arg(reviewDisplayDir())));

	// the switch: one undo step, and the material the view shows loses its texture
	NL3D::CMaterial textured;
	ASSERT_TRUE(f.controller()->activeDocument()->materials()->previewMaterial((TMaterialId)material, textured, error)) << error.toStdString();
	EXPECT_TRUE(textured.getTexture(0) != nullptr);
	const int steps = doc->undoStack()->count();
	diffuse->click();
	EXPECT_EQ(steps + 1, doc->undoStack()->count());
	EXPECT_FALSE(target->params().Slots[0].Enabled);
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	NL3D::CMaterial plain;
	ASSERT_TRUE(f.controller()->activeDocument()->materials()->previewMaterial((TMaterialId)material, plain, error)) << error.toStdString();
	EXPECT_TRUE(plain.getTexture(0) == nullptr);
	EXPECT_FALSE(diffuse->isChecked());
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_TRUE(diffuse->isChecked());
	EXPECT_FALSE(doc->isDirty());
}

// The Material page of a Standard material of a .max file: the short page, the NeL Basic Parameters alone under
// the title Standard Material, with what the export makes of the material; an edit there is one undo step that the
// view's material follows; Convert is not offered and says how it is done
TEST(CUTMtledReviewDisplay, standardMaterialPage)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_cn_smokehouse.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	// a node whose material is a Standard material that takes edits
	quint32 node = 0;
	NLMTLDOC::TNodeId material = NLMTLDOC::NoNode;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
		const NLMTLDOC::CMaterialNode *m = n->Material != NLMTLDOC::NoNode ? doc->node(n->Material) : nullptr;
		if (m && m->kind() == NLMTLDOC::NodeStandard && doc->canEdit(n->Material) && (n->Export & NLMTLDOC::ExportShape))
		{
			node = (quint32)id;
			material = n->Material;
			break;
		}
	}
	ASSERT_NE(0u, node) << "no exported node with a Standard material that takes edits";
	f.controller()->selectNodes(std::vector<quint32>(1, node));
	f.settle(300);
	CMaterialPanel *panel = window->materialPanel();
	CMaterialRollouts *rollouts = panel->rollouts();
	IMaterialEditTarget *target = f.controller()->activeDocument()->materials()->editTarget((TMaterialId)material);
	ASSERT_TRUE(target);
	EXPECT_TRUE(target->readOnlyReason().isEmpty()) << target->readOnlyReason().toStdString();
	QString exportText, exportLabel;
	EXPECT_TRUE(target->isStandardInPlace(&exportText, &exportLabel));
	EXPECT_TRUE(exportText.startsWith("The export makes of it: the ")) << exportText.toStdString();
	EXPECT_FALSE(exportLabel.isEmpty());
	EXPECT_FALSE(exportLabel.contains('(')) << exportLabel.toStdString();

	// the short page
	EXPECT_TRUE(rollouts->standardOnly());
	EXPECT_TRUE(rollouts->rollout(CMaterialRollouts::RolloutBasic)->isVisibleTo(panel));
	EXPECT_EQ(QString("Standard Material"), rollouts->rollout(CMaterialRollouts::RolloutBasic)->title());
	QWidget *nelLine = rollouts->layout(CMaterialRollouts::RolloutBasic)->widget("lblNlbpA");
	ASSERT_TRUE(nelLine) << "the line that names the NeL Material in its first rollout";
	EXPECT_FALSE(nelLine->isVisibleTo(panel));
	for (int id = CMaterialRollouts::RolloutMaterial; id < CMaterialRollouts::RolloutCount; ++id)
		EXPECT_FALSE(rollouts->rollout((CMaterialRollouts::TRolloutId)id)->isVisibleTo(panel)) << id;
	EXPECT_TRUE(panel->standardInfo()->isVisibleTo(panel));
	// what the export makes of it: a line in a few words, the reasons in its tooltip
	ASSERT_EQ(1, panel->standardInfo()->lines().size());
	EXPECT_EQ("Export: " + exportLabel, panel->standardInfo()->lines()[0]);
	EXPECT_EQ(ProblemInformation, panel->standardInfo()->lineLevel(0));
	EXPECT_TRUE(panel->standardInfo()->lineToolTip(0).contains(exportText)) << panel->standardInfo()->lineToolTip(0).toStdString();
	// the conversion: shown for a Standard material, enabled where the file takes it of this material, with what it changes in
	// the tooltip of the button; where it does not, disabled with the reason as its tooltip, which names the way to a NeL
	// Material in the modelling program
	QString why;
	const bool convertible = target->canConvertToNel(why);
	EXPECT_TRUE(panel->convertButton()->isVisibleTo(panel));
	EXPECT_EQ(convertible, panel->convertButton()->isEnabled());
	if (convertible)
	{
		const QStringList consequences = target->convertConsequences();
		ASSERT_FALSE(consequences.isEmpty());
		EXPECT_TRUE(panel->convertButton()->toolTip().startsWith("Make it a NeL Material with the values it shows\n- " + consequences[0]))
		    << panel->convertButton()->toolTip().toStdString();
	}
	else
	{
		EXPECT_TRUE(why.contains("in 3ds Max")) << why.toStdString();
		EXPECT_EQ(why, panel->convertButton()->toolTip());
	}
	// its values take edits, the others say what they are
	EXPECT_TRUE(target->canEditParam(NLMTL::CParamKey(NLMTL::P_cDiffuse), why)) << why.toStdString();
	EXPECT_FALSE(target->canEditParam(NLMTL::CParamKey(NLMTL::P_bAlphaBlend), why));
	EXPECT_TRUE(why.contains("a setting of a NeL Material")) << why.toStdString();
	// the Maps of the page: a switch for each map the export reads, the map button of the Diffuse map, and what the
	// Opacity and the Specular slot hold
	{
		const NLMTL::CMaterialParams &shown = target->params();
		ASSERT_TRUE(rollouts->standardMapsRollout());
		EXPECT_TRUE(rollouts->standardMapsRollout()->isVisibleTo(panel));
		EXPECT_EQ(QString("Maps"), rollouts->standardMapsRollout()->title());
		rollouts->standardMapsRollout()->setOpen(true);
		QCheckBox *diffuse = rollouts->standardMapCheck(CMaterialRollouts::StandardMapDiffuse);
		QCheckBox *opacity = rollouts->standardMapCheck(CMaterialRollouts::StandardMapOpacity);
		QCheckBox *specular = rollouts->standardMapCheck(CMaterialRollouts::StandardMapSpecular);
		ASSERT_TRUE(diffuse && opacity && specular && rollouts->standardDiffuseButton());
		EXPECT_EQ(shown.Slots[0].Enabled, diffuse->isChecked());
		EXPECT_EQ(shown.OpacityMap.Enabled, opacity->isChecked());
		EXPECT_EQ(shown.Slots[1].Enabled, specular->isChecked());
		// on this page the control of a key is the one of the Maps
		EXPECT_EQ((QWidget *)diffuse, rollouts->control(NLMTL::CParamKey(NLMTL::enableSlotParam(0))));
		EXPECT_EQ((QWidget *)opacity, rollouts->control(NLMTL::CParamKey(NLMTL::StandardOpacityMapEnabled)));
		EXPECT_TRUE(rollouts->boundKeys().contains(NLMTL::CParamKey(NLMTL::StandardOpacityMapEnabled)));
		// a slot without a map has nothing to switch: its switch is disabled, with that reason
		EXPECT_EQ(shown.Slots[0].Kind != NLMTL::TexMapNone, diffuse->isEnabled()) << diffuse->toolTip().toStdString();
		EXPECT_EQ(shown.OpacityMap.Present, opacity->isEnabled()) << opacity->toolTip().toStdString();
		EXPECT_EQ(shown.Slots[1].Kind != NLMTL::TexMapNone, specular->isEnabled()) << specular->toolTip().toStdString();
		if (!shown.OpacityMap.Present)
		{
			EXPECT_EQ(QString("No map"), rollouts->standardMapHolds(CMaterialRollouts::StandardMapOpacity));
			EXPECT_TRUE(opacity->toolTip().contains("holds no map")) << opacity->toolTip().toStdString();
		}
		EXPECT_TRUE(rollouts->standardDiffuseButton()->isVisibleTo(panel));
		f.settle(100);
	}
	EXPECT_TRUE(window->grabWindow().save(QString("%1/standard_material_page.png").arg(reviewDisplayDir())));

	// an edit: one undo step; the material the view shows follows once the scene took the value
	NL3D::CMaterial before;
	ASSERT_TRUE(f.controller()->activeDocument()->materials()->previewMaterial((TMaterialId)material, before, error)) << error.toStdString();
	const int steps = doc->undoStack()->count();
	target->requestEdit(NLMTL::CParamKey(NLMTL::P_cDiffuse), NLMTL::CParamValue::fromColor(NLMTL::CColorF(0.1f, 0.9f, 0.2f)), SInteraction());
	EXPECT_EQ(steps + 1, doc->undoStack()->count());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	NL3D::CMaterial after;
	ASSERT_TRUE(f.controller()->activeDocument()->materials()->previewMaterial((TMaterialId)material, after, error)) << error.toStdString();
	EXPECT_NEAR(0.9f * 255.f, (float)after.getDiffuse().G, 1.f);
	EXPECT_NE(before.getDiffuse().G, after.getDiffuse().G);
	EXPECT_TRUE(f.frame().save(QString("%1/standard_material_edited.png").arg(reviewDisplayDir())));
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(f.controller()->activeDocument()->materials()->previewMaterial((TMaterialId)material, after, error)) << error.toStdString();
	EXPECT_EQ(before.getDiffuse(), after.getDiffuse());
	EXPECT_FALSE(doc->isDirty());

	// the Specular Level of a Standard material goes to 999 percent in the modelling program, its Glossiness to 100: the spinners of
	// the page have those ranges (the controls of a NeL Material stop at 100 and 80), and show such a value as it is
	NLMTLUI::CSpinner *level = qobject_cast<NLMTLUI::CSpinner *>(rollouts->layout(CMaterialRollouts::RolloutBasic)->widget("spSpecularLevel"));
	NLMTLUI::CSpinner *glossiness = qobject_cast<NLMTLUI::CSpinner *>(rollouts->layout(CMaterialRollouts::RolloutBasic)->widget("spGlossiness"));
	ASSERT_TRUE(level && glossiness);
	EXPECT_EQ(999.0, level->maximum());
	EXPECT_EQ(100.0, glossiness->maximum());
	if (target->canEditParam(NLMTL::CParamKey(NLMTL::P_pSpecularLevel), why))
	{
		target->requestEdit(NLMTL::CParamKey(NLMTL::P_pSpecularLevel), NLMTL::CParamValue::fromFloat(1.93f), SInteraction());
		f.settle(100);
		EXPECT_NEAR(1.93f, target->params().pSpecularLevel, 0.0001f);
		EXPECT_EQ(193, level->intValue());
		// shown again from another material: the value is put in after the ranges
		f.controller()->selectNodes(std::vector<quint32>());
		f.settle(100);
		f.controller()->selectNodes(std::vector<quint32>(1, node));
		f.settle(300);
		EXPECT_EQ(193, level->intValue());
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	}
	else
		ADD_FAILURE() << "the Specular Level of the material takes no edit: " << why.toStdString();
	// a NeL Material shown after it has the ranges of its script again
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
		const NLMTLDOC::CMaterialNode *m = n->Material != NLMTLDOC::NoNode ? doc->node(n->Material) : nullptr;
		if (m && m->kind() == NLMTLDOC::NodeNel && (n->Export & NLMTLDOC::ExportShape))
		{
			f.controller()->selectNodes(std::vector<quint32>(1, (quint32)id));
			f.settle(300);
			EXPECT_FALSE(rollouts->standardOnly());
			EXPECT_EQ(100.0, level->maximum());
			EXPECT_EQ(80.0, glossiness->maximum());
			break;
		}
	}
	// a conversion whose objects cannot be taken out of the editor's copy of the file again (a fault the library makes for
	// the tests): the notice above the view says so and offers Reload alone
	if (convertible)
	{
		f.controller()->selectNodes(std::vector<quint32>(1, node));
		f.settle(300);
		EXPECT_FALSE(f.window()->fileNotices()->hasNotice("diskNotice"));
		PIPELINE::MAX::BUILTIN::CNelMaterial::failNextMakeOverForTests(true);
		panel->convertButton()->click();
		f.settle(300);
		EXPECT_FALSE(doc->structureError().isEmpty());
		EXPECT_TRUE(f.window()->fileNotices()->hasNotice("diskNotice"));
		// (what to do and what it costs; the reason behind it)
		EXPECT_EQ(QString("Reload the file to go on: the edits made since the last save are lost."), f.window()->fileNotices()->row("diskNotice")->text()->text());
		EXPECT_EQ(doc->structureError(), f.window()->fileNotices()->row("diskNotice")->text()->toolTip());
		EXPECT_TRUE(f.window()->fileNotices()->row("diskNotice")->button("reloadButton")->isVisible());
		EXPECT_TRUE(f.window()->fileNotices()->row("diskNotice")->button("overwriteButton") == nullptr) << "nothing is there to overwrite";
	}
}

// The Lights category of the view filter: an icon and the handles of its kind on every light of the file, drawn over
// the scene and no part of what is exported (nothing is built, nothing of the document changes). A light has an eye
// while the category is shown, a click on its icon selects its node, and the selected light is framed
TEST(CUTMtledReviewDisplay, theViewFilterDrawsTheLights)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_cn_smokehouse.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	CViewportCore &core = window->viewport()->core();
	CScenePanel *panel = window->scenePanel();
	// (the smokes of the smokehouse left out: the icons of the particle systems are helpers too)
	window->showAction(ShowParticles)->trigger();
	ASSERT_EQ(0u, window->viewportOptions().Shown & showBit(ShowParticles));
	// the lights of the file; one of them is an Omni light of the file itself
	std::vector<quint32> lights;
	quint32 machine = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
		if (n->FileLight)
			lights.push_back((quint32)id);
		if (n->Name == "lightmachine")
			machine = (quint32)id;
	}
	ASSERT_GT(lights.size(), 3u);
	ASSERT_NE(0u, machine) << "the smokehouse has no node lightmachine";
	ASSERT_TRUE(doc->sceneNode(machine)->FileLight);
	EXPECT_TRUE(window->showAction(ShowLights)->text().endsWith(QString("(%1)").arg(lights.size()))) << window->showAction(ShowLights)->text().toStdString();
	const quint32 helper = HelperViewNodeBase + machine;
	ASSERT_EQ(1, scene->viewNodes(machine, false).size());
	EXPECT_EQ(helper, scene->viewNodes(machine, false)[0]);
	EXPECT_EQ(machine, scene->nodeOfViewNode(helper));
	uint lightHelpers = 0;
	NLMISC::CVector place = NLMISC::CVector::Null;
	for (const SViewHelper &h : core.helpers().helpers())
	{
		lightHelpers += h.Kind == HelperLight ? 1 : 0;
		if (h.ViewNode == helper)
			place = h.Position;
	}
	EXPECT_EQ((uint)lights.size(), lightHelpers) << "a helper for each light of the file";

	// the exported shapes alone: no helper is drawn, a light has no eye
	f.settle(300);
	const QImage exported = f.frame();
	ASSERT_FALSE(exported.isNull());
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
	EXPECT_FALSE(binding->isNodeDrawn(helper));
	EXPECT_FALSE(scene->nodeDraws(machine, window->viewportOptions().Shown));
	{
		const QModelIndex row = panel->model()->indexOfNode(machine);
		ASSERT_TRUE(row.isValid());
		EXPECT_FALSE(row.sibling(row.row(), CSceneTreeModel::ColumnShown).data(CSceneTreeModel::DrawsRole).toBool());
	}

	// Lights: every light has its icon; nothing of the document changes
	const bool dirty = doc->isDirty();
	const int undoSteps = doc->undoStack()->count();
	const std::vector<NLMTLDOC::SDocShape> shapesBefore = doc->shapes();
	NLMISC::CAABBox boxBefore;
	ASSERT_TRUE(core.sceneBounds(boxBefore));
	window->showAction(ShowLights)->trigger();
	f.settle(300);
	const QImage withLights = f.frame();
	ASSERT_FALSE(withLights.isNull());
	EXPECT_TRUE(withLights.save(QString("%1/show_lights.png").arg(reviewDisplayDir())));
	EXPECT_EQ((uint)lights.size(), core.helpersDrawn().Helpers);
	EXPECT_EQ((uint)lights.size(), core.helpersDrawn().Icons);
	EXPECT_GT(core.helpersDrawn().Lines, 0u) << "no light of the smokehouse has a handle (a range, a cone, a direction)";
	EXPECT_FALSE(withLights == exported) << "the lights show";
	EXPECT_TRUE(binding->isNodeDrawn(helper));
	{
		const QModelIndex row = panel->model()->indexOfNode(machine);
		EXPECT_TRUE(row.sibling(row.row(), CSceneTreeModel::ColumnShown).data(CSceneTreeModel::DrawsRole).toBool()) << "a light that is drawn has an eye";
	}
	EXPECT_EQ(dirty, doc->isDirty());
	EXPECT_EQ(undoSteps, doc->undoStack()->count());
	ASSERT_EQ(shapesBefore.size(), doc->shapes().size()) << "a helper is no shape";
	for (size_t s = 0; s < shapesBefore.size(); ++s)
		EXPECT_EQ(shapesBefore[s].Revision, doc->shapes()[s].Revision);

	// the selected light is framed (with its range), and drawn brighter
	f.controller()->selectNodes(std::vector<quint32>(1, machine));
	EXPECT_TRUE(f.controller()->frameSelection(&error)) << error.toStdString();
	f.settle(300);
	const QImage selected = f.frame();
	EXPECT_TRUE(selected.save(QString("%1/show_lights_selected.png").arg(reviewDisplayDir())));
	float x = 0.f, y = 0.f, depth = 0.f;
	ASSERT_TRUE(core.helpers().project(place, x, y, depth));
	EXPECT_NEAR((float)core.width() * 0.5f, x, (float)core.width() * 0.2f) << "the framed light is not near the middle of the view";
	EXPECT_NEAR((float)core.height() * 0.5f, y, (float)core.height() * 0.2f);

	// a click on its icon selects its node, whatever stands before it
	f.controller()->selectNodes(std::vector<quint32>());
	ASSERT_TRUE(scene->selectedNodes().empty());
	f.settle(100);
	f.frame();
	EXPECT_EQ(helper, core.helpers().pick((int)x, (int)y));
	f.controller()->clickView(QPoint((int)x, (int)y));
	ASSERT_EQ(1u, scene->selectedNodes().size());
	EXPECT_EQ(machine, scene->selectedNodes()[0]);

	// its eye hides it
	f.controller()->setNodesShown(std::vector<quint32>(1, machine), false);
	f.settle(100);
	f.frame();
	EXPECT_EQ((uint)lights.size() - 1, core.helpersDrawn().Helpers);
	EXPECT_FALSE(binding->isNodeDrawn(helper));
	EXPECT_NE(helper, core.helpers().pick((int)x, (int)y));
	f.controller()->setNodesShown(std::vector<quint32>(1, machine), true);

	// the category off again: the view as it was
	window->showAction(ShowLights)->trigger();
	f.settle(100);
	f.frame();
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
	EXPECT_FALSE(binding->isNodeDrawn(helper));
}

// The helper of a light and of a PACS primitive whose node the file hides starts hidden, as a shape the export does not
// write does: drawn by neither category until its eye shows it, its eye off, and the entries of Lights and PACS
// Primitives say how many of their nodes the file hides. The street lamp hides its light and its primitive
TEST(CUTMtledReviewDisplay, theHelpersOfWhatTheFileHidesStartHidden)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/jungle/decors/vegetations/zo_lampadaire_black.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	CViewportCore &core = window->viewport()->core();
	CScenePanel *panel = window->scenePanel();
	// (the fireflies of the lamp left out: the icon of a particle system is a helper too)
	window->showAction(ShowParticles)->trigger();
	ASSERT_EQ(0u, window->viewportOptions().Shown & showBit(ShowParticles));
	// the light and the primitive of the lamp, both hidden in the file
	quint32 light = 0, primitive = 0;
	uint lights = 0, primitives = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
		if (n->FileLight)
		{
			++lights;
			light = (quint32)id;
		}
		if ((n->Export & NLMTLDOC::ExportPacs) && n->HelperProblem.isEmpty())
		{
			++primitives;
			primitive = (quint32)id;
		}
	}
	ASSERT_EQ(1u, lights) << "the lamp has one light";
	ASSERT_EQ(1u, primitives) << "the lamp has one PACS primitive";
	ASSERT_TRUE(doc->sceneNode(light)->Hidden) << "the file hides the light of the lamp";
	ASSERT_TRUE(doc->sceneNode(primitive)->Hidden) << "the file hides the primitive of the lamp";
	EXPECT_EQ(showBit(ShowLights), scene->nodeStartsHiddenCategories(light));
	EXPECT_EQ(showBit(ShowPacs), scene->nodeStartsHiddenCategories(primitive));
	EXPECT_TRUE(window->showAction(ShowLights)->text().endsWith("(1, 1 hidden in the file)")) << window->showAction(ShowLights)->text().toStdString();
	EXPECT_TRUE(window->showAction(ShowPacs)->text().endsWith("(1, 1 hidden in the file)")) << window->showAction(ShowPacs)->text().toStdString();

	// both categories shown: neither helper is drawn, and their eyes are off
	window->showAction(ShowLights)->trigger();
	window->showAction(ShowPacs)->trigger();
	window->viewport()->core().frameAll();
	f.settle(300);
	f.frame();
	const quint32 lightHelper = HelperViewNodeBase + light, primitiveHelper = HelperViewNodeBase + primitive;
	EXPECT_FALSE(binding->isNodeDrawn(lightHelper));
	EXPECT_FALSE(binding->isNodeDrawn(primitiveHelper));
	EXPECT_TRUE(binding->isNodeInShow(lightHelper)) << "the category of the light is shown";
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
	for (quint32 node : { light, primitive })
	{
		EXPECT_FALSE(f.controller()->isNodeShown(node));
		const QModelIndex row = panel->model()->indexOfNode(node);
		ASSERT_TRUE(row.isValid());
		const QModelIndex eye = row.sibling(row.row(), CSceneTreeModel::ColumnShown);
		EXPECT_TRUE(eye.data(CSceneTreeModel::DrawsRole).toBool()) << "it has an eye";
		EXPECT_FALSE(eye.data(CSceneTreeModel::ShownRole).toBool()) << "the eye is off";
	}

	// their eyes show them
	f.controller()->setNodesShown(std::vector<quint32> { light, primitive }, true);
	window->viewport()->core().frameAll();
	f.settle(300);
	const QImage shown = f.frame();
	EXPECT_TRUE(shown.save(QString("%1/show_hidden_helpers.png").arg(reviewDisplayDir())));
	EXPECT_TRUE(binding->isNodeDrawn(lightHelper));
	EXPECT_TRUE(binding->isNodeDrawn(primitiveHelper));
	EXPECT_EQ(2u, core.helpersDrawn().Helpers);
	f.controller()->setNodesShown(std::vector<quint32> { light }, false);
	f.settle(100);
	f.frame();
	EXPECT_EQ(1u, core.helpersDrawn().Helpers);
	EXPECT_FALSE(binding->isNodeDrawn(lightHelper));
}

// A light the instance group export writes and the lightmap export does not (checked for realtime, not for lightmaps)
// keeps the handles of its kind on its helper, though the view lights nothing with it; a light neither export reads has
// its icon alone, dimmed
TEST(CUTMtledReviewDisplay, theHandlesOfALightTheGameAloneReads)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_cn_smokehouse.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	CViewportCore &core = window->viewport()->core();
	quint32 machine = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Name == "lightmachine")
			machine = (quint32)id;
	ASSERT_NE(0u, machine) << "the smokehouse has no node lightmachine";
	window->showAction(ShowLights)->trigger();
	const auto helperOf = [&core, machine]() {
		for (const SViewHelper &h : core.helpers().helpers())
			if (h.ViewNode == HelperViewNodeBase + machine)
				return h;
		return SViewHelper();
	};
	const auto lightOf = [&core, machine]() {
		for (const SLight &light : core.lighting().Lights)
			if (light.Set == LightSetFile && light.SceneNode == machine)
				return light;
		return SLight();
	};
	f.settle(300);
	ASSERT_FALSE(f.frame().isNull());
	const SViewHelper read = helperOf();
	ASSERT_EQ(HelperViewNodeBase + machine, read.ViewNode);
	EXPECT_FALSE(read.Dim);
	EXPECT_EQ(HelperLightPoint, read.Light);
	ASSERT_GT(read.AttenuationEnd, 0.f) << "the Omni light of the smokehouse has no range";
	EXPECT_TRUE(lightOf().Decoded);

	// not for lightmaps any more: the view's lighting does not read it, its helper has its range as before
	const std::vector<NLMTLDOC::TSceneNodeId> nodes(1, (NLMTLDOC::TSceneNodeId)machine);
	ASSERT_TRUE(doc->setNodeProp(nodes, NLSCENEPROPS::LightmapLight, NLSCENEPROPS::CPropValue::fromBool(false), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	ASSERT_FALSE(f.frame().isNull());
	EXPECT_FALSE(lightOf().Decoded) << "the view lights with a light that is not checked for lightmaps";
	EXPECT_TRUE(lightOf().HandlesRead);
	// what the Lighting panel says of it is what the view does: it lights nothing with it, and draws its icon and handles
	{
		const SLight light = lightOf();
		const QString note = QString::fromStdString(light.Note);
		EXPECT_TRUE(note.contains("the view lights nothing with it")) << light.Note;
		EXPECT_TRUE(note.contains("it draws its icon and the handles of its kind")) << light.Note;
		EXPECT_FALSE(note.contains("does not show")) << light.Note;
		const QString limits = window->lighting()->fileLimits();
		EXPECT_TRUE(limits.contains("The view lights nothing with a light checked for realtime but not for lightmaps")) << limits.toStdString();
		EXPECT_TRUE(limits.contains("the view draws their icons")) << limits.toStdString();
		EXPECT_FALSE(limits.contains("does not show a light")) << limits.toStdString();
		window->showLightingPanel();
		QCoreApplication::processEvents();
		ASSERT_TRUE(window->lightingPanel());
		QLabel *role = window->lightingPanel()->findChild<QLabel *>(QString("light_%1_role").arg(QString::fromStdString(light.Id)));
		ASSERT_TRUE(role) << light.Id;
		EXPECT_EQ(QString("not read"), role->text());
		EXPECT_TRUE(role->toolTip().startsWith("The lighting of the view does not read this light, and lights nothing with it.")) << role->toolTip().toStdString();
		EXPECT_TRUE(role->toolTip().contains(note)) << role->toolTip().toStdString();
		EXPECT_FALSE(role->toolTip().contains("could not be read")) << role->toolTip().toStdString();
		window->leftTabs()->setCurrentIndex(0);
	}
	const SViewHelper realtime = helperOf();
	ASSERT_EQ(HelperViewNodeBase + machine, realtime.ViewNode);
	EXPECT_FALSE(realtime.Dim) << "a light the instance group export writes has its icon alone";
	EXPECT_EQ(HelperLightPoint, realtime.Light);
	EXPECT_EQ(read.AttenuationBegin, realtime.AttenuationBegin);
	EXPECT_EQ(read.AttenuationEnd, realtime.AttenuationEnd);
	EXPECT_TRUE(read.Position == realtime.Position);
	EXPECT_TRUE(f.frame().save(QString("%1/show_lights_realtime_only.png").arg(reviewDisplayDir())));

	// nor for realtime: no export reads it, its icon alone
	ASSERT_TRUE(doc->setNodeProp(nodes, NLSCENEPROPS::RealtimeLight, NLSCENEPROPS::CPropValue::fromBool(false), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	ASSERT_FALSE(f.frame().isNull());
	EXPECT_FALSE(lightOf().HandlesRead);
	EXPECT_TRUE(helperOf().Dim);
	EXPECT_EQ(std::string("checked neither for realtime nor for lightmaps: neither the game nor the lightmapper uses it"), lightOf().Note);
	doc->undoStack()->undo();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_FALSE(helperOf().Dim);
	EXPECT_TRUE(lightOf().Decoded);
}

// A glTF the .max converter made has the nodes of the lights and of the PACS primitives of its .max file without their
// objects: the light itself is in the instance groups and the lightmap scene the file carries, the shape of a primitive
// in a block of the export, and the view draws nothing for them. The two entries of the view filter say so in place of a
// number, with the reason in their tooltips, and the File lights of the Lighting panel say the same in place of "This
// file has no lights."; the categories the view does show of such a file say nothing of the kind
TEST(CUTMtledReviewDisplay, theViewFilterSaysWhatAConvertersFileDoesNotShow)
{
	const QString samples = qEnvironmentVariable("NEL_GLTF_SAMPLE_DIR");
	const QString folder = samples + "/stuff/fyros/decors/vegetations/fy_s3_termitiere_d.max";
	if (samples.isEmpty() || !QFileInfo(folder + "/fy_s3_termitiere_d.gltf").exists())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR with the glTF of fy_s3_termitiere_d.max is needed";
	CEditorFixture f;
	QDir().mkpath(f.Project.file("converted"));
	ASSERT_TRUE(QFile::copy(folder + "/fy_s3_termitiere_d.gltf", f.Project.file("converted/fy_s3_termitiere_d.gltf")));
	ASSERT_TRUE(QFile::copy(folder + "/fy_s3_termitiere_d.bin", f.Project.file("converted/fy_s3_termitiere_d.bin")));
	// (the file has the node of a PACS primitive, and the primitives as the block of the export)
	{
		QFile gltf(f.Project.file("converted/fy_s3_termitiere_d.gltf"));
		ASSERT_TRUE(gltf.open(QIODevice::ReadOnly));
		const QByteArray bytes = gltf.readAll();
		ASSERT_TRUE(bytes.contains("nel_pacs_prim")) << "the sample file holds no PACS primitive block";
		ASSERT_TRUE(bytes.contains("\"nel_class\":\"pacs_cylinder\"")) << "the sample file has no node of a PACS primitive";
	}
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	CMainWindow *window = f.window();
	// before a file is open no entry says anything
	for (int i = 0; i < ShowCategoryCount; ++i)
		EXPECT_FALSE(window->showAction((TShowCategory)i)->text().contains("(")) << window->showAction((TShowCategory)i)->text().toStdString();
	ASSERT_TRUE(f.open("converted/fy_s3_termitiere_d.gltf", error)) << error.toStdString();
	IEditorScene *scene = f.controller()->activeScene();
	ASSERT_TRUE(scene != nullptr);

	const QString notShown("(not shown for this kind of file)");
	for (int i = 0; i < ShowCategoryCount; ++i)
	{
		const TShowCategory category = (TShowCategory)i;
		const QAction *entry = window->showAction(category);
		// (the lights and the PACS primitives, whose nodes do not carry them in such a file, and the markers, which the
		// editor reads of a .max file only, but the levels of the multi-LOD shapes, which the export's own build gives such a
		// file, and its particle systems, which a file of the layout 6 names)
		const bool marker = category >= ShowCameras && category != ShowLods && category != ShowParticles;
		const bool said = category == ShowLights || category == ShowPacs || marker;
		EXPECT_EQ(said, entry->text().endsWith(notShown)) << entry->text().toStdString();
		EXPECT_EQ(said, !scene->showCategoryNotShown(category).isEmpty()) << showCategoryName(category);
		if (said)
		{
			// the entry keeps what it says of itself, and adds why nothing of it is shown
			EXPECT_TRUE(entry->toolTip().startsWith(QString::fromLatin1(showCategoryToolTip(category)))) << entry->toolTip().toStdString();
			EXPECT_TRUE(entry->toolTip().endsWith(scene->showCategoryNotShown(category))) << entry->toolTip().toStdString();
			EXPECT_TRUE(entry->toolTip().contains(marker ? "The editor shows these for a .max file only." : "converted from a .max file"))
			    << entry->toolTip().toStdString();
			EXPECT_TRUE(entry->isEnabled()) << "the filter is a setting of the view: no entry is disabled";
		}
	}
	EXPECT_TRUE(window->showAction(ShowLights)->toolTip().contains("the node of a light does not carry the light itself"))
	    << window->showAction(ShowLights)->toolTip().toStdString();
	EXPECT_TRUE(window->showAction(ShowLights)->toolTip().contains("lightmap scene")) << window->showAction(ShowLights)->toolTip().toStdString();
	EXPECT_TRUE(window->showAction(ShowPacs)->toolTip().contains("the node of a PACS primitive does not carry its shape and size"))
	    << window->showAction(ShowPacs)->toolTip().toStdString();
	EXPECT_TRUE(window->showAction(ShowPacs)->toolTip().contains("block of data")) << window->showAction(ShowPacs)->toolTip().toStdString();
	// (the node of the primitive is in the scene, as a node of the file)
	{
		bool primitiveNode = false;
		for (quint32 id : scene->nodeIds())
			primitiveNode = primitiveNode || scene->node(id)->ClassName.contains("PACS");
		EXPECT_TRUE(primitiveNode) << "the Scene panel has no node of the PACS primitive of the file";
	}
	// the exported shapes of the file are counted as ever
	EXPECT_TRUE(window->showAction(ShowExported)->text().contains("(")) << window->showAction(ShowExported)->text().toStdString();

	// the File lights say why they list none
	CLightingController *lighting = window->lighting();
	EXPECT_EQ(scene->showCategoryNotShown(ShowLights), lighting->fileMessage());
	EXPECT_FALSE(lighting->fileMessage().contains("has no lights")) << lighting->fileMessage().toStdString();

	// without the file the entries say nothing again
	ASSERT_TRUE(f.controller()->closeScene());
	f.settle(100);
	for (int i = 0; i < ShowCategoryCount; ++i)
		EXPECT_FALSE(window->showAction((TShowCategory)i)->text().contains("(")) << window->showAction((TShowCategory)i)->text().toStdString();
}

// Cameras and Dummies of the view filter: a marker on every camera, dummy and target of the file the editor can place,
// counted by the entry, drawn while the category is checked, picked, hidden by the eye of its node; a node whose place
// the editor does not read (under a part of a biped) has none and says why
TEST(CUTMtledReviewDisplay, theViewFilterDrawsTheCamerasAndTheDummies)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/tryker/agents/monsters/kitin/animation/anims/tr_mo_kitin_run.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	CViewportCore &core = window->viewport()->core();
	CScenePanel *panel = window->scenePanel();

	// the cameras, the dummies and the targets of the file: one the editor places has its marker, another says why not;
	// a marker of a node the file hides starts hidden
	std::vector<quint32> placed, startHidden, startShown;
	uint unplaced = 0, cameras = 0, dummies = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
		const uint32 marker = NLMTLDOC::sceneHelperOfKind(n->Kind);
		// (a node of the skeleton is a bone besides: the markers of this category alone)
		const uint32 ofCategory = n->Helpers & (NLMTLDOC::SceneHelperCamera | NLMTLDOC::SceneHelperDummy | NLMTLDOC::SceneHelperTarget);
		if (!marker)
		{
			EXPECT_EQ(0u, ofCategory) << n->Name.toStdString();
			continue;
		}
		if (ofCategory)
		{
			EXPECT_EQ(marker, ofCategory) << n->Name.toStdString();
			EXPECT_TRUE(n->HelperProblem.isEmpty()) << n->HelperProblem.toStdString();
			EXPECT_NE(0u, scene->nodeShowCategories((quint32)id) & showBit(ShowCameras)) << n->Name.toStdString();
			EXPECT_TRUE(scene->viewNodes((quint32)id, false).contains(HelperViewNodeBase + (quint32)id));
			placed.push_back((quint32)id);
			(n->Hidden ? startHidden : startShown).push_back((quint32)id);
			EXPECT_EQ(n->Hidden ? showBit(ShowCameras) : 0u, scene->nodeStartsHiddenCategories((quint32)id) & showBit(ShowCameras)) << n->Name.toStdString();
			cameras += n->Kind == NLMTLDOC::SceneNodeCamera ? 1 : 0;
			dummies += n->Kind == NLMTLDOC::SceneNodeHelper ? 1 : 0;
		}
		else
		{
			++unplaced;
			EXPECT_TRUE(n->HelperProblem.contains("its place follows")) << n->Name.toStdString() << ": " << n->HelperProblem.toStdString();
			EXPECT_EQ(0u, scene->nodeShowCategories((quint32)id) & showBit(ShowCameras)) << n->Name.toStdString();
			EXPECT_FALSE(scene->viewNodes((quint32)id, false).contains(HelperViewNodeBase + (quint32)id));
		}
	}
	ASSERT_FALSE(startShown.empty()) << "no camera, dummy or target of the file is placed and shown by the file";
	std::cout << "[ INFO     ] " << placed.size() << " markers (" << cameras << " cameras, " << dummies << " dummies; " << startHidden.size()
	          << " of nodes the file hides), " << unplaced << " nodes the editor does not place" << std::endl;
	EXPECT_TRUE(window->showAction(ShowCameras)->text().endsWith(startHidden.empty() ? QString("(%1)").arg(placed.size()) : QString("(%1, %2 hidden in the file)").arg(placed.size()).arg(startHidden.size())))
	    << window->showAction(ShowCameras)->text().toStdString();

	// not drawn until the category is checked
	f.settle(300);
	const QImage exported = f.frame();
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
	const quint32 helper = HelperViewNodeBase + startShown[0];
	EXPECT_FALSE(binding->isNodeDrawn(helper));
	const bool dirty = doc->isDirty();
	window->showAction(ShowCameras)->trigger();
	EXPECT_NE(0u, window->viewportOptions().Shown & showBit(ShowCameras));
	// (the markers lie around the scene: the view on all of it)
	window->viewport()->core().frameAll();
	f.settle(300);
	const QImage withMarkers = f.frame();
	ASSERT_FALSE(withMarkers.isNull());
	EXPECT_TRUE(withMarkers.save(QString("%1/show_cameras.png").arg(reviewDisplayDir())));
	uint markers = 0;
	const SViewHelper *first = nullptr;
	for (const SViewHelper &h : core.helpers().helpers())
	{
		if (helperShowCategory(h.Kind) != ShowCameras)
			continue;
		++markers;
		if (h.ViewNode == helper)
			first = &h;
	}
	EXPECT_EQ((uint)placed.size(), markers);
	// (those of the nodes the file hides start hidden: their eyes are off)
	EXPECT_EQ((uint)startShown.size(), core.helpersDrawn().Helpers);
	EXPECT_EQ((uint)startShown.size(), core.helpersDrawn().Icons);
	EXPECT_FALSE(withMarkers == exported) << "the markers show";
	EXPECT_TRUE(binding->isNodeDrawn(helper));
	EXPECT_EQ(dirty, doc->isDirty()) << "the filter is no edit";
	ASSERT_TRUE(first != nullptr);
	{
		const QModelIndex row = panel->model()->indexOfNode(startShown[0]);
		EXPECT_TRUE(row.sibling(row.row(), CSceneTreeModel::ColumnShown).data(CSceneTreeModel::DrawsRole).toBool()) << "a marker that is drawn has an eye";
	}
	if (!startHidden.empty())
	{
		// the eye of a node the file hides is off, and shows its marker
		const quint32 hiddenHelper = HelperViewNodeBase + startHidden[0];
		EXPECT_FALSE(binding->isNodeDrawn(hiddenHelper));
		EXPECT_FALSE(f.controller()->isNodeShown(startHidden[0]));
		f.controller()->setNodesShown(std::vector<quint32>(1, startHidden[0]), true);
		f.settle(100);
		f.frame();
		EXPECT_TRUE(binding->isNodeDrawn(hiddenHelper));
		EXPECT_EQ((uint)startShown.size() + 1, core.helpersDrawn().Helpers);
		f.controller()->setNodesShown(std::vector<quint32>(1, startHidden[0]), false);
		f.settle(100);
		f.frame();
		EXPECT_EQ((uint)startShown.size(), core.helpersDrawn().Helpers);
	}

	// a click on the icon selects the node; its eye hides the marker
	float x = 0.f, y = 0.f, depth = 0.f;
	ASSERT_TRUE(core.helpers().project(first->Position, x, y, depth));
	if (x >= 0.f && y >= 0.f && x < (float)core.width() && y < (float)core.height())
	{
		f.controller()->selectNodes(std::vector<quint32>());
		f.settle(100);
		f.frame();
		const quint32 picked = core.helpers().pick((int)x, (int)y);
		EXPECT_TRUE(SViewHelper().ViewNode != picked) << "nothing is picked at the place of a marker";
		f.controller()->clickView(QPoint((int)x, (int)y));
		ASSERT_EQ(1u, scene->selectedNodes().size());
		EXPECT_EQ(picked - HelperViewNodeBase, scene->selectedNodes()[0]) << "the click selects the node of the marker in front";
	}
	else
	{
		ADD_FAILURE() << "the first marker is outside the view after Frame All (" << x << ", " << y << ")";
	}
	f.controller()->setNodesShown(std::vector<quint32>(1, startShown[0]), false);
	f.settle(100);
	f.frame();
	EXPECT_EQ((uint)startShown.size() - 1, core.helpersDrawn().Helpers);
	EXPECT_FALSE(binding->isNodeDrawn(helper));
	f.controller()->setNodesShown(std::vector<quint32>(1, startShown[0]), true);

	// the category off again: nothing of it is drawn
	window->showAction(ShowCameras)->trigger();
	f.settle(100);
	f.frame();
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
}

// Bones of the view filter: the skeleton the skeleton export writes, a diamond at each joint and a line to each child,
// the root ringed, counted by the entry, drawn while the category is checked, picked, hidden by the eye of its node
// (which bones the walk gives is the document test's)
TEST(CUTMtledReviewDisplay, theViewFilterDrawsTheBones)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/agents/actors/female/animation/skeletons/fy_hof_skel_big.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	CViewportCore &core = window->viewport()->core();
	CScenePanel *panel = window->scenePanel();

	// the bones of the file: each with its view node, the root alone ringed
	std::vector<quint32> bones;
	uint startHidden = 0;
	quint32 root = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
		const uint32 bone = n->Helpers & (NLMTLDOC::SceneHelperBone | NLMTLDOC::SceneHelperBoneRoot);
		if (!bone)
		{
			EXPECT_EQ(0u, scene->nodeShowCategories((quint32)id) & showBit(ShowBones)) << n->Name.toStdString();
			continue;
		}
		bones.push_back((quint32)id);
		startHidden += n->Hidden ? 1 : 0;
		EXPECT_NE(0u, scene->nodeShowCategories((quint32)id) & showBit(ShowBones)) << n->Name.toStdString();
		EXPECT_TRUE(scene->viewNodes((quint32)id, false).contains(HelperViewNodeBase + (quint32)id));
		if (bone & NLMTLDOC::SceneHelperBoneRoot)
		{
			EXPECT_EQ(0u, root) << "a second root";
			root = (quint32)id;
		}
	}
	ASSERT_GT(bones.size(), 50u);
	ASSERT_NE(0u, root);
	EXPECT_TRUE(NLMTLDOC::nodeNameIsSkeletonRoot(doc->sceneNode(root)->Name.toStdString()));
	EXPECT_TRUE(window->showAction(ShowBones)->text().endsWith(startHidden == 0 ? QString("(%1)").arg(bones.size())
	                                                                            : QString("(%1, %2 hidden in the file)").arg(bones.size()).arg(startHidden)))
	    << window->showAction(ShowBones)->text().toStdString();

	// not drawn until the category is checked
	f.settle(300);
	const QImage exported = f.frame();
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
	const quint32 helper = HelperViewNodeBase + root;
	EXPECT_FALSE(binding->isNodeDrawn(helper));
	const bool dirty = doc->isDirty();
	window->showAction(ShowBones)->trigger();
	window->viewport()->core().frameAll();
	f.settle(300);
	const QImage withBones = f.frame();
	ASSERT_FALSE(withBones.isNull());
	EXPECT_TRUE(withBones.save(QString("%1/show_bones.png").arg(reviewDisplayDir())));
	uint boneHelpers = 0, rootHelpers = 0;
	NLMISC::CVector rootPlace = NLMISC::CVector::Null;
	for (const SViewHelper &h : core.helpers().helpers())
	{
		if (h.Kind != HelperBone && h.Kind != HelperBoneRoot)
			continue;
		++boneHelpers;
		if (h.Kind == HelperBoneRoot)
		{
			++rootHelpers;
			rootPlace = h.Position;
			EXPECT_EQ(helper, h.ViewNode);
			EXPECT_FALSE(h.Links.empty()) << "the root has children";
		}
	}
	EXPECT_EQ((uint)bones.size(), boneHelpers);
	EXPECT_EQ(1u, rootHelpers);
	EXPECT_EQ((uint)bones.size() - startHidden, core.helpersDrawn().Helpers);
	EXPECT_EQ(0u, core.helpersDrawn().Icons) << "a bone is lines";
	EXPECT_GT(core.helpersDrawn().Lines, (uint)bones.size() * 4) << "a diamond at each joint and the lines to the children";
	EXPECT_FALSE(withBones == exported) << "the bones show";
	EXPECT_TRUE(binding->isNodeDrawn(helper));
	EXPECT_EQ(dirty, doc->isDirty()) << "the filter is no edit";
	{
		const QModelIndex row = panel->model()->indexOfNode(root);
		EXPECT_TRUE(row.sibling(row.row(), CSceneTreeModel::ColumnShown).data(CSceneTreeModel::DrawsRole).toBool()) << "a bone that is drawn has an eye";
	}

	// a click at the root selects a bone (the root, or a bone of a line through its place); the eye of the root hides it
	float x = 0.f, y = 0.f, depth = 0.f;
	ASSERT_TRUE(core.helpers().project(rootPlace, x, y, depth));
	ASSERT_TRUE(x >= 0.f && y >= 0.f && x < (float)core.width() && y < (float)core.height()) << x << ", " << y;
	f.controller()->selectNodes(std::vector<quint32>());
	f.settle(100);
	f.frame();
	const quint32 picked = core.helpers().pick((int)x, (int)y);
	ASSERT_NE(0u, picked) << "nothing is picked at the joint of the root";
	f.controller()->clickView(QPoint((int)x, (int)y));
	ASSERT_EQ(1u, scene->selectedNodes().size());
	EXPECT_EQ(picked - HelperViewNodeBase, scene->selectedNodes()[0]);
	EXPECT_NE(0u, doc->sceneNode(scene->selectedNodes()[0])->Helpers & (NLMTLDOC::SceneHelperBone | NLMTLDOC::SceneHelperBoneRoot));
	f.controller()->setNodesShown(std::vector<quint32>(1, root), false);
	f.settle(100);
	f.frame();
	EXPECT_EQ((uint)bones.size() - startHidden - 1, core.helpersDrawn().Helpers);
	EXPECT_FALSE(binding->isNodeDrawn(helper));
	f.controller()->setNodesShown(std::vector<quint32>(1, root), true);

	// the category off again: nothing of it is drawn
	window->showAction(ShowBones)->trigger();
	f.settle(100);
	f.frame();
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
}

// Bone Scale References and Radial Normal Pivots of the view filter: a bone with a line to the node it takes its scale
// from (the reference rig of the female skeleton, outside the walk from Bip01, placed by the walk of its own tree), a
// bone whose name with the extension names several nodes with the red question mark, counted by the entry; the pivot of
// the baobab with a line to the middle of the mesh that names it, picked
TEST(CUTMtledReviewDisplay, theViewFilterDrawsTheBoneScaleReferencesAndThePivots)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString skeleton = "stuff/fyros/agents/actors/female/animation/skeletons/fy_hof_skel_big.max";
	const QString baobab = "stuff/fyros/decors/vegetations/fy_s1_baobab_a.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(skeleton, error)) << error.toStdString();
	ASSERT_TRUE(f.Project.copyCorpusFile(baobab, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	CMainWindow *window = f.window();
	CViewportCore &core = window->viewport()->core();

	// the skeleton: its bones with a reference, the problems among them
	ASSERT_TRUE(f.open(skeleton, error)) << error.toStdString();
	{
		NLMTLDOC::CDocument *doc = f.document();
		IEditorScene *scene = f.controller()->activeScene();
		uint withReference = 0, problems = 0;
		for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		{
			const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
			if (!(n->Helpers & NLMTLDOC::SceneHelperBoneScale))
				continue;
			++withReference;
			EXPECT_NE(0u, scene->nodeShowCategories((quint32)id) & showBit(ShowBoneScale));
			if (n->HelperProblems & NLMTLDOC::SceneHelperBoneScale)
			{
				++problems;
				EXPECT_EQ(showBit(ShowBoneScale), scene->nodeUnresolvedCategories((quint32)id) & showBit(ShowBoneScale));
				// (the Node page says which name)
				bool said = false;
				for (const NLMTLDOC::SNodePropProblem &problem : scene->nodePropProblems((quint32)id))
					said = said || problem.Prop == NLSCENEPROPS::BoneScaleNameExt;
				EXPECT_TRUE(said) << n->Name.toStdString();
			}
		}
		ASSERT_GT(withReference, 50u);
		ASSERT_GT(problems, 0u) << "the female skeleton has bones whose reference names two nodes";
		std::cout << "[ INFO     ] " << withReference << " bones with a bone scale reference, " << problems << " of them naming no node or several" << std::endl;
		EXPECT_TRUE(window->showAction(ShowBoneScale)->text().contains(QString("(%1").arg(withReference))) << window->showAction(ShowBoneScale)->text().toStdString();
		EXPECT_TRUE(window->showAction(ShowBoneScale)->text().contains(QString("%1 name%2 no node").arg(problems).arg(problems == 1 ? "s" : ""))) << window->showAction(ShowBoneScale)->text().toStdString();
		EXPECT_TRUE(window->showAction(ShowBoneScale)->toolTip().contains("The export does not use them")) << window->showAction(ShowBoneScale)->toolTip().toStdString();
		uint markers = 0, marked = 0, linked = 0;
		for (const SViewHelper &h : core.helpers().helpers())
		{
			if (h.Kind != HelperBoneScale)
				continue;
			++markers;
			marked += h.Problem ? 1 : 0;
			linked += !h.Problem && h.Links.size() == 1 ? 1 : 0;
			if (!h.Problem && !h.Links.empty())
				EXPECT_GT((h.Links[0] - h.Position).norm(), 0.f) << "the reference stands apart from its bone";
		}
		EXPECT_EQ(withReference, markers) << "a marker per bone with a reference";
		EXPECT_EQ(problems, marked) << "the problem marks";
		EXPECT_GT(linked, 0u) << "no reference node is placed (the walk of its own tree)";
		window->showAction(ShowBoneScale)->trigger();
		window->viewport()->core().frameAll();
		f.settle(300);
		const QImage withReferences = f.frame();
		EXPECT_TRUE(withReferences.save(QString("%1/show_bone_scale.png").arg(reviewDisplayDir())));
		EXPECT_GE(core.helpersDrawn().Helpers, markers - 1);
		EXPECT_GT(core.helpersDrawn().Icons, 0u);
		window->showExportedOnlyAction()->trigger();
	}

	// the baobab: its pivot Dummy01, named by the trunk, with a line to the middle of the shape of the trunk
	ASSERT_TRUE(f.open(baobab, error)) << error.toStdString();
	{
		NLMTLDOC::CDocument *doc = f.document();
		IEditorScene *scene = f.controller()->activeScene();
		quint32 pivot = 0, trunk = 0;
		for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		{
			if (doc->sceneNode(id)->Name == "Dummy01")
				pivot = (quint32)id;
			if (doc->sceneNode(id)->Name == "FY_S1_baobab_A")
				trunk = (quint32)id;
		}
		ASSERT_NE(0u, pivot);
		ASSERT_NE(0u, trunk);
		EXPECT_NE(0u, doc->sceneNode(pivot)->Helpers & NLMTLDOC::SceneHelperPivot);
		EXPECT_EQ(0u, doc->sceneNode(trunk)->Helpers & NLMTLDOC::SceneHelperPivot) << "the mesh that names a pivot has no mark of its own";
		EXPECT_TRUE(window->showAction(ShowPivots)->text().endsWith("(1)")) << window->showAction(ShowPivots)->text().toStdString();
		const SViewHelper *mark = nullptr;
		for (const SViewHelper &h : core.helpers().helpers())
			if (h.Kind == HelperPivot)
				mark = &h;
		ASSERT_TRUE(mark);
		EXPECT_EQ(HelperViewNodeBase + pivot, mark->ViewNode);
		ASSERT_EQ(1u, mark->Links.size());
		// the middle of the shape of the trunk
		const NLMTLDOC::SDocShape *shape = nullptr;
		for (int s : doc->sceneNode(trunk)->Shapes)
			if (doc->nodeOfShape(s) == trunk && doc->shapes()[s].Shape)
				shape = &doc->shapes()[s];
		ASSERT_TRUE(shape);
		NLMISC::CAABBox box;
		shape->Shape->getAABBox(box);
		EXPECT_LT((mark->Links[0] - shape->WorldMatrix * box.getCenter()).norm(), 1e-3f);
		window->showAction(ShowPivots)->trigger();
		window->viewport()->core().frameAll();
		f.settle(300);
		const QImage withPivot = f.frame();
		EXPECT_TRUE(withPivot.save(QString("%1/show_pivots.png").arg(reviewDisplayDir())));
		EXPECT_EQ(1u, core.helpersDrawn().Helpers);
		EXPECT_EQ(1u, core.helpersDrawn().Icons);
		float x = 0.f, y = 0.f, depth = 0.f;
		ASSERT_TRUE(core.helpers().project(mark->Position, x, y, depth));
		f.controller()->selectNodes(std::vector<quint32>());
		f.settle(100);
		f.frame();
		EXPECT_EQ(HelperViewNodeBase + pivot, core.helpers().pick((int)x, (int)y));
		f.controller()->clickView(QPoint((int)x, (int)y));
		ASSERT_EQ(1u, scene->selectedNodes().size());
		EXPECT_EQ(pivot, scene->selectedNodes()[0]);
	}
}

// Instance Group Helpers and Particle Systems of the view filter: in a room of the Zorai, the instances of its group
// whose shapes are not their own (a mesh with an Instance shape, two Dummies, the particle system), each an icon with the
// three axes of its node, and the particle system an icon of its own; counted by the entries, drawn while the category is
// checked, picked, off again (which nodes they are is the document test's)
TEST(CUTMtledReviewDisplay, theViewFilterDrawsTheInstancesAndTheParticleSystems)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/zorai/decors/constructions/salle_npc/zo_bt_piece_npc.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	// (and the file its XRef objects show: the lift, its Dummies and its mesh)
	ASSERT_TRUE(f.Project.copyCorpusFile("stuff/zorai/decors/constructions/zo_acc_ascenseur.max", error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CViewportCore &core = window->viewport()->core();

	std::vector<quint32> instances, shownInstances, particles;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
		EXPECT_EQ((n->Helpers & NLMTLDOC::SceneHelperInstance) != 0, (scene->nodeShowCategories((quint32)id) & showBit(ShowInstances)) != 0) << n->Name.toStdString();
		EXPECT_EQ((n->Helpers & NLMTLDOC::SceneHelperParticles) != 0, (scene->nodeShowCategories((quint32)id) & showBit(ShowParticles)) != 0) << n->Name.toStdString();
		if (n->Helpers & NLMTLDOC::SceneHelperInstance)
		{
			instances.push_back((quint32)id);
			// (the helpers of a node the file hides start hidden, but those of a particle system the view draws)
			if (!n->Hidden || (n->Helpers & NLMTLDOC::SceneHelperParticles))
				shownInstances.push_back((quint32)id);
		}
		if (n->Helpers & NLMTLDOC::SceneHelperParticles)
			particles.push_back((quint32)id);
	}
	ASSERT_EQ(4u, instances.size());
	ASSERT_EQ(1u, particles.size());
	ASSERT_FALSE(shownInstances.empty());
	const uint hiddenInstances = (uint)(instances.size() - shownInstances.size());
	EXPECT_TRUE(window->showAction(ShowInstances)->text().endsWith(hiddenInstances == 0 ? QString("(4)") : QString("(4, %1 hidden in the file)").arg(hiddenInstances)))
	    << window->showAction(ShowInstances)->text().toStdString();
	EXPECT_TRUE(window->showAction(ShowParticles)->text().contains("(1")) << window->showAction(ShowParticles)->text().toStdString();

	// the particle systems are shown by default, with what the game draws; the instances not until their category is checked
	EXPECT_NE(0u, window->viewportOptions().Shown & showBit(ShowParticles));
	window->showAction(ShowParticles)->trigger();
	f.settle(300);
	const QImage exported = f.frame();
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
	window->showAction(ShowInstances)->trigger();
	window->viewport()->core().frameAll();
	f.settle(300);
	const QImage withInstances = f.frame();
	ASSERT_FALSE(withInstances.isNull());
	EXPECT_TRUE(withInstances.save(QString("%1/show_instances.png").arg(reviewDisplayDir())));
	const SViewHelper *first = nullptr;
	uint instanceHelpers = 0;
	for (const SViewHelper &h : core.helpers().helpers())
	{
		if (h.Kind != HelperInstance)
			continue;
		++instanceHelpers;
		EXPECT_EQ(3u, h.Axes.size()) << "the three axes of the node";
		if (h.ViewNode == HelperViewNodeBase + shownInstances[0])
			first = &h;
	}
	EXPECT_EQ(4u, instanceHelpers);
	EXPECT_EQ((uint)shownInstances.size(), core.helpersDrawn().Helpers);
	EXPECT_EQ((uint)shownInstances.size(), core.helpersDrawn().Icons);
	EXPECT_EQ(3u * (uint)shownInstances.size(), core.helpersDrawn().Lines) << "a line along each axis";
	EXPECT_FALSE(withInstances == exported) << "the instances show";

	// a click on the icon selects the node
	ASSERT_TRUE(first != nullptr);
	float x = 0.f, y = 0.f, depth = 0.f;
	ASSERT_TRUE(core.helpers().project(first->Position, x, y, depth));
	ASSERT_TRUE(x >= 0.f && y >= 0.f && x < (float)core.width() && y < (float)core.height()) << x << ", " << y;
	f.controller()->selectNodes(std::vector<quint32>());
	f.settle(100);
	f.frame();
	const quint32 picked = core.helpers().pick((int)x, (int)y);
	ASSERT_NE(0u, picked) << "nothing is picked at the icon of an instance";
	f.controller()->clickView(QPoint((int)x, (int)y));
	ASSERT_EQ(1u, scene->selectedNodes().size());
	EXPECT_EQ(picked - HelperViewNodeBase, scene->selectedNodes()[0]);

	// the particle system alone: its icon
	window->showAction(ShowInstances)->trigger();
	window->showAction(ShowParticles)->trigger();
	window->viewport()->core().frameAll();
	f.settle(300);
	const QImage withParticles = f.frame();
	EXPECT_TRUE(withParticles.save(QString("%1/show_particles.png").arg(reviewDisplayDir())));
	// (whether the file hides its node or not: the instance group export writes it either way, as an exported shape is shown)
	EXPECT_EQ(1u, core.helpersDrawn().Helpers);
	EXPECT_EQ(1u, core.helpersDrawn().Icons);
	EXPECT_TRUE(f.controller()->scene()->isParticleSystemDrawn(HelperViewNodeBase + particles[0]));
	EXPECT_EQ(0u, core.helpersDrawn().Lines);
	for (const SViewHelper &h : core.helpers().helpers())
	{
		if (h.Kind != HelperParticles)
			continue;
		EXPECT_EQ(HelperViewNodeBase + particles[0], h.ViewNode);
		EXPECT_FALSE(h.Problem);
	}

	// the category off again: nothing of it is drawn
	window->showAction(ShowParticles)->trigger();
	f.settle(100);
	f.frame();
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
}

// The particle systems of a waterfall of the jungle (the splash at its foot, the spray at its top), each read from its .ps file of the
// particle folders of the project and an instance of NeL's particle system model in the view's scene where the instance group export
// places it: shown by default and counted by the entry, running with the real time while nothing plays (two frames apart differ),
// drawn while the category is checked (the frame without it differs where they are, the icons left out of both), hidden by the eye of
// the node, picked by its icon; a picture for the review
TEST(CUTMtledReviewDisplay, theViewRunsTheParticleSystemsOfAWaterfall)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = NLMTLCORPUS::Waterfall;
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	CSceneBinding *binding = f.controller()->scene();
	CViewportCore &core = window->viewport()->core();
	IEditorScene *scene = f.controller()->activeScene();

	const std::vector<NLMTLDOC::SDocParticleSystem> &systems = doc->particleSystems();
	ASSERT_FALSE(systems.empty());
	const std::vector<quint32> views = binding->particleNodes();
	ASSERT_EQ(systems.size(), views.size()) << "every particle system of the file is in the view";
	for (const NLMTLDOC::SDocParticleSystem &system : systems)
	{
		const quint32 view = HelperViewNodeBase + system.SceneNode;
		EXPECT_TRUE(system.Found.File.startsWith(f.Project.graphics() + "/sfx/", Qt::CaseInsensitive)) << system.Found.File.toStdString();
		ASSERT_NE(0u, binding->particleInstance(view));
		NL3D::UInstance instance = core.instance(binding->particleInstance(view));
		ASSERT_FALSE(instance.empty());
		const NL3D::CParticleSystemModel *model = dynamic_cast<const NL3D::CParticleSystemModel *>(instance.getObjectPtr());
		ASSERT_TRUE(model != nullptr) << "an instance of NeL's particle system model";
		EXPECT_TRUE(dynamic_cast<const NL3D::CParticleSystemShape *>((const NL3D::IShape *)model->Shape) != nullptr);
		EXPECT_LT((instance.getMatrix().getPos() - system.Matrix.getPos()).norm(), 0.001f) << "where the instance group export places it";
		EXPECT_TRUE(binding->isParticleSystemDrawn(view)) << "shown by default";
		EXPECT_NE(0u, scene->nodeShowCategories(system.SceneNode) & showBit(ShowParticles));
	}
	EXPECT_TRUE(window->showAction(ShowParticles)->text().endsWith(QString("(%1)").arg(systems.size()))) << window->showAction(ShowParticles)->text().toStdString();
	EXPECT_FALSE(binding->isAnimationPlaying());

	// the splash at the foot of the waterfall from a few metres, the icons left out (the difference is that of the systems)
	NLMISC::CVector splash = systems[0].Matrix.getPos();
	for (const NLMTLDOC::SDocParticleSystem &system : systems)
		if (QFileInfo(system.Found.File).fileName().toLower() == "ju_waterfall_base.ps")
			splash = system.Matrix.getPos();
	{
		const NLMISC::CVector eye = splash + NLMISC::CVector(0.f, -9.f, 4.f);
		NLMISC::CVector j = splash - eye;
		j.normalize();
		NLMISC::CVector i = j ^ NLMISC::CVector::K;
		i.normalize();
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setRot(i, j, i ^ j, true);
		camera.setPos(eye);
		core.navigation().setMatrix(camera);
		core.navigation().setTarget(splash);
	}
	core.setHelpersEnabled(false);
	f.settle(1500);
	const QImage running = f.frame();
	f.settle(700);
	const QImage later = f.frame();
	window->showAction(ShowParticles)->trigger();
	f.settle(200);
	for (quint32 view : views)
		EXPECT_FALSE(binding->isParticleSystemDrawn(view));
	const QImage without = f.frame();
	window->showAction(ShowParticles)->trigger();
	core.setHelpersEnabled(true);
	f.settle(1500);
	const QImage shown = f.frame();
	ASSERT_FALSE(running.isNull());
	EXPECT_TRUE(shown.save(QString("%1/particles_waterfall.png").arg(reviewDisplayDir())));
	EXPECT_TRUE(running.save(QString("%1/particles_waterfall_no_icons.png").arg(reviewDisplayDir())));
	EXPECT_TRUE(without.save(QString("%1/particles_waterfall_off.png").arg(reviewDisplayDir())));
	EXPECT_GT(differingPixels(running, without), 200) << "the particle systems are drawn";
	EXPECT_GT(differingPixels(running, later), 50) << "they run while nothing plays";

	// the eye of the node hides its system with its icon
	binding->setNodeVisible(views[0], false);
	EXPECT_FALSE(binding->isParticleSystemDrawn(views[0]));
	binding->setNodeVisible(views[0], true);
	EXPECT_TRUE(binding->isParticleSystemDrawn(views[0]));

	// a click on the icon selects the node
	const SViewHelper *icon = nullptr;
	for (const SViewHelper &h : core.helpers().helpers())
		if (h.Kind == HelperParticles && h.ViewNode == views[0])
			icon = &h;
	ASSERT_TRUE(icon != nullptr);
	f.frame();
	float x = 0.f, y = 0.f, depth = 0.f;
	ASSERT_TRUE(core.helpers().project(icon->Position, x, y, depth));
	f.controller()->selectNodes(std::vector<quint32>());
	f.controller()->clickView(QPoint((int)x, (int)y));
	ASSERT_EQ(1u, scene->selectedNodes().size());
	EXPECT_EQ(views[0] - HelperViewNodeBase, scene->selectedNodes()[0]);
}

// Particle systems the view draws none of: a waterfall whose two systems name files that are in none of the particle folders. Each node
// has the problem mark, the entry counts them, the Export line and the Messages tab say where the file was looked for
TEST(CUTMtledReviewDisplay, aParticleSystemNotFoundIsCountedAndSaid)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "landscape/water/datasreusable/waterfall_jungle/waterfall.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	// (the project without a build workspace, which would list the particle folders)
	ASSERT_TRUE(QDir(f.Project.workspace()).removeRecursively());
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	uint systems = 0, unresolved = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const NLMTLDOC::SSceneNode *n = doc->sceneNode(id);
		if (!(n->Helpers & NLMTLDOC::SceneHelperParticles))
			continue;
		++systems;
		if (scene->nodeUnresolvedCategories((quint32)id) & showBit(ShowParticles))
		{
			++unresolved;
			EXPECT_TRUE(n->ExportText.contains("that file is in none of the particle folders")) << n->ExportText.toStdString();
		}
	}
	ASSERT_GT(systems, 0u);
	EXPECT_EQ(systems, unresolved) << "neither file is in the graphics folder";
	EXPECT_TRUE(f.controller()->scene()->particleNodes().empty());
	const QString entry = f.window()->showAction(ShowParticles)->text();
	EXPECT_TRUE(entry.endsWith(QString("(%1, %2 not drawn)").arg(systems).arg(unresolved))) << entry.toStdString();
	EXPECT_TRUE(f.window()->showAction(ShowParticles)->toolTip().contains("not drawn")) << f.window()->showAction(ShowParticles)->toolTip().toStdString();
	uint said = 0;
	for (const SLoadMessage &message : f.active()->loadMessages())
		said += message.Text.contains("is in none of the particle folders") && message.Text.contains("Put ") ? 1 : 0;
	EXPECT_EQ(unresolved, said);
}

// The level selector of the view: the menu offers the levels of the deepest shape of the scene shown (the plant here has two, the
// second a coarse mesh, which the entry says); Finest draws the first level, Level 2 the second, a picture each, the button says
// which; a LOD node selected shows its level while it is selected, the selector staying where it is, and the node with the list
// ends that; By Distance follows the camera
TEST(CUTMtledReviewDisplay, theLodSelectorShowsEachLevel)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	CViewportCore &core = window->viewport()->core();
	int shapeIndex = -1;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
		if (doc->shapes()[s].LodLevels.size() == 2)
			shapeIndex = (int)s;
	ASSERT_GE(shapeIndex, 0) << "the plant gives no multi-LOD shape";
	const NLMTLDOC::SDocShape &shape = doc->shapes()[shapeIndex];
	const quint32 viewNode = (quint32)shapeIndex + 1;
	const quint32 owner = shape.LodLevels[0].Node, lodNode = shape.LodLevels[1].Node;

	// the menu: Finest, By Distance, Level 2 as a coarse mesh; no remark that no shape has levels
	EXPECT_EQ(2u, binding->lodLevels());
	ASSERT_TRUE(window->lodAction(LodFinest) && window->lodAction(LodByDistance) && window->lodAction(2));
	EXPECT_EQ(nullptr, window->lodAction(3));
	EXPECT_TRUE(window->lodAction(LodFinest)->isChecked());
	EXPECT_TRUE(window->lodAction(2)->text().contains("(coarse mesh)")) << window->lodAction(2)->text().toStdString();
	EXPECT_TRUE(window->lodAction(2)->toolTip().contains("A coarse mesh level")) << window->lodAction(2)->toolTip().toStdString();
	for (QAction *action : window->lodMenu()->actions())
		EXPECT_FALSE(action->text().contains("no shape of this file")) << action->text().toStdString();
	EXPECT_EQ(QString("LOD: Finest"), window->lodButton()->text());

	// Finest: the first level; Level 2: the second, another picture; the box of the framing follows the level
	window->viewport()->core().frameAll();
	f.settle(300);
	EXPECT_EQ(0u, binding->lodShownOfNode(viewNode));
	NLMISC::CAABBox finestBox;
	ASSERT_TRUE(core.instanceBounds(std::vector<uint32>(1, binding->instanceOfNode(viewNode)), finestBox));
	const QImage finest = f.frame();
	EXPECT_TRUE(finest.save(QString("%1/show_lod_finest.png").arg(reviewDisplayDir())));
	window->lodAction(2)->trigger();
	EXPECT_EQ(2, window->viewportOptions().Lod);
	EXPECT_EQ(QString("LOD: Level 2"), window->lodButton()->text());
	f.settle(300);
	EXPECT_EQ(1u, binding->lodShownOfNode(viewNode));
	NLMISC::CAABBox secondBox;
	ASSERT_TRUE(core.instanceBounds(std::vector<uint32>(1, binding->instanceOfNode(viewNode)), secondBox));
	EXPECT_FALSE(finestBox.getMin() == secondBox.getMin() && finestBox.getMax() == secondBox.getMax()) << "the box is that of the level shown";
	const QImage second = f.frame();
	EXPECT_TRUE(second.save(QString("%1/show_lod_level2.png").arg(reviewDisplayDir())));
	EXPECT_FALSE(second == finest) << "the second level is another picture";
	window->lodAction(LodFinest)->trigger();
	f.settle(200);
	EXPECT_EQ(0u, binding->lodShownOfNode(viewNode));
	EXPECT_EQ(QString("LOD: Finest"), window->lodButton()->text());

	// a LOD node selected shows its level in the shape it is a slot of, the selector staying where it is
	f.controller()->selectNodes(std::vector<quint32>(1, lodNode));
	f.settle(300);
	EXPECT_EQ(2u, binding->lodOfSelection());
	EXPECT_EQ(1u, binding->lodShownOfNode(viewNode));
	EXPECT_EQ(QString("LOD: Finest (level 2 of the selection)"), window->lodButton()->text());
	EXPECT_TRUE(window->lodAction(LodFinest)->isChecked());
	EXPECT_FALSE(f.frame() == finest) << "the selected LOD node shows its level";
	// the node with the list is the first level of its own: it ends that
	f.controller()->selectNodes(std::vector<quint32>(1, owner));
	f.settle(300);
	EXPECT_EQ(0u, binding->lodOfSelection());
	EXPECT_EQ(0u, binding->lodShownOfNode(viewNode));
	EXPECT_EQ(QString("LOD: Finest"), window->lodButton()->text());
	f.controller()->selectNodes(std::vector<quint32>());
	(void)scene;

	// By Distance: the level follows the camera, the first near the shape and the second beyond the range of the first
	window->lodAction(LodByDistance)->trigger();
	f.settle(100);
	EXPECT_TRUE(core.lodByDistance());
	const NLMISC::CVector at = shape.WorldMatrix.getPos();
	const auto level = [&](float distance) {
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setPos(at + NLMISC::CVector(0.f, -distance, 0.f));
		core.navigation().setMatrix(camera);
		f.settle(100);
		f.frame();
		return binding->lodShownOfNode(viewNode);
	};
	const float reach = shape.LodLevels[0].DistMax;
	EXPECT_EQ(0u, level(0.2f * reach)) << "near: the first level";
	if (shape.LodLevels[1].DistMax > reach)
		EXPECT_EQ(1u, level(0.5f * (reach + shape.LodLevels[1].DistMax))) << "beyond the first level's range: the second";
}

// LOD Nodes of the view filter: a row of numbered marks at a shape that has levels (1 the node with the LOD list, 2 its LOD node), the
// entry counting the nodes of the levels; a click on a mark selects the node of that level, and the view then shows that level of the
// shape; the category off again draws nothing
TEST(CUTMtledReviewDisplay, theLodMarksSelectTheLevels)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	CViewportCore &core = window->viewport()->core();
	int shapeIndex = -1;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
		if (doc->shapes()[s].LodLevels.size() == 2)
			shapeIndex = (int)s;
	ASSERT_GE(shapeIndex, 0) << "the plant gives no multi-LOD shape";
	const quint32 viewNode = (quint32)shapeIndex + 1;
	const quint32 first = doc->shapes()[shapeIndex].LodLevels[0].Node, second = doc->shapes()[shapeIndex].LodLevels[1].Node;
	ASSERT_NE(0u, first);
	ASSERT_NE(0u, second);

	// the category is the nodes of the levels, and no other
	uint marked = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const bool level = (quint32)id == first || (quint32)id == second;
		EXPECT_EQ(level, (scene->nodeShowCategories((quint32)id) & showBit(ShowLods)) != 0) << doc->sceneNode(id)->Name.toStdString();
		marked += level ? 1 : 0;
	}
	EXPECT_EQ(2u, marked);
	EXPECT_TRUE(window->showAction(ShowLods)->text().contains("(2")) << window->showAction(ShowLods)->text().toStdString();
	// not drawn until the category is checked; the marks of a node the file hides start hidden, its eye shows them
	f.settle(300);
	f.frame();
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
	window->showAction(ShowLods)->trigger();
	for (quint32 node : { first, second })
		binding->setNodeVisible(HelperViewNodeBase + node, true);
	window->viewport()->core().frameAll();
	f.settle(300);
	const QImage withMarks = f.frame();
	EXPECT_TRUE(withMarks.save(QString("%1/show_lods.png").arg(reviewDisplayDir())));
	EXPECT_EQ(2u, core.helpersDrawn().Helpers);
	EXPECT_EQ(2u, core.helpersDrawn().Icons);
	const SViewHelper *marks[2] = { nullptr, nullptr };
	for (const SViewHelper &h : core.helpers().helpers())
		if (h.Kind == HelperLodLevel && h.Level >= 1 && h.Level <= 2)
			marks[h.Level - 1] = &h;
	ASSERT_TRUE(marks[0] && marks[1]);
	EXPECT_EQ(HelperViewNodeBase + first, marks[0]->ViewNode);
	EXPECT_EQ(HelperViewNodeBase + second, marks[1]->ViewNode);
	EXPECT_EQ(viewNode, marks[1]->Group);

	// a click on the mark of level 2 selects the node of the level, and the shape shows that level; a click on the mark of level 1 shows
	// the first again
	const auto markPixel = [&](uint level, int &x, int &y) {
		float px = 0.f, py = 0.f, depth = 0.f;
		ASSERT_TRUE(core.helpers().project(marks[0]->Position, px, py, depth));
		x = (int)px + (int)((float)(level - 1) * (float)(CHelperOverlay::IconPixels + 2) * core.displayScale());
		y = (int)py;
	};
	int x = 0, y = 0;
	markPixel(2, x, y);
	f.controller()->selectNodes(std::vector<quint32>());
	f.settle(100);
	f.frame();
	EXPECT_EQ(HelperViewNodeBase + second, core.helpers().pick(x, y));
	f.controller()->clickView(QPoint(x, y));
	ASSERT_EQ(1u, scene->selectedNodes().size());
	EXPECT_EQ(second, scene->selectedNodes()[0]);
	f.settle(200);
	EXPECT_EQ(1u, binding->lodShownOfNode(viewNode)) << "the level of the mark shows";
	EXPECT_EQ(2u, binding->lodOfSelection());
	markPixel(1, x, y);
	f.frame();
	f.controller()->clickView(QPoint(x, y));
	ASSERT_EQ(1u, scene->selectedNodes().size());
	EXPECT_EQ(first, scene->selectedNodes()[0]);
	f.settle(200);
	EXPECT_EQ(0u, binding->lodShownOfNode(viewNode));

	// the category off again: nothing of it is drawn
	window->showAction(ShowLods)->trigger();
	f.settle(100);
	f.frame();
	EXPECT_EQ(0u, core.helpersDrawn().Helpers);
}

// LOD Nodes of the view filter and a name of a LOD list that names no node (the birch of the graphics folder names a LOD node it
// does not have; the export leaves that level out): a red question mark at the end of the row of the shape of the node with the
// list, after its numbered marks, under the view node of that node, which a click on it selects; the entry counts the node as one
// that names no node, and its tooltip says where the name is told
TEST(CUTMtledReviewDisplay, aLodListNameThatNamesNoNodeHasTheRedQuestionMark)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/jungle/decors/vegetations/bad_distance_sans_croisillons/fo_s2_birch.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CViewportCore &core = window->viewport()->core();

	// the node with the list, and its multi-LOD shape
	quint32 lister = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const bool problem = (scene->nodeUnresolvedCategories((quint32)id) & showBit(ShowLods)) != 0;
		if (!problem)
			continue;
		EXPECT_EQ(0u, lister) << "a second node with a name that names no node: " << doc->sceneNode(id)->Name.toStdString();
		lister = (quint32)id;
		EXPECT_NE(0u, scene->nodeShowCategories((quint32)id) & showBit(ShowLods));
	}
	ASSERT_NE(0u, lister) << "the birch names no LOD node it does not have";
	int shapeIndex = -1;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
		if (!doc->shapes()[s].LodLevels.empty() && doc->shapes()[s].LodLevels[0].Node == lister)
			shapeIndex = (int)s;
	ASSERT_GE(shapeIndex, 0) << "the node with the list gives no multi-LOD shape";
	const uint levels = (uint)doc->shapes()[shapeIndex].LodLevels.size();
	const uint numbered = levels >= 2 ? levels : 0;
	EXPECT_TRUE(window->showAction(ShowLods)->text().contains("1 names no node")) << window->showAction(ShowLods)->text().toStdString();
	EXPECT_TRUE(window->showAction(ShowLods)->toolTip().contains("a red question mark is drawn on each, and the Node page says which name"))
	    << window->showAction(ShowLods)->toolTip().toStdString();

	// the question mark: after the numbered marks of the row, at the place of the row
	const SViewHelper *question = nullptr;
	const SViewHelper *first = nullptr;
	for (const SViewHelper &h : core.helpers().helpers())
	{
		if (h.Kind != HelperLodLevel)
			continue;
		if (h.Problem)
		{
			EXPECT_EQ(nullptr, question) << "one question mark for the one name";
			question = &h;
		}
		else if (h.Level == 1)
		{
			first = &h;
		}
	}
	ASSERT_TRUE(question);
	EXPECT_EQ(HelperViewNodeBase + lister, question->ViewNode);
	EXPECT_EQ(numbered + 1, question->Level);
	EXPECT_EQ((quint32)shapeIndex + 1, question->Group);
	if (first)
		EXPECT_EQ(0.f, (first->Position - question->Position).norm()) << "the mark is in the row of the shape";

	// drawn in red where its place in the row is; a click on it selects the node with the list
	window->showAction(ShowLods)->trigger();
	f.controller()->scene()->setNodeVisible(HelperViewNodeBase + lister, true);
	window->viewport()->core().frameAll();
	f.settle(300);
	const QImage withMark = f.frame();
	EXPECT_TRUE(withMark.save(QString("%1/show_lods_unresolved.png").arg(reviewDisplayDir())));
	float px = 0.f, py = 0.f, depth = 0.f;
	ASSERT_TRUE(core.helpers().project(question->Position, px, py, depth));
	const float step = (float)(CHelperOverlay::IconPixels + 2) * core.displayScale();
	const int x = (int)px + (int)((float)(question->Level - 1) * step), y = (int)py;
	const int half = (int)(0.4f * (float)CHelperOverlay::IconPixels * core.displayScale());
	uint red = 0;
	for (int dy = -half; dy <= half; ++dy)
	{
		for (int dx = -half; dx <= half; ++dx)
		{
			if (!withMark.rect().contains(x + dx, y + dy))
				continue;
			const QColor c = withMark.pixelColor(x + dx, y + dy);
			red += c.red() > 170 && c.green() < 130 && c.blue() < 130 ? 1 : 0;
		}
	}
	EXPECT_GT(red, 10u) << "no red at the question mark (" << x << ", " << y << ")";
	f.controller()->selectNodes(std::vector<quint32>());
	f.settle(100);
	f.frame();
	EXPECT_EQ(HelperViewNodeBase + lister, core.helpers().pick(x, y));
	f.controller()->clickView(QPoint(x, y));
	ASSERT_EQ(1u, scene->selectedNodes().size());
	EXPECT_EQ(lister, scene->selectedNodes()[0]);
}

// The marks of the view follow the edits that the nodes follow, without the file opened again. The palm tree: a name no node has
// added to its LOD list is a red question mark after the numbered marks of its row; the list of that name alone gives no second level,
// so no numbered mark, and the question mark; the undo gives the marks of the load back. The radial normal row of the mesh that names
// the helper given a name no node has: the problem mark of Radial Pivots at the mesh in place of the marker at the helper; the helper
// renamed to that name: the marker at the helper again, with its line to the mesh
TEST(CUTMtledReviewDisplay, theMarksFollowAnEditOfALodListAndARename)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CViewportCore &core = f.window()->viewport()->core();
	quint32 tree = 0, lod = 0, pivot = 0, mesh = 0;
	NLSCENEPROPS::TNodeProp row = NLSCENEPROPS::RadialNormal28;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const QString name = doc->sceneNode(id)->Name;
		tree = name == "FY_S2_palmtree_A" ? (quint32)id : tree;
		lod = name == "FY_S2_palmtreeA_X" ? (quint32)id : lod;
		pivot = name == "Dummy01" ? (quint32)id : pivot;
		for (int r = NLSCENEPROPS::RadialNormal28; r <= NLSCENEPROPS::RadialNormal31; ++r)
		{
			if (NLMISC::toLowerAscii(doc->nodeProps(id)->value((NLSCENEPROPS::TNodeProp)r).asString()) != "dummy01")
				continue;
			mesh = (quint32)id;
			row = (NLSCENEPROPS::TNodeProp)r;
		}
	}
	ASSERT_NE(0u, tree);
	ASSERT_NE(0u, lod);
	ASSERT_NE(0u, pivot);
	ASSERT_NE(0u, mesh) << "no mesh names the helper as its pivot";

	// the LOD marks of the view: the numbered ones by level, and the question marks
	const auto lodMarks = [&core](std::map<uint, quint32> &numbered, std::vector<SViewHelper> &questions) {
		numbered.clear();
		questions.clear();
		for (const SViewHelper &h : core.helpers().helpers())
		{
			if (h.Kind != HelperLodLevel)
				continue;
			if (h.Problem)
				questions.push_back(h);
			else
				numbered[h.Level] = h.ViewNode;
		}
	};
	const auto setLods = [&](const std::vector<std::string> &names) {
		ASSERT_TRUE(doc->setNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, tree), NLSCENEPROPS::LodNames, NLSCENEPROPS::CPropValue::fromStringList(names), 0, &error))
		    << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	};
	std::map<uint, quint32> numbered;
	std::vector<SViewHelper> questions;
	lodMarks(numbered, questions);
	ASSERT_EQ(2u, numbered.size());
	EXPECT_EQ(HelperViewNodeBase + tree, numbered[1]);
	EXPECT_EQ(HelperViewNodeBase + lod, numbered[2]);
	EXPECT_TRUE(questions.empty());
	// a name no node has after the LOD node: the question mark after the two numbered marks
	setLods({ "FY_S2_palmtreeA_X", "no_such_lod" });
	lodMarks(numbered, questions);
	EXPECT_EQ(2u, numbered.size());
	ASSERT_EQ(1u, questions.size()) << "the question mark of the name is not drawn";
	EXPECT_EQ(HelperViewNodeBase + tree, questions[0].ViewNode);
	EXPECT_EQ(3u, questions[0].Level);
	EXPECT_NE(0u, scene->nodeUnresolvedCategories(tree) & showBit(ShowLods));
	// that name alone: no second level and no numbered mark; the question mark
	setLods({ "no_such_lod" });
	lodMarks(numbered, questions);
	EXPECT_TRUE(numbered.empty()) << "the numbered marks of the levels the list had are drawn";
	ASSERT_EQ(1u, questions.size());
	EXPECT_EQ(HelperViewNodeBase + tree, questions[0].ViewNode);
	EXPECT_EQ(1u, questions[0].Level);
	// both undone: the marks of the load
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	lodMarks(numbered, questions);
	EXPECT_EQ(2u, numbered.size());
	EXPECT_EQ(HelperViewNodeBase + lod, numbered[2]);
	EXPECT_TRUE(questions.empty());
	EXPECT_EQ(0u, scene->nodeUnresolvedCategories(tree) & showBit(ShowLods));

	// the marker of Radial Pivots: at the helper with its line to the mesh, or (problem) the problem mark at the mesh
	const auto expectPivotMark = [&](bool problem) {
		std::vector<SViewHelper> marks;
		for (const SViewHelper &h : core.helpers().helpers())
			if (h.Kind == HelperPivot)
				marks.push_back(h);
		ASSERT_EQ(1u, marks.size());
		EXPECT_EQ(problem, marks[0].Problem);
		EXPECT_EQ(HelperViewNodeBase + (problem ? mesh : pivot), marks[0].ViewNode);
		EXPECT_EQ(problem ? 0u : 1u, marks[0].Links.size());
		EXPECT_EQ(problem, (scene->nodeUnresolvedCategories(mesh) & showBit(ShowPivots)) != 0);
		EXPECT_EQ(!problem, (scene->nodeShowCategories(pivot) & showBit(ShowPivots)) != 0);
	};
	expectPivotMark(false);
	ASSERT_TRUE(doc->setNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, mesh), row, NLSCENEPROPS::CPropValue::fromString("pivot_elsewhere"), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("the row names a name no node has");
		expectPivotMark(true);
	}
	ASSERT_TRUE(doc->renameSceneNode(pivot, "pivot_elsewhere", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("the helper renamed to that name");
		expectPivotMark(false);
	}
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("the rename undone");
		expectPivotMark(true);
	}
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("the edit of the row undone");
		expectPivotMark(false);
	}
}

// A marker an edit gives to a node the file hides starts hidden, as the load shows the helpers of such a node: the view does not
// draw it while the Show entry counts it hidden in the file, until its eye shows it; an eye shown stays so through the edits
// that take the marker away and give it back
TEST(CUTMtledReviewDisplay, aMarkerAnEditGivesToANodeTheFileHidesStartsHidden)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "landscape/water/datasreusable/chute/chutea.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	const CViewportCore &core = f.window()->viewport()->core();
	quint32 box = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		box = doc->sceneNode(id)->Name == "Box02" ? (quint32)id : box;
	ASSERT_NE(0u, box);
	ASSERT_TRUE(doc->sceneNode(box)->Hidden) << "the file hides the node";
	ASSERT_EQ(0u, doc->sceneNode(box)->Helpers) << "the node has a marker at the load";
	const quint32 view = HelperViewNodeBase + box;
	// the LOD Nodes of the view shown
	if (!f.window()->showAction(ShowLods)->isChecked())
		f.window()->showAction(ShowLods)->trigger();
	ASSERT_TRUE(f.window()->showAction(ShowLods)->isChecked());
	const auto questionMarks = [&core, view]() {
		uint n = 0;
		for (const SViewHelper &h : core.helpers().helpers())
			n += (h.Kind == HelperLodLevel && h.Problem && h.ViewNode == view) ? 1 : 0;
		return n;
	};
	const auto setLods = [&](const std::vector<std::string> &names) {
		ASSERT_TRUE(doc->setNodeProp(std::vector<NLMTLDOC::TSceneNodeId>(1, box), NLSCENEPROPS::LodNames, NLSCENEPROPS::CPropValue::fromStringList(names), 0, &error))
		    << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		f.settle(100);
	};
	// a name no node has: the question mark of the list, on a node the file hides
	setLods({ "no_such_lod" });
	ASSERT_EQ(1u, questionMarks());
	EXPECT_NE(0u, scene->nodeStartsHiddenCategories(box) & showBit(ShowLods)) << "the Show entry does not count the marker hidden in the file";
	EXPECT_FALSE(binding->isNodeVisible(view)) << "the marker an edit gave to a node the file hides is not hidden";
	EXPECT_FALSE(core.helpers().isDrawn(view)) << "the marker an edit gave to a node the file hides is drawn";
	// its eye shows it; a second name, both edits undone (no marker) and redone: it stays shown
	binding->setNodeVisible(view, true);
	EXPECT_TRUE(binding->isNodeVisible(view));
	EXPECT_TRUE(core.helpers().isDrawn(view));
	setLods({ "no_such_lod", "no_such_lod_either" });
	EXPECT_EQ(2u, questionMarks());
	EXPECT_TRUE(binding->isNodeVisible(view)) << "an edit hid the marker its eye shows";
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(100);
	EXPECT_EQ(0u, questionMarks());
	doc->undoStack()->redo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(100);
	EXPECT_EQ(1u, questionMarks());
	EXPECT_TRUE(binding->isNodeVisible(view)) << "the marker given back hides what its eye showed";
}

// The Messages tab follows what the load said of the skeleton: Bip01 renamed away, the message of a file without a node named
// Bip01 is in the tab, and its header says that the lines about the skeleton follow a rename; renamed back, the message is gone
TEST(CUTMtledReviewDisplay, theMessagesTabFollowsARenameOfTheRootOfTheSkeleton)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/agents/actors/female/animation/skeletons/fy_hof_skel_big.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	quint32 root = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		root = doc->sceneNode(id)->Name == "Bip01" ? (quint32)id : root;
	ASSERT_NE(0u, root);
	const auto said = [&f]() {
		uint n = 0;
		for (const SLoadMessage &message : f.window()->messagesPanel()->messages())
			n += message.Text.contains("but the file has no node named Bip01") ? 1 : 0;
		return n;
	};
	EXPECT_EQ(0u, said());
	ASSERT_TRUE(doc->renameSceneNode(root, "Bip01_", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(100);
	EXPECT_EQ(1u, said()) << "the Messages tab does not say that the file has no node named Bip01 any more";
	EXPECT_TRUE(f.window()->messagesPanel()->headerInfo()->toolTip().contains("Only those about the skeleton follow a rename of the node Bip01"))
	    << f.window()->messagesPanel()->headerInfo()->toolTip().toStdString();
	ASSERT_TRUE(doc->renameSceneNode(root, "Bip01", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(100);
	EXPECT_EQ(0u, said());
}

// The PACS primitives and the collision meshes of the view filter: a primitive is drawn as the game collides with it,
// a collision mesh in the flat color of its kind and not with its material
TEST(CUTMtledReviewDisplay, theViewFilterDrawsThePacsPrimitivesAndTheCollision)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString pacsFile = "stuff/fyros/decors/vegetations/sans_croisillon/fy_s3_termitiere_b.max";
	const QString collisionFile = "stuff/primes_racines/decors/constructions/ruines/fyros/pr_ruine_fyros_c.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(pacsFile, error)) << error.toStdString();
	ASSERT_TRUE(f.Project.copyCorpusFile(collisionFile, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(pacsFile, error)) << error.toStdString();
	CMainWindow *window = f.window();
	CSceneBinding *binding = f.controller()->scene();
	CViewportCore &core = window->viewport()->core();
	{
		NLMTLDOC::CDocument *doc = f.document();
		IEditorScene *scene = f.controller()->activeScene();
		quint32 primitive = 0;
		for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
			if (doc->sceneNode(id)->Name == "PACS Cyl01")
				primitive = (quint32)id;
		ASSERT_NE(0u, primitive) << "the termite mound has no node PACS Cyl01";
		ASSERT_NE(0u, doc->sceneNode(primitive)->Export & NLMTLDOC::ExportPacs);
		const quint32 helper = HelperViewNodeBase + primitive;
		EXPECT_NE(0u, scene->nodeShowCategories(primitive) & showBit(ShowPacs));
		EXPECT_TRUE(window->showAction(ShowPacs)->text().contains("(")) << window->showAction(ShowPacs)->text().toStdString();
		const SViewHelper *cylinder = nullptr;
		for (const SViewHelper &h : core.helpers().helpers())
			if (h.ViewNode == helper)
				cylinder = &h;
		ASSERT_TRUE(cylinder) << "the view has no helper for the PACS primitive";
		EXPECT_EQ(HelperPacsCylinder, cylinder->Kind);
		EXPECT_GT(cylinder->Length[0], 0.f);
		EXPECT_GT(cylinder->Height, 0.f);
		f.settle(300);
		const QImage exported = f.frame();
		EXPECT_EQ(0u, core.helpersDrawn().Helpers);
		window->showAction(ShowPacs)->trigger();
		f.settle(300);
		const QImage withPacs = f.frame();
		EXPECT_TRUE(withPacs.save(QString("%1/show_pacs.png").arg(reviewDisplayDir())));
		EXPECT_GE(core.helpersDrawn().Helpers, 1u);
		EXPECT_EQ(0u, core.helpersDrawn().Icons) << "a primitive is lines";
		EXPECT_FALSE(withPacs == exported) << "the primitive shows";
		EXPECT_TRUE(binding->isNodeDrawn(helper));
		// in magenta: no pixel of the exported view has the color of the lines, some of this one have
		const auto magenta = [](const QImage &image) {
			int count = 0;
			for (int y = 0; y < image.height(); ++y)
				for (int x = 0; x < image.width(); ++x)
				{
					const QColor c = image.pixelColor(x, y);
					count += c.red() > 170 && c.blue() > 160 && c.green() < 110 ? 1 : 0;
				}
			return count;
		};
		EXPECT_EQ(0, magenta(exported));
		EXPECT_GT(magenta(withPacs), 40);
		// selected by a click on one of its lines: the foot of the cylinder toward the camera
		f.controller()->selectNodes(std::vector<quint32>());
		const NLMISC::CVector toCamera = core.navigation().getViewMatrix().getPos() - cylinder->Position;
		NLMISC::CVector side(toCamera.x, toCamera.y, 0.f);
		side.normalize();
		// (a point of the ring at the foot: nearest to the camera)
		float x = 0.f, y = 0.f, depth = 0.f;
		ASSERT_TRUE(core.helpers().project(cylinder->Position + side * cylinder->Length[0], x, y, depth));
		EXPECT_EQ(helper, core.helpers().pick((int)x, (int)y));
		f.controller()->clickView(QPoint((int)x, (int)y));
		ASSERT_EQ(1u, scene->selectedNodes().size());
		EXPECT_EQ(primitive, scene->selectedNodes()[0]);
		window->showExportedOnlyAction()->trigger();
	}

	// a collision mesh: left out of the exported shapes, drawn in green (an interior) with Collision Interiors
	ASSERT_TRUE(f.open(collisionFile, error)) << error.toStdString();
	{
		NLMTLDOC::CDocument *doc = f.document();
		IEditorScene *scene = f.controller()->activeScene();
		quint32 collision = 0;
		for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
			if (doc->sceneNode(id)->Name == "PR_Ruine_C_col")
				collision = (quint32)id;
		ASSERT_NE(0u, collision) << "the ruin has no node PR_Ruine_C_col";
		const uint32 categories = scene->nodeShowCategories(collision);
		ASSERT_TRUE(categories == showBit(ShowCollisionInterior) || categories == showBit(ShowCollisionExterior)) << categories;
		const TShowCategory category = categories == showBit(ShowCollisionInterior) ? ShowCollisionInterior : ShowCollisionExterior;
		const QVector<quint32> views = scene->viewNodes(collision, false);
		ASSERT_EQ(1, views.size());
		EXPECT_FALSE(binding->isNodeDrawn(views[0]));
		f.settle(300);
		const QImage exported = f.frame();
		// the other collision category shows nothing of it
		window->showAction(category == ShowCollisionInterior ? ShowCollisionExterior : ShowCollisionInterior)->trigger();
		EXPECT_FALSE(binding->isNodeDrawn(views[0]));
		window->showExportedOnlyAction()->trigger();
		window->showAction(category)->trigger();
		EXPECT_TRUE(binding->isNodeDrawn(views[0]));
		f.settle(300);
		const QImage withCollision = f.frame();
		EXPECT_TRUE(withCollision.save(QString("%1/show_collision.png").arg(reviewDisplayDir())));
		EXPECT_FALSE(withCollision == exported);
		// the flat color of its kind, mixed with what it covers: many pixels turn toward green (an interior) or blue (the
		// exterior) and none of them shows a texture of its material
		int toward = 0;
		for (int y = 0; y < withCollision.height(); ++y)
			for (int x = 0; x < withCollision.width(); ++x)
			{
				const QColor before = exported.pixelColor(x, y), now = withCollision.pixelColor(x, y);
				if (before == now)
					continue;
				const int gain = category == ShowCollisionInterior ? (now.green() - before.green()) - (now.red() - before.red())
				                                                   : (now.blue() - before.blue()) - (now.red() - before.red());
				toward += gain > 8 ? 1 : 0;
			}
		EXPECT_GT(toward, 500) << "the collision mesh is not drawn in the color of its kind";
		// it shows no material of the document: a pick on it gives the node and no material
		EXPECT_EQ(0u, binding->materialAt(binding->instanceOfNode(views[0]), 0));
	}
}

// Portals and Clusters of the view filter: a portal and a cluster are drawn in looks of their own, as a collision mesh
// is (flat, lit, translucent: a portal yellow, a cluster cyan), and show no material of the document. A room of the
// Zorai: two clusters and the portal between them
TEST(CUTMtledReviewDisplay, thePortalsAndTheClustersHaveLooksOfTheirOwn)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/zorai/decors/constructions/salle_npc/zo_bt_piece_npc.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.Project.copyCorpusFile("stuff/zorai/decors/constructions/zo_acc_ascenseur.max", error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CMainWindow *window = f.window();
	NLMTLDOC::CDocument *doc = f.document();
	IEditorScene *scene = f.controller()->activeScene();
	CSceneBinding *binding = f.controller()->scene();
	quint32 portal = 0, cluster = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		const uint32 categories = scene->nodeShowCategories((quint32)id);
		if (categories == showBit(ShowPortals))
			portal = (quint32)id;
		if (categories == showBit(ShowClusters) && !cluster)
			cluster = (quint32)id;
	}
	ASSERT_NE(0u, portal) << "the room has no portal";
	ASSERT_NE(0u, cluster) << "the room has no cluster";
	window->viewport()->core().frameAll();
	f.settle(300);
	const QImage exported = f.frame();

	// each in turn: many pixels turn toward its color, and it shows no material of the document
	const struct
	{
		TShowCategory Category;
		quint32 Node;
		const char *Picture;
	} roles[] = { { ShowClusters, cluster, "show_clusters.png" }, { ShowPortals, portal, "show_portals.png" } };
	for (const auto &role : roles)
	{
		const QVector<quint32> views = scene->viewNodes(role.Node, false);
		ASSERT_EQ(1, views.size());
		window->showExportedOnlyAction()->trigger();
		window->showAction(role.Category)->trigger();
		EXPECT_TRUE(binding->isNodeDrawn(views[0]));
		f.settle(300);
		const QImage shown = f.frame();
		EXPECT_TRUE(shown.save(QString("%1/%2").arg(reviewDisplayDir(), role.Picture)));
		int toward = 0;
		for (int y = 0; y < shown.height(); ++y)
			for (int x = 0; x < shown.width(); ++x)
			{
				const QColor before = exported.pixelColor(x, y), now = shown.pixelColor(x, y);
				if (before == now)
					continue;
				const int dr = now.red() - before.red(), dg = now.green() - before.green(), db = now.blue() - before.blue();
				// (a cluster cyan: green and blue gain on red; a portal yellow: red and green gain on blue)
				const int gain = role.Category == ShowClusters ? (dg + db) / 2 - dr : (dr + dg) / 2 - db;
				toward += gain > 8 ? 1 : 0;
			}
		EXPECT_GT(toward, 200) << showCategoryName(role.Category) << " is not drawn in the color of its look";
		EXPECT_EQ(0u, binding->materialAt(binding->instanceOfNode(views[0]), 0)) << showCategoryName(role.Category) << " shows a material";
	}
}

// ---------------------------------------------------------------------------------------------
// The helpers of the view filter with each driver, in a view of its own

namespace {

#ifdef NL_OS_WINDOWS

/// A point light of the file without a range: its icon alone.
SViewHelper lightHelper(quint32 node, const NLMISC::CVector &position)
{
	SViewHelper helper;
	helper.ViewNode = HelperViewNodeBase + node;
	helper.Kind = HelperLight;
	helper.Light = HelperLightPoint;
	helper.Position = position;
	helper.Color = NLMISC::CRGBA(255, 220, 120);
	return helper;
}

/// The pixels of the lines of a PACS primitive drawn in the open: its magenta over the background.
bool isPacsLine(const NLMISC::CRGBA &pixel)
{
	return pixel.R > 170 && pixel.B > 160 && pixel.G < 110;
}

#endif

/// What a surface covers of a helper is still drawn, faintly: a PACS box half behind a wall and half beside it shows its
/// lines in their color beside the wall and, behind it, as a slight turn of the color of the wall toward theirs
void aHelperBehindASurfaceIsDrawnFaintly(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver, 512);
	DISPLAY_OR_SKIP(f);
	const TMaterialId grey = f.Document.addMaterial(flatParams("grey", CColorF(0.6f, 0.6f, 0.6f)));
	NLMISC::CMatrix wall;
	wall.identity();
	wall.scale(2.f);
	// the wall spans -1 to 1 in x and z, at y = 0; the camera looks at it from -y
	f.Document.addNode("wall", buildQuadMesh(), wall, std::vector<TMaterialId>(1, grey));
	f.Binding.setDocument(&f.Document);
	// a box of 1 by 0.5 by 1 m half a metre behind the wall, from x 0.5 to 1.5: a part behind the wall, a part beside it
	SViewHelper box;
	box.ViewNode = HelperViewNodeBase + 1;
	box.Kind = HelperPacsBox;
	box.Position = NLMISC::CVector(1.f, 0.75f, -0.5f);
	box.Length[0] = 1.f;
	box.Length[1] = 0.5f;
	box.Height = 1.f;
	f.Core.setDocumentHelpers(std::vector<SViewHelper>(1, box));
	f.lookFromFront(6.f);
	NLMISC::CBitmap without, with;
	ASSERT_TRUE(f.frame(without));
	EXPECT_EQ(0u, f.Core.helpersDrawn().Helpers);
	f.setOptions([](SViewportOptions &o) { o.Shown |= showBit(ShowPacs); });
	ASSERT_TRUE(f.frame(with));
	f.save(with, "helper_behind_wall");
	EXPECT_EQ(1u, f.Core.helpersDrawn().Helpers);
	// the right edge of the wall on the screen, and its rows
	const int edge = f.pixelOf(NLMISC::CVector(1.f, 0.f, 0.f)).x();
	const int top = f.pixelOf(NLMISC::CVector(0.f, 0.f, 1.f)).y(), bottom = f.pixelOf(NLMISC::CVector(0.f, 0.f, -1.f)).y();
	int faint = 0, otherBehind = 0, strongBeside = 0;
	for (int y = top + 3; y < bottom - 3; ++y)
	{
		for (int x = 0; x < (int)f.Size; ++x)
		{
			if (x >= edge - 3 && x <= edge + 3)
				continue;
			const NLMISC::CRGBA before = without.getPixelColor(x, y), now = with.getPixelColor(x, y);
			if (before == now)
				continue;
			if (x > edge)
			{
				strongBeside += isPacsLine(now) ? 1 : 0;
				continue;
			}
			// behind the wall: toward the magenta of the primitive, by a part of the way
			const int red = (int)now.R - (int)before.R, green = (int)now.G - (int)before.G, blue = (int)now.B - (int)before.B;
			const int change = std::max(red, std::max(-green, blue));
			if (red >= 0 && green <= 0 && blue >= 0 && change >= 3 && change <= 60)
				++faint;
			else
				++otherBehind;
		}
	}
	EXPECT_GT(faint, 60) << "what the wall covers of the primitive is not drawn faintly";
	EXPECT_EQ(0, otherBehind) << "something else than the faint lines is drawn over the wall";
	EXPECT_GT(strongBeside, 60) << "beside the wall the lines are not drawn in their color";
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// More lines than one draw takes with every driver: a thousand PACS cylinders at one place and one more apart, whose
/// lines are the last of the buffer and are drawn like the first
void theLastOfManyHelperLinesIsDrawn(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver, 512);
	DISPLAY_OR_SKIP(f);
	f.Binding.setDocument(&f.Document);
	std::vector<SViewHelper> helpers;
	for (uint i = 0; i <= 1000; ++i)
	{
		SViewHelper cylinder;
		cylinder.ViewNode = HelperViewNodeBase + 1 + i;
		cylinder.Kind = HelperPacsCylinder;
		cylinder.Position = NLMISC::CVector(i < 1000 ? -1.5f : 1.5f, 0.f, -0.5f);
		cylinder.Length[0] = 0.5f;
		cylinder.Height = 1.f;
		helpers.push_back(cylinder);
	}
	f.Core.setDocumentHelpers(helpers);
	f.setOptions([](SViewportOptions &o) { o.Shown |= showBit(ShowPacs); });
	f.lookFromFront(6.f);
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	f.save(frame, "helper_many_lines");
	EXPECT_EQ(1001u, f.Core.helpersDrawn().Helpers);
	EXPECT_GT(f.Core.helpersDrawn().Lines, 65535u) << "the test needs more lines than a draw of the Direct3D driver takes";
	int left = 0, right = 0;
	for (int y = 0; y < (int)f.Size; ++y)
	{
		for (int x = 0; x < (int)f.Size; ++x)
		{
			if (isPacsLine(frame.getPixelColor(x, y)))
				++(x < (int)f.Size / 2 ? left : right);
		}
	}
	EXPECT_GT(left, 150) << "the first cylinders are not drawn";
	EXPECT_GT(right, 150) << "the last cylinder, whose lines are the last of the buffer, is not drawn";
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// The looks of the roles that have one (the collision meshes, the portals, the clusters) are translucent with every
/// driver: what such a node covers is seen through it. A quad of each role in turn before a wall red on the left and blue
/// on the right: through the quad, the left and the right differ by the colours of the wall
void theLooksOfTheRolesAreTranslucent(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(driver, 256);
	DISPLAY_OR_SKIP(f);
	const TMaterialId red = f.Document.addMaterial(flatParams("red", CColorF(1.f, 0.f, 0.f)));
	const TMaterialId blue = f.Document.addMaterial(flatParams("blue", CColorF(0.f, 0.f, 1.f)));
	const TMaterialId grey = f.Document.addMaterial(flatParams("grey", CColorF(0.6f, 0.6f, 0.6f)));
	// the wall half a metre behind the quad, from -1 to 1 in x and -0.5 to 0.5 in z; the quad from -0.6 to 0.6 in both
	NLMISC::CMatrix left, right, quad;
	left.identity();
	left.setPos(NLMISC::CVector(-0.5f, 0.5f, 0.f));
	right.identity();
	right.setPos(NLMISC::CVector(0.5f, 0.5f, 0.f));
	quad.identity();
	quad.scale(1.2f);
	f.Document.addNode("wall_left", buildQuadMesh(), left, std::vector<TMaterialId>(1, red));
	f.Document.addNode("wall_right", buildQuadMesh(), right, std::vector<TMaterialId>(1, blue));
	const quint32 front = f.Document.addNode("front", buildQuadMesh(), quad, std::vector<TMaterialId>(1, grey));
	f.setOptions([](SViewportOptions &o) { o.Shown = ShowEverything; });
	f.lookFromFront(3.f);
	const QPoint leftPixel = f.pixelOf(NLMISC::CVector(-0.3f, 0.f, 0.2f)), rightPixel = f.pixelOf(NLMISC::CVector(0.3f, 0.f, 0.2f));
	const struct
	{
		NLMTLDOC::TShapeRole Role;
		const char *Name;
	} roles[] = { { NLMTLDOC::ShapeCollision, "collision" }, { NLMTLDOC::ShapeCollisionExterior, "collision_exterior" },
		{ NLMTLDOC::ShapePortal, "portal" }, { NLMTLDOC::ShapeCluster, "cluster" } };
	for (const auto &role : roles)
	{
		SCOPED_TRACE(role.Name);
		f.Document.setNodeRole(front, role.Role);
		// the view takes the roles of the nodes when the document is shown
		f.Binding.setDocument(&f.Document);
		NLMISC::CBitmap frame, wall;
		ASSERT_TRUE(f.frame(frame));
		f.save(frame, QString("role_look_%1").arg(role.Name));
		f.Binding.setNodeVisible(front, false);
		ASSERT_TRUE(f.frame(wall));
		f.Binding.setNodeVisible(front, true);
		const NLMISC::CRGBA l = frame.getPixelColor(leftPixel.x(), leftPixel.y()), r = frame.getPixelColor(rightPixel.x(), rightPixel.y());
		const NLMISC::CRGBA wallLeft = wall.getPixelColor(leftPixel.x(), leftPixel.y());
		// the look is drawn over the wall
		const int change = std::max(std::abs((int)l.R - (int)wallLeft.R), std::max(std::abs((int)l.G - (int)wallLeft.G), std::abs((int)l.B - (int)wallLeft.B)));
		EXPECT_GT(change, 30) << "the look is not drawn: " << l.toString() << " over the wall " << wallLeft.toString();
		// and the wall is seen through it: its red on the left, its blue on the right
		EXPECT_GT((int)l.R - (int)r.R, 60) << "the red of the wall is not seen through the look: " << l.toString() << " left, " << r.toString() << " right";
		EXPECT_GT((int)r.B - (int)l.B, 60) << "the blue of the wall is not seen through the look: " << l.toString() << " left, " << r.toString() << " right";
	}
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

} // namespace

TEST(CUTMtledDisplay, helperBehindASurfaceLegacyOpenGl) { aHelperBehindASurfaceIsDrawnFaintly(ViewportOpenGl); }
TEST(CUTMtledDisplay, helperBehindASurfaceOpenGl3) { aHelperBehindASurfaceIsDrawnFaintly(ViewportOpenGl3); }
TEST(CUTMtledDisplay, helperBehindASurfaceDirect3d) { aHelperBehindASurfaceIsDrawnFaintly(ViewportDirect3d); }
TEST(CUTMtledDisplay, manyHelperLinesLegacyOpenGl) { theLastOfManyHelperLinesIsDrawn(ViewportOpenGl); }
TEST(CUTMtledDisplay, manyHelperLinesOpenGl3) { theLastOfManyHelperLinesIsDrawn(ViewportOpenGl3); }
TEST(CUTMtledDisplay, manyHelperLinesDirect3d) { theLastOfManyHelperLinesIsDrawn(ViewportDirect3d); }
TEST(CUTMtledDisplay, roleLooksTranslucentLegacyOpenGl) { theLooksOfTheRolesAreTranslucent(ViewportOpenGl); }
TEST(CUTMtledDisplay, roleLooksTranslucentOpenGl3) { theLooksOfTheRolesAreTranslucent(ViewportOpenGl3); }
TEST(CUTMtledDisplay, roleLooksTranslucentDirect3d) { theLooksOfTheRolesAreTranslucent(ViewportDirect3d); }

// The icon of a light and the reach of a pick are sizes of the screen: at a display scale of 2 they are twice as many
// device pixels, as the outline and the navigation cube are
TEST(CUTMtledDisplay, theHelpersHaveTheirSizeAtTheDisplayScale)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(ViewportOpenGl, 512);
	DISPLAY_OR_SKIP(f);
	f.Binding.setDocument(&f.Document);
	const quint32 light = HelperViewNodeBase + 1;
	f.Core.setDocumentHelpers(std::vector<SViewHelper>(1, lightHelper(1, NLMISC::CVector::Null)));
	f.setOptions([](SViewportOptions &o) { o.Shown |= showBit(ShowLights); });
	f.lookFromFront(6.f);
	const QPoint at = f.pixelOf(NLMISC::CVector::Null);
	const QRect around(at.x() - 60, at.y() - 60, 120, 120);
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	const int wide = drawnBox(frame, f.Core.options().Background, around).width();
	EXPECT_GT(wide, 12);
	EXPECT_LE(wide, (int)CHelperOverlay::IconPixels);
	EXPECT_EQ(light, f.Core.helpers().pick(at.x() + 10, at.y()));
	EXPECT_EQ(0u, f.Core.helpers().pick(at.x() + 20, at.y()));
	f.Core.setDisplayScale(2.f);
	ASSERT_TRUE(f.frame(frame));
	f.save(frame, "helper_icon_scale_2");
	const int wideAtTwo = drawnBox(frame, f.Core.options().Background, around).width();
	EXPECT_GE(wideAtTwo, 2 * wide - 4) << "the icon has the size it has at a display scale of 1";
	EXPECT_LE(wideAtTwo, 2 * (int)CHelperOverlay::IconPixels);
	EXPECT_EQ(light, f.Core.helpers().pick(at.x() + 20, at.y())) << "the icon is picked where it is drawn";
	EXPECT_EQ(0u, f.Core.helpers().pick(at.x() + 30, at.y()));
#else
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

// A pick asks the helpers as they are now, not as the last frame drew them: a category taken out of the view is not
// picked before the next frame, a camera that moved picks where the helper is now, and a pick, which draws a frame of
// its own without the helpers, leaves what the last frame of the view drew of them
TEST(CUTMtledDisplay, aPickTakesTheHelpersAsTheyAreNow)
{
#ifdef NL_OS_WINDOWS
	CDisplayFixture f(ViewportOpenGl, 512);
	DISPLAY_OR_SKIP(f);
	f.Binding.setDocument(&f.Document);
	const quint32 light = HelperViewNodeBase + 1;
	f.Core.setDocumentHelpers(std::vector<SViewHelper>(1, lightHelper(1, NLMISC::CVector::Null)));
	f.setOptions([](SViewportOptions &o) { o.Shown |= showBit(ShowLights); });
	f.lookFromFront(6.f);
	const QPoint at = f.pixelOf(NLMISC::CVector::Null);
	NLMISC::CBitmap frame;
	ASSERT_TRUE(f.frame(frame));
	EXPECT_EQ(1u, f.Core.helpersDrawn().Helpers);
	quint32 node = 0;
	uint index = 0;
	TMaterialId material = 0;
	EXPECT_TRUE(f.Binding.pickPlace(at.x(), at.y(), node, index, material));
	EXPECT_EQ(light, node);
	// a pick beside it draws a frame of codes, without the helpers
	EXPECT_FALSE(f.Binding.pickPlace(8, 8, node, index, material));
	EXPECT_EQ(1u, f.Core.helpersDrawn().Helpers) << "what the last frame of the view drew of the helpers is lost by a pick";
	EXPECT_EQ(1u, f.Core.helpersDrawn().Icons);
	// the category off: no frame is drawn between
	f.setOptions([](SViewportOptions &o) { o.Shown &= ~showBit(ShowLights); });
	f.Binding.pickPlace(at.x(), at.y(), node, index, material);
	EXPECT_NE(light, node) << "a light the view no longer shows is picked until the next frame";
	// on again, and the camera a metre to the side: the helper is picked where it is now
	f.setOptions([](SViewportOptions &o) { o.Shown |= showBit(ShowLights); });
	NLMISC::CMatrix camera = f.Core.navigation().getViewMatrix();
	camera.setPos(camera.getPos() + NLMISC::CVector(1.f, 0.f, 0.f));
	f.Core.navigation().setMatrix(camera);
	f.Core.navigation().setTarget(NLMISC::CVector(1.f, 0.f, 0.f));
	const QPoint moved = f.pixelOf(NLMISC::CVector::Null);
	ASSERT_GT(std::abs(moved.x() - at.x()), 40);
	EXPECT_TRUE(f.Binding.pickPlace(moved.x(), moved.y(), node, index, material));
	EXPECT_EQ(light, node) << "the helper is picked where the last frame drew it, not where it is";
	f.Binding.pickPlace(at.x(), at.y(), node, index, material);
	EXPECT_NE(light, node);
#else
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}
