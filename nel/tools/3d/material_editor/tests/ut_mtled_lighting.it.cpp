/**
 * \file ut_mtled_lighting.it.cpp
 * \brief The lighting of the view: the model and its presets as data, how the lights reach NeL
 * (real pixels of the three drivers in a hidden window), the lights of a file, the Lighting panel,
 * the View > Lighting menu and the settings.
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
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QToolButton>
#include <QUndoStack>

#include "editor_settings.h"
#include "integration_support.h"
#include "test_events.h"
#include "test_tree.h"
#include "ui/lighting_controller.h"
#include "ui/lighting_panel.h"
#include "ui/main_window.h"
#include "widgets/tabbed_panel.h"
#include "ui/material_panel.h"
#include "ui/note_list.h"
#include "ui/session_controller.h"
#include "viewport/file_lights.h"
#include "viewport/hidden_window.h"
#include "viewport/lighting.h"
#include "viewport/lightmap_preview.h"
#include "viewport/sample_renderer.h"
#include "viewport/test_sphere.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/elided_controls.h"
#include "widgets/gradient_slider.h"
#include "widgets/rollout.h"
#include "widgets/spinner.h"

#ifdef NL_MTLED_WITH_ASSIMP
#include "doc/document.h"
#include "viewport/file_lights_assimp.h"
#endif
#ifdef NL_MTLED_WITH_MAX
#include "doc/backend_max.h"
#include "doc/document.h"

#include "../../pipeline_max/scene.h"
#endif

#include <nel/misc/bitmap.h>

#include <nel/3d/material.h>

#include <cmath>
#include <cstring>
#include <iostream>

#include <gtest/gtest.h>

namespace {

const uint32 s_Size = 256;

/// Every light off, the ambient given.
SLighting allOff(const NLMISC::CRGBA &ambient = NLMISC::CRGBA::Black)
{
	SLighting lighting;
	for (SLight &light : lighting.Lights)
		light.Enabled = false;
	lighting.Ambient = ambient;
	return lighting;
}

/// One built-in light alone, white, without specular (so that a highlight does not tell the side).
SLighting only(const char *id, float azimuth, float elevation)
{
	SLighting lighting = allOff();
	SLight *light = lighting.find(id);
	light->Enabled = true;
	light->Azimuth = azimuth;
	light->Elevation = elevation;
	light->Diffuse = NLMISC::CRGBA::White;
	light->Specular = NLMISC::CRGBA::Black;
	return lighting;
}

void enable(SLighting &lighting, const char *id, float azimuth, float elevation)
{
	SLight *light = lighting.find(id);
	light->Enabled = true;
	light->Azimuth = azimuth;
	light->Elevation = elevation;
	light->Diffuse = NLMISC::CRGBA::White;
	light->Specular = NLMISC::CRGBA::Black;
}

void placeCamera(CViewportCore &core, const NLMISC::CVector &position, const NLMISC::CVector &target)
{
	const NLMISC::CVector j = (target - position).normed();
	const NLMISC::CVector i = (j ^ NLMISC::CVector::K).normed();
	const NLMISC::CVector k = i ^ j;
	NLMISC::CMatrix matrix;
	matrix.identity();
	matrix.setRot(i, j, k, true);
	matrix.setPos(position);
	core.navigation().setMatrix(matrix);
	core.navigation().setTarget(target);
}

/// The brightness of four parts of the sphere and of its centre, as the screen shows them.
struct SProbe
{
	float Left = 0.f;
	float Right = 0.f;
	float Top = 0.f;
	float Bottom = 0.f;
	float Centre = 0.f;
};

QPoint pixelOf(CViewportCore &core, const NLMISC::CVector &world, uint32 width, uint32 height)
{
	core.updateFrustum();
	const NLMISC::CMatrix view = core.navigation().getViewMatrix().inverted();
	const NLMISC::CVector p = core.frustum().project(view * world);
	return QPoint((int)(p.x * (float)width), (int)((1.f - p.y) * (float)height));
}

float meanLuma(const NLMISC::CBitmap &frame, const QRect &area)
{
	double sum = 0.0;
	int count = 0;
	for (int y = area.top(); y <= area.bottom(); ++y)
	{
		for (int x = area.left(); x <= area.right(); ++x)
		{
			const NLMISC::CRGBA pixel = frame.getPixelColor(x, y);
			sum += ((double)pixel.R + pixel.G + pixel.B) / 3.0;
			++count;
		}
	}
	return count ? (float)(sum / count) : 0.f;
}

/// A ball of a metre at the origin seen by a camera in a hidden window.
class CLitView
{
public:
	explicit CLitView(TViewportDriver driver)
	    : m_Window(s_Size, s_Size)
	{
		Core.setTestObjectVisible(true);
		if (!m_Window.isValid())
			Error = "the hidden window could not be made";
		else
			Ready = Core.init(driver, m_Window.child(), s_Size, s_Size, Error);
		placeCamera(Core, NLMISC::CVector(0.f, -2.4f, 0.f), NLMISC::CVector::Null);
	}
	~CLitView() { Core.release(); }

	bool frame(const SLighting &lighting, NLMISC::CBitmap &bitmap)
	{
		Core.setLighting(lighting);
		if (!Core.render(false))
			return false;
		Core.readBack(bitmap);
		return bitmap.getWidth() == s_Size && bitmap.getHeight() == s_Size;
	}

	SProbe probe(const NLMISC::CBitmap &frame)
	{
		const NLMISC::CMatrix &camera = Core.navigation().getViewMatrix();
		const QPoint centre = pixelOf(Core, NLMISC::CVector::Null, s_Size, s_Size);
		const QPoint edge = pixelOf(Core, camera.getI() * 0.5f, s_Size, s_Size);
		const int r = std::abs(edge.x() - centre.x());
		const int inner = r * 35 / 100;
		const int outer = r * 75 / 100;
		const int half = r * 20 / 100;
		SProbe p;
		p.Left = meanLuma(frame, QRect(QPoint(centre.x() - outer, centre.y() - half), QPoint(centre.x() - inner, centre.y() + half)));
		p.Right = meanLuma(frame, QRect(QPoint(centre.x() + inner, centre.y() - half), QPoint(centre.x() + outer, centre.y() + half)));
		p.Top = meanLuma(frame, QRect(QPoint(centre.x() - half, centre.y() - outer), QPoint(centre.x() + half, centre.y() - inner)));
		p.Bottom = meanLuma(frame, QRect(QPoint(centre.x() - half, centre.y() + inner), QPoint(centre.x() + half, centre.y() + outer)));
		p.Centre = meanLuma(frame, QRect(QPoint(centre.x() - half, centre.y() - half), QPoint(centre.x() + half, centre.y() + half)));
		return p;
	}

private:
	CHiddenWindow m_Window;

public:
	CViewportCore Core;
	bool Ready = false;
	std::string Error;
};

void savePicture(const NLMISC::CBitmap &bitmap, const QString &name)
{
	CSampleRenderer::toImage(bitmap).save(testOutputDir() + "/" + name);
}

std::string describe(const SProbe &p)
{
	return NLMISC::toString("left %.1f right %.1f top %.1f bottom %.1f centre %.1f", p.Left, p.Right, p.Top, p.Bottom, p.Centre);
}

int indexOf(const SLighting &lighting, const char *id)
{
	return lighting.indexOf(id);
}

void checkDriver(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	CLitView v(driver);
	if (!v.Ready)
	{
		if (v.Error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << v.Error;
		FAIL() << v.Error;
	}
	const QString tag = QString::fromLatin1(viewportDriverName(driver));
	NLMISC::CBitmap frame;

	// nothing lights the ball: black
	ASSERT_TRUE(v.frame(allOff(), frame));
	const SProbe dark = v.probe(frame);
	EXPECT_LT(dark.Centre, 6.f) << describe(dark);

	// the view's key from the camera's left, then from the upper left
	ASSERT_TRUE(v.frame(only("view.key", 90.f, 0.f), frame));
	savePicture(frame, QString("lighting_%1_view_key_left.png").arg(tag));
	const SProbe keyLeft = v.probe(frame);
	EXPECT_GT(keyLeft.Left, keyLeft.Right + 40.f) << describe(keyLeft);
	EXPECT_EQ(v.Core.lightingFrame().SunId, "view.key");
	ASSERT_TRUE(v.frame(only("view.key", 40.f, 35.f), frame));
	const SProbe keyUpperLeft = v.probe(frame);
	EXPECT_GT(keyUpperLeft.Left, keyUpperLeft.Right + 10.f) << describe(keyUpperLeft);
	EXPECT_GT(keyUpperLeft.Top, keyUpperLeft.Bottom + 10.f) << describe(keyUpperLeft);

	// the view's fill, a point light, from the right
	ASSERT_TRUE(v.frame(only("view.fill", -90.f, 0.f), frame));
	savePicture(frame, QString("lighting_%1_view_fill_right.png").arg(tag));
	const SProbe fillRight = v.probe(frame);
	EXPECT_GT(fillRight.Right, fillRight.Left + 40.f) << describe(fillRight);
	EXPECT_TRUE(v.Core.lightingFrame().SunId.empty());
	ASSERT_TRUE(v.Core.lightingReport().Valid);
	EXPECT_EQ(v.Core.lightingReport().Models, 1u);
	EXPECT_EQ(v.Core.lightingReport().Reached[indexOf(v.Core.lighting(), "view.fill")], 1u);

	// the scene's sun from +X: the camera looks along +Y, so +X is on the right
	ASSERT_TRUE(v.frame(only("scene.sun", 0.f, 0.f), frame));
	savePicture(frame, QString("lighting_%1_scene_sun_x.png").arg(tag));
	const SProbe sunFront = v.probe(frame);
	EXPECT_GT(sunFront.Right, sunFront.Left + 40.f) << describe(sunFront);
	// the scene's fill from the front right, as placed by default
	ASSERT_TRUE(v.frame(only("scene.fill", 300.f, 20.f), frame));
	const SProbe sceneFill = v.probe(frame);
	EXPECT_GT(sceneFill.Right, sceneFill.Left + 20.f) << describe(sceneFill);

	// the camera goes round to the other side (+Y looking along -Y: +X is on the left now)
	placeCamera(v.Core, NLMISC::CVector(0.f, 2.4f, 0.f), NLMISC::CVector::Null);
	// a view light keeps its side
	ASSERT_TRUE(v.frame(only("view.key", 90.f, 0.f), frame));
	const SProbe keyBehind = v.probe(frame);
	EXPECT_GT(keyBehind.Left, keyBehind.Right + 40.f) << describe(keyBehind);
	// a scene light stays in the world
	ASSERT_TRUE(v.frame(only("scene.sun", 0.f, 0.f), frame));
	savePicture(frame, QString("lighting_%1_scene_sun_x_from_behind.png").arg(tag));
	const SProbe sunBehind = v.probe(frame);
	EXPECT_GT(sunBehind.Left, sunBehind.Right + 40.f) << describe(sunBehind);
	// the back light (behind the ball, from +X+Y and above) lights the side seen from there
	ASSERT_TRUE(v.frame(only("scene.back", 50.f, 40.f), frame));
	const SProbe back = v.probe(frame);
	EXPECT_GT(back.Left, back.Right + 20.f) << describe(back);
	EXPECT_GT(back.Top, back.Bottom + 10.f) << describe(back);
	placeCamera(v.Core, NLMISC::CVector(0.f, -2.4f, 0.f), NLMISC::CVector::Null);

	// several lights together: the key on the left and the fill on the right light both sides
	SLighting both = allOff();
	enable(both, "view.key", 90.f, 0.f);
	enable(both, "view.fill", -90.f, 0.f);
	ASSERT_TRUE(v.frame(both, frame));
	savePicture(frame, QString("lighting_%1_key_and_fill.png").arg(tag));
	const SProbe together = v.probe(frame);
	EXPECT_GT(together.Left, fillRight.Left + 30.f) << describe(together);
	EXPECT_GT(together.Right, keyLeft.Right + 30.f) << describe(together);

	// the ambient alone: flat
	ASSERT_TRUE(v.frame(allOff(NLMISC::CRGBA(200, 200, 200)), frame));
	savePicture(frame, QString("lighting_%1_ambient_only.png").arg(tag));
	const SProbe flat = v.probe(frame);
	EXPECT_NEAR(flat.Left, flat.Right, 6.f) << describe(flat);
	EXPECT_NEAR(flat.Top, flat.Bottom, 6.f) << describe(flat);
	// the ball's ambient material (160) times the ambient (200 / 255)
	EXPECT_NEAR(flat.Centre, 160.f * 200.f / 255.f, 16.f) << describe(flat);

	// two directional lights: the scene's sun is the sun, the view's key a point light far along its
	// direction; both reach the ball
	SLighting suns = allOff();
	enable(suns, "scene.sun", 0.f, 0.f);
	enable(suns, "view.key", 90.f, 0.f);
	ASSERT_TRUE(v.frame(suns, frame));
	const std::vector<TLightRole> roles = lightRoles(suns);
	EXPECT_EQ(roles[indexOf(suns, "scene.sun")], RoleSun);
	EXPECT_EQ(roles[indexOf(suns, "view.key")], RoleFarPoint);
	const SProbe twoSuns = v.probe(frame);
	EXPECT_GT(twoSuns.Left, dark.Left + 40.f) << describe(twoSuns);
	EXPECT_GT(twoSuns.Right, dark.Right + 40.f) << describe(twoSuns);
	EXPECT_EQ(v.Core.lightingReport().Reached[indexOf(suns, "view.key")], 1u);
	EXPECT_EQ(v.Core.lightingReport().ModelsMerging, 0u);

	// the engine's limit: the sun and four point light models (the view's key far away, the three
	// point lights), three per model as in the game: more lights than slots, all of the same
	// influence (no attenuation), so the lighting manager merges all four into the ambient
	SLighting many = allOff();
	enable(many, "scene.sun", 0.f, 60.f);
	enable(many, "view.key", 90.f, 0.f);
	enable(many, "view.fill", -90.f, 0.f);
	enable(many, "scene.fill", 300.f, 20.f);
	enable(many, "scene.back", 50.f, 40.f);
	many.LightsPerModel = 3;
	ASSERT_TRUE(v.frame(many, frame));
	savePicture(frame, QString("lighting_%1_limit_3.png").arg(tag));
	const NLMISC::CBitmap mergedFrame = frame;
	SLightingReport report = v.Core.lightingReport();
	EXPECT_EQ(v.Core.lightingFrame().pointLightModels(), 4u);
	EXPECT_EQ(report.ModelsMerging, 1u);
	uint reached = 0;
	for (const char *id : { "view.key", "view.fill", "scene.fill", "scene.back" })
		reached += report.Reached[indexOf(many, id)];
	EXPECT_EQ(reached, 0u) << "four lights of equal influence for three slots: all merged";
	many.LightsPerModel = 6;
	ASSERT_TRUE(v.frame(many, frame));
	savePicture(frame, QString("lighting_%1_limit_6.png").arg(tag));
	report = v.Core.lightingReport();
	EXPECT_EQ(report.ModelsMerging, 0u);
	for (const char *id : { "view.key", "view.fill", "scene.fill", "scene.back" })
		EXPECT_EQ(report.Reached[indexOf(many, id)], 1u) << id;
	int differing = 0;
	for (uint y = 0; y < s_Size; y += 2)
		for (uint x = 0; x < s_Size; x += 2)
			differing += (std::abs((int)frame.getPixelColor(x, y).R - (int)mergedFrame.getPixelColor(x, y).R) > 8) ? 1 : 0;
	EXPECT_GT(differing, 100);

	// the material samples keep their own lights whatever the view's are
	CSampleRenderer samples;
	samples.setDriver(v.Core.driver(), driver);
	NLMISC::CBitmap before, after;
	std::string error;
	ASSERT_TRUE(v.frame(SLighting(), frame));
	ASSERT_TRUE(samples.render(testObjectMaterial(), 96, before, error)) << error;
	SLighting night;
	applyLightingPreset(night, PresetNight);
	ASSERT_TRUE(v.frame(night, frame));
	ASSERT_TRUE(samples.render(testObjectMaterial(), 96, after, error)) << error;
	ASSERT_EQ(before.getPixels().size(), after.getPixels().size());
	EXPECT_EQ(std::memcmp(&before.getPixels()[0], &after.getPixels()[0], before.getPixels().size()), 0) << "a sample changed with the view's lights";
	v.Core.render(true);
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// A glTF of one quad and `count` point lights of KHR_lights_punctual in a grid in front of it, named `name` and their number.
QString writeManyLightsGltf(CIntegrationProject &project, const QString &relative, int count, const QString &name = "Lamp")
{
	const QString path = project.file(relative);
	QDir().mkpath(QFileInfo(path).absolutePath());
	const float positions[] = { -0.5f, 0.f, 0.f, 0.5f, 0.f, 0.f, 0.5f, 0.f, 1.f, -0.5f, 0.f, 1.f };
	const float normals[] = { 0.f, -1.f, 0.f, 0.f, -1.f, 0.f, 0.f, -1.f, 0.f, 0.f, -1.f, 0.f };
	const quint16 indices[] = { 0, 1, 2, 0, 2, 3 };
	const QByteArray buffer = QByteArray((const char *)positions, sizeof(positions)) + QByteArray((const char *)normals, sizeof(normals))
	    + QByteArray((const char *)indices, sizeof(indices));
	QStringList lights, nodes, refs;
	nodes << "{\"name\":\"Wall\",\"mesh\":0}";
	refs << "0";
	for (int i = 0; i < count; ++i)
	{
		lights << QString("{\"type\":\"point\",\"color\":[1,0.9,0.7],\"intensity\":1,\"range\":0.5}");
		nodes << QString("{\"name\":\"%1%2\",\"translation\":[%3,-0.3,%4],\"extensions\":{\"KHR_lights_punctual\":{\"light\":%5}}}")
		             .arg(name)
		             .arg(i)
		             .arg((i % 40) * 0.025 - 0.5)
		             .arg((i / 40) * 0.025)
		             .arg(i);
		refs << QString::number(i + 1);
	}
	const QString json = QString("{\"asset\":{\"version\":\"2.0\"},\"extensionsUsed\":[\"KHR_lights_punctual\"],\"extensions\":{\"KHR_lights_punctual\":{\"lights\":[%1]}},"
	                             "\"scene\":0,\"scenes\":[{\"nodes\":[%2]}],\"nodes\":[%3],"
	                             "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2,\"material\":0}]}],"
	                             "\"materials\":[{\"name\":\"Pale\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.9,0.9,0.9,1.0]}}],"
	                             "\"buffers\":[{\"byteLength\":%4,\"uri\":\"data:application/octet-stream;base64,%5\"}],"
	                             "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":48,\"byteLength\":48},"
	                             "{\"buffer\":0,\"byteOffset\":96,\"byteLength\":12}],"
	                             "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[-0.5,0,0],\"max\":[0.5,0,1]},"
	                             "{\"bufferView\":1,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
	                             "{\"bufferView\":2,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}]}")
	                         .arg(lights.join(','), refs.join(','), nodes.join(','))
	                         .arg(buffer.size())
	                         .arg(QString::fromLatin1(buffer.toBase64()));
	QFile out(path);
	if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
		out.write(json.toUtf8());
	return path;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The model as data

TEST(CUTMtledLighting, builtinLightsAndDefaults)
{
	const SLighting lighting;
	ASSERT_EQ(lighting.Lights.size(), 6u);
	const char *ids[] = { "view.key", "view.fill", "view.camera", "scene.sun", "scene.fill", "scene.back" };
	const TLightSet sets[] = { LightSetView, LightSetView, LightSetView, LightSetScene, LightSetScene, LightSetScene };
	const TLightKind kinds[] = { LightDirectional, LightPoint, LightPoint, LightDirectional, LightPoint, LightPoint };
	for (int i = 0; i < 6; ++i)
	{
		EXPECT_EQ(lighting.Lights[i].Id, ids[i]);
		EXPECT_EQ(lighting.Lights[i].Set, sets[i]);
		EXPECT_EQ(lighting.Lights[i].Kind, kinds[i]);
		// the Scene set can be baked later, the View set cannot
		EXPECT_EQ(lighting.Lights[i].Static, sets[i] == LightSetScene) << ids[i];
	}
	// the camera light is the one dynamic light the engine lets reach lightmapped surfaces: a point
	// light at the camera, off by default, with the attenuation of the game's player light
	const SLight *camera = lighting.find("view.camera");
	EXPECT_TRUE(camera->InfluencesLightmaps);
	EXPECT_TRUE(camera->AtCamera);
	EXPECT_FALSE(camera->Enabled);
	EXPECT_EQ(camera->AttenuationBegin, 12.f);
	EXPECT_EQ(camera->AttenuationEnd, 20.f);
	for (const SLight &light : lighting.Lights)
		EXPECT_EQ(light.InfluencesLightmaps, light.Id == "view.camera") << light.Id;
	EXPECT_EQ(lighting.LightsPerModel, SLighting::GameLightsPerModel);
	EXPECT_FALSE(lighting.Lightmaps);
	EXPECT_EQ(matchingLightingPreset(lighting), (int)PresetNeutralStudio);
	// the key and the fill on, the camera light off
	EXPECT_EQ(lighting.setState(LightSetView), SetPartial);
	EXPECT_EQ(lighting.setState(LightSetScene), SetOff);
	EXPECT_EQ(lighting.setState(LightSetFile), SetEmpty);
	SLight key;
	EXPECT_TRUE(builtinLight("scene.back", key));
	EXPECT_EQ(key.Name, "Back");
	EXPECT_FALSE(builtinLight("file.0", key));

	// names both ways
	for (int s = 0; s < LightSetCount; ++s)
	{
		TLightSet set = LightSetView;
		EXPECT_TRUE(lightSetFromName(lightSetName((TLightSet)s), set));
		EXPECT_EQ((int)set, s);
	}
	for (int p = 0; p < LightingPresetCount; ++p)
	{
		TLightingPreset preset = PresetNeutralStudio;
		EXPECT_TRUE(lightingPresetFromName(lightingPresetName((TLightingPreset)p), preset));
		EXPECT_EQ((int)preset, p);
	}
	TLightingPreset none;
	EXPECT_FALSE(lightingPresetFromName("noon", none));
}

TEST(CUTMtledLighting, presetsSetSwitchesAndColoursOnly)
{
	SLighting lighting;
	// a light of a file and a moved built-in light: presets leave both alone
	SLight lamp;
	lamp.Name = "Lamp";
	lamp.Kind = LightPoint;
	lamp.Diffuse = NLMISC::CRGBA(10, 20, 30);
	lighting.setFileLights(std::vector<SLight>(1, lamp));
	lighting.find("scene.sun")->Azimuth = 123.f;
	lighting.find("file.0")->Enabled = false;
	for (int p = 0; p < LightingPresetCount; ++p)
	{
		applyLightingPreset(lighting, (TLightingPreset)p);
		EXPECT_EQ(matchingLightingPreset(lighting), p) << lightingPresetName((TLightingPreset)p);
		EXPECT_EQ(lighting.find("scene.sun")->Azimuth, 123.f);
		EXPECT_FALSE(lighting.find("file.0")->Enabled);
		EXPECT_TRUE(lighting.find("file.0")->Diffuse == NLMISC::CRGBA(10, 20, 30));
	}
	// Day, Dusk and Night: the sun alone, balanced as the continents (ambient, diffuse, specular)
	applyLightingPreset(lighting, PresetDay);
	EXPECT_EQ(lighting.setState(LightSetView), SetOff);
	EXPECT_TRUE(lighting.find("scene.sun")->Enabled);
	EXPECT_TRUE(lighting.find("scene.sun")->Diffuse == NLMISC::CRGBA(255, 255, 255));
	applyLightingPreset(lighting, PresetNight);
	const SLight *sun = lighting.find("scene.sun");
	EXPECT_GT(sun->Ambient.B, sun->Ambient.R);
	EXPECT_LT(sun->Diffuse.R, 128);
	EXPECT_LT(sun->Specular.R + sun->Specular.G + sun->Specular.B, sun->Diffuse.R + sun->Diffuse.G + sun->Diffuse.B);
	applyLightingPreset(lighting, PresetDusk);
	EXPECT_GT(lighting.find("scene.sun")->Diffuse.R, lighting.find("scene.sun")->Diffuse.B);
	// Flat: no light, the ambient alone
	applyLightingPreset(lighting, PresetFlat);
	for (const SLight &light : lighting.Lights)
		EXPECT_TRUE(!light.builtin() || !light.Enabled) << light.Id;
	EXPECT_TRUE(lighting.Ambient == NLMISC::CRGBA::White);
	// a change of a colour is no preset any more
	lighting.find("view.key")->Diffuse = NLMISC::CRGBA(1, 2, 3);
	EXPECT_EQ(matchingLightingPreset(lighting), -1);

	// the camera light is a working light: on, with a colour and radii of its own, it stays as it is through every
	// preset, which is still recognised
	SLight *camera = lighting.find("view.camera");
	ASSERT_NE(camera, nullptr);
	camera->Enabled = true;
	camera->Diffuse = NLMISC::CRGBA(200, 100, 50);
	camera->AttenuationEnd = 9.f;
	for (int p = 0; p < LightingPresetCount; ++p)
	{
		applyLightingPreset(lighting, (TLightingPreset)p);
		EXPECT_TRUE(lighting.find("view.camera")->Enabled) << lightingPresetName((TLightingPreset)p);
		EXPECT_TRUE(lighting.find("view.camera")->Diffuse == NLMISC::CRGBA(200, 100, 50));
		EXPECT_EQ(lighting.find("view.camera")->AttenuationEnd, 9.f);
		EXPECT_EQ(matchingLightingPreset(lighting), p) << lightingPresetName((TLightingPreset)p);
	}

	// Reset Lighting: the defaults, the light of the file kept and switched on, the camera light off again
	resetLighting(lighting);
	EXPECT_FALSE(lighting.find("view.camera")->Enabled);
	EXPECT_TRUE(lighting.find("view.camera")->Diffuse == SLighting().find("view.camera")->Diffuse);
	EXPECT_EQ(matchingLightingPreset(lighting), (int)PresetNeutralStudio);
	ASSERT_NE(lighting.find("file.0"), nullptr);
	EXPECT_TRUE(lighting.find("file.0")->Enabled);
	EXPECT_EQ(lighting.find("scene.sun")->Azimuth, SLighting().find("scene.sun")->Azimuth);
}

TEST(CUTMtledLighting, setsAreTriState)
{
	SLighting lighting;
	std::vector<SLight> lights(3);
	lights[2].Decoded = false;
	lighting.setFileLights(lights);
	EXPECT_EQ(lighting.lightsOf(LightSetFile).size(), 3u);
	EXPECT_EQ(lighting.find("file.2")->Id, "file.2");
	// a light the decode could not read is off and counts for nothing
	EXPECT_FALSE(lighting.find("file.2")->Enabled);
	EXPECT_EQ(lighting.setState(LightSetFile), SetOn);
	lighting.find("file.0")->Enabled = false;
	EXPECT_EQ(lighting.setState(LightSetFile), SetPartial);
	lighting.setSetEnabled(LightSetFile, false);
	EXPECT_EQ(lighting.setState(LightSetFile), SetOff);
	lighting.setSetEnabled(LightSetFile, true);
	EXPECT_EQ(lighting.setState(LightSetFile), SetOn);
	EXPECT_FALSE(lighting.find("file.2")->Enabled);
	// another model replaces them
	lighting.setFileLights(std::vector<SLight>());
	EXPECT_EQ(lighting.setState(LightSetFile), SetEmpty);
	EXPECT_EQ(lighting.Lights.size(), 6u);
}

TEST(CUTMtledLighting, rolesFollowTheEngine)
{
	SLighting lighting = allOff();
	std::vector<SLight> file(6);
	file[0].Kind = LightDirectional;
	file[1].Kind = LightPoint;
	file[2].Kind = LightSpot;
	file[3].Kind = LightAmbient;
	file[3].AttenuationBegin = 1.f;
	file[3].AttenuationEnd = 2.f;
	file[4].Kind = LightPoint;
	file[4].Realtime = false;
	file[5].Kind = LightAmbient;
	lighting.setFileLights(file);
	std::vector<TLightRole> roles = lightRoles(lighting);
	EXPECT_EQ(roles[lighting.indexOf("file.0")], RoleSun);
	EXPECT_EQ(roles[lighting.indexOf("file.1")], RolePoint);
	EXPECT_EQ(roles[lighting.indexOf("file.2")], RoleSpot);
	EXPECT_EQ(roles[lighting.indexOf("file.3")], RoleAmbientPoint);
	EXPECT_EQ(roles[lighting.indexOf("file.4")], RoleLightmapOnly);
	EXPECT_EQ(roles[lighting.indexOf("file.5")], RoleAmbient);
	EXPECT_EQ(roles[lighting.indexOf("view.key")], RoleOff);
	// the sun of the world first: the Scene set, then the file, then the view
	lighting.find("view.key")->Enabled = true;
	roles = lightRoles(lighting);
	EXPECT_EQ(roles[lighting.indexOf("file.0")], RoleSun);
	EXPECT_EQ(roles[lighting.indexOf("view.key")], RoleFarPoint);
	lighting.find("scene.sun")->Enabled = true;
	roles = lightRoles(lighting);
	EXPECT_EQ(roles[lighting.indexOf("scene.sun")], RoleSun);
	EXPECT_EQ(roles[lighting.indexOf("file.0")], RoleFarPoint);
	EXPECT_EQ(roles[lighting.indexOf("view.key")], RoleFarPoint);
}

TEST(CUTMtledLighting, realisationPlacesTheLights)
{
	SLighting lighting = allOff(NLMISC::CRGBA(10, 10, 10));
	enable(lighting, "scene.sun", 0.f, 0.f);
	enable(lighting, "view.key", 90.f, 0.f);
	enable(lighting, "view.fill", -90.f, 0.f);
	enable(lighting, "scene.fill", 90.f, 0.f);
	lighting.find("scene.sun")->Ambient = NLMISC::CRGBA(20, 0, 0);
	lighting.find("view.key")->Ambient = NLMISC::CRGBA(0, 30, 0);
	lighting.find("view.fill")->Ambient = NLMISC::CRGBA(0, 0, 40);
	SLightingSpace space;
	space.Camera.identity();
	space.Camera.setPos(NLMISC::CVector(0.f, -10.f, 0.f));
	space.SceneCentre = NLMISC::CVector(0.f, 0.f, 1.f);
	space.SceneRadius = 2.f;
	SLightingFrame frame;
	realiseLighting(lighting, space, frame);
	// the sun shines from +X toward -X
	EXPECT_EQ(frame.SunId, "scene.sun");
	EXPECT_LT((frame.SunDirection - NLMISC::CVector(-1.f, 0.f, 0.f)).norm(), 1e-4f);
	EXPECT_TRUE(frame.SunDiffuse == NLMISC::CRGBA::White);
	// the ambient of every light without attenuation goes to the sun's ambient, with the scene's
	EXPECT_TRUE(frame.SunAmbient == NLMISC::CRGBA(30, 40, 50)) << (int)frame.SunAmbient.R << " " << (int)frame.SunAmbient.G << " " << (int)frame.SunAmbient.B;
	// the view's key: a point light 20 scene radii away from the centre along its direction (the
	// camera's left, -X)
	const SRealisedLight &far = frame.Lights[lighting.indexOf("view.key")];
	EXPECT_EQ(far.Role, RoleFarPoint);
	EXPECT_LT((far.Position - (space.SceneCentre + NLMISC::CVector(-1.f, 0.f, 0.f) * (FarDistance * 2.f))).norm(), 1e-3f);
	EXPECT_EQ(far.AttenuationEnd, 0.f);
	EXPECT_TRUE(far.Ambient == NLMISC::CRGBA::Black);
	// the view's fill: three radii to the camera's right of the target
	const SRealisedLight &fill = frame.Lights[lighting.indexOf("view.fill")];
	EXPECT_LT((fill.Position - NLMISC::CVector(6.f, 0.f, 0.f)).norm(), 1e-3f);
	// the scene's fill: three radii from the centre toward +Y
	const SRealisedLight &sceneFill = frame.Lights[lighting.indexOf("scene.fill")];
	EXPECT_LT((sceneFill.Position - NLMISC::CVector(0.f, 6.f, 1.f)).norm(), 1e-3f);
	EXPECT_EQ(frame.pointLightModels(), 3u);
	EXPECT_EQ(frame.LightsPerModel, 3u);
	// lights without attenuation reach the whole scene: the engine's 1000 m, or more for a large one
	EXPECT_EQ(frame.NoAttenuationRadius, 1000.f);
	space.SceneRadius = 200.f;
	realiseLighting(lighting, space, frame);
	EXPECT_GT(frame.NoAttenuationRadius, 200.f * (FarDistance + 1.f));

	// the camera turns half round: the view's fill goes with it, the scene's fill stays
	space.SceneRadius = 2.f;
	space.Camera.identity();
	space.Camera.setRot(NLMISC::CVector(-1.f, 0.f, 0.f), NLMISC::CVector(0.f, -1.f, 0.f), NLMISC::CVector(0.f, 0.f, 1.f), true);
	realiseLighting(lighting, space, frame);
	EXPECT_LT((frame.Lights[lighting.indexOf("view.fill")].Position - NLMISC::CVector(-6.f, 0.f, 0.f)).norm(), 1e-3f);
	EXPECT_LT((frame.Lights[lighting.indexOf("scene.fill")].Position - NLMISC::CVector(0.f, 6.f, 1.f)).norm(), 1e-3f);
	EXPECT_LT((viewLightToward(space.Camera, 0.f, 90.f) - NLMISC::CVector::K).norm(), 1e-5f);
	EXPECT_LT((sceneLightToward(90.f, 0.f) - NLMISC::CVector::J).norm(), 1e-5f);

	// a light of the file with attenuation keeps its ambient on its point light
	SLight lamp;
	lamp.Kind = LightPoint;
	lamp.Position = NLMISC::CVector(1.f, 2.f, 3.f);
	lamp.Ambient = NLMISC::CRGBA(5, 6, 7);
	lamp.AttenuationBegin = 1.f;
	lamp.AttenuationEnd = 4.f;
	lighting.setFileLights(std::vector<SLight>(1, lamp));
	realiseLighting(lighting, space, frame);
	const SRealisedLight &placed = frame.Lights[lighting.indexOf("file.0")];
	EXPECT_EQ(placed.Role, RolePoint);
	EXPECT_TRUE(placed.Position == lamp.Position);
	EXPECT_TRUE(placed.Ambient == NLMISC::CRGBA(5, 6, 7));
	EXPECT_EQ(placed.AttenuationEnd, 4.f);
	// lights per model within the engine's bounds
	lighting.LightsPerModel = 40;
	realiseLighting(lighting, space, frame);
	EXPECT_EQ(frame.LightsPerModel, SLighting::MostLightsPerModel);
}

TEST(CUTMtledLighting, settingsRoundTripAndDamage)
{
	CScratchDir scratch;
	const QString file = scratch.filePath("lighting.ini");
	SLighting lighting;
	applyLightingPreset(lighting, PresetDusk);
	lighting.find("view.fill")->Enabled = true;
	lighting.find("view.fill")->Azimuth = -70.f;
	lighting.find("scene.back")->Distance = 4.5f;
	lighting.find("view.key")->Specular = NLMISC::CRGBA(1, 2, 3);
	lighting.Ambient = NLMISC::CRGBA(9, 8, 7);
	lighting.LightsPerModel = 5;
	lighting.LightmapSettings = LightmapSettingsFast;
	// a light of a file is not kept
	lighting.setFileLights(std::vector<SLight>(1));
	{
		QSettings store(file, QSettings::IniFormat);
		CEditorSettings settings(&store);
		settings.setLighting(lighting);
		settings.sync();
	}
	{
		QSettings store(file, QSettings::IniFormat);
		CEditorSettings settings(&store);
		SLighting read = settings.lighting();
		EXPECT_TRUE(settings.takeProblems().isEmpty());
		EXPECT_EQ(read.lightsOf(LightSetFile).size(), 0u);
		EXPECT_EQ(read.LightmapSettings, LightmapSettingsFast);
		lighting.setFileLights(std::vector<SLight>());
		EXPECT_TRUE(read == lighting);
		// the keys of the former single key light are gone
		EXPECT_FALSE(store.contains("viewport/keyLight"));
		EXPECT_FALSE(store.contains("viewport/lightAzimuth"));
	}

	// damaged values: each is told once (key, file, value) and its default is used
	QSettings store(scratch.filePath("broken.ini"), QSettings::IniFormat);
	store.setValue("lighting/ambient", "not a colour");
	store.setValue("lighting/lightsPerModel", 9);
	store.setValue("lighting/view.key/enabled", "maybe");
	store.setValue("lighting/view.key/diffuse", "#12345");
	store.setValue("lighting/scene.sun/azimuth", "north");
	store.setValue("lighting/scene.fill/elevation", 400);
	store.setValue("lighting/scene.back/distance", -1);
	store.setValue("lighting/view.fill/specular", "#102030");
	store.setValue("lighting/lightmapSettings", "slow");
	CEditorSettings settings(&store);
	const SLighting read = settings.lighting();
	const SLighting defaults;
	EXPECT_EQ(read.LightmapSettings, LightmapSettingsProject);
	EXPECT_TRUE(read.Ambient == defaults.Ambient);
	EXPECT_EQ(read.LightsPerModel, defaults.LightsPerModel);
	EXPECT_EQ(read.find("view.key")->Enabled, defaults.find("view.key")->Enabled);
	EXPECT_TRUE(read.find("view.key")->Diffuse == defaults.find("view.key")->Diffuse);
	EXPECT_EQ(read.find("scene.sun")->Azimuth, defaults.find("scene.sun")->Azimuth);
	EXPECT_EQ(read.find("scene.fill")->Elevation, defaults.find("scene.fill")->Elevation);
	EXPECT_EQ(read.find("scene.back")->Distance, defaults.find("scene.back")->Distance);
	// a usable value next to them is taken
	EXPECT_TRUE(read.find("view.fill")->Specular == NLMISC::CRGBA(16, 32, 48));
	const QStringList problems = settings.takeProblems();
	EXPECT_EQ(problems.size(), 8) << problems.join("\n").toStdString();
	const char *keys[] = { "lighting/ambient", "lighting/lightsPerModel", "lighting/view.key/enabled", "lighting/view.key/diffuse",
		"lighting/scene.sun/azimuth", "lighting/scene.fill/elevation", "lighting/scene.back/distance", "lighting/lightmapSettings" };
	for (const char *key : keys)
	{
		bool found = false;
		for (const QString &problem : problems)
			found = found || (problem.contains(key) && problem.contains("broken.ini"));
		EXPECT_TRUE(found) << key;
	}
}

// ---------------------------------------------------------------------------------------------
// The lights in NeL: real pixels

TEST(CUTMtledLighting, legacyOpenGlLightsTheBall)
{
	checkDriver(ViewportOpenGl);
}

TEST(CUTMtledLighting, openGl3LightsTheBall)
{
	checkDriver(ViewportOpenGl3);
}

TEST(CUTMtledLighting, reachOfASpot)
{
#ifdef NL_OS_WINDOWS
	CLitView v(ViewportOpenGl);
	if (!v.Ready)
	{
		if (v.Error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << v.Error;
		FAIL() << v.Error;
	}
	// a spot of the file in front of the ball, 4 m long, aimed at it, then away from it
	SLight spot;
	spot.Name = "Spot";
	spot.Kind = LightSpot;
	spot.Position = NLMISC::CVector(0.f, -1.5f, 0.f);
	spot.Direction = NLMISC::CVector(0.f, 1.f, 0.f);
	spot.AttenuationBegin = 2.f;
	spot.AttenuationEnd = 4.f;
	spot.SpotAngleBegin = 0.3f;
	spot.SpotAngleEnd = 0.5f;
	SLighting lighting = allOff();
	lighting.setFileLights(std::vector<SLight>(1, spot));
	NLMISC::CBitmap frame;
	ASSERT_TRUE(v.frame(lighting, frame));
	const int index = lighting.indexOf("file.0");
	EXPECT_EQ(v.Core.lightingFrame().Lights[index].Role, RoleSpot);
	EXPECT_EQ(v.Core.lightingReport().InReach[index], 1u);
	EXPECT_EQ(v.Core.lightingReport().Reached[index], 1u);
	EXPECT_GT(v.probe(frame).Centre, 40.f);
	// aimed away: the ball's pivot is in its sphere but out of its cone, so the lighting manager gives
	// it no influence there: not in reach, nothing merged
	lighting.find("file.0")->Direction = NLMISC::CVector(0.f, -1.f, 0.f);
	ASSERT_TRUE(v.frame(lighting, frame));
	EXPECT_EQ(v.Core.lightingReport().InReach[index], 0u);
	EXPECT_EQ(v.Core.lightingReport().Reached[index], 0u);
	EXPECT_EQ(v.Core.lightingReport().ModelsMerging, 0u);
	EXPECT_LT(v.probe(frame).Centre, 6.f);
#else
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

TEST(CUTMtledLighting, direct3dLightsTheBall)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "Direct3D is a Windows driver";
#endif
	checkDriver(ViewportDirect3d);
}

// ---------------------------------------------------------------------------------------------
// The lights of a file

#ifdef NL_MTLED_WITH_ASSIMP
TEST(CUTMtledLighting, assimpLightsOfAGltf)
{
	CIntegrationProject project;
	const QString path = project.writeLitGltfModel("models/lamps.gltf");
	CAssimpFileLights provider(path.toUtf8().constData());
	std::vector<SLight> lights;
	std::string error;
	ASSERT_TRUE(provider.readLights(lights, error)) << error;
	ASSERT_EQ(lights.size(), 2u);
	const SLight &red = lights[0].Name == "RedLamp" ? lights[0] : lights[1];
	const SLight &blue = lights[0].Name == "RedLamp" ? lights[1] : lights[0];
	EXPECT_EQ(red.Name, "RedLamp");
	EXPECT_EQ(blue.Name, "BlueLamp");
	EXPECT_EQ(red.Kind, LightPoint);
	EXPECT_EQ(red.Set, LightSetFile);
	EXPECT_TRUE(red.Static);
	EXPECT_TRUE(red.Realtime);
	EXPECT_LT((red.Position - NLMISC::CVector(-0.6f, -0.4f, 0.5f)).norm(), 1e-4f);
	EXPECT_LT((blue.Position - NLMISC::CVector(0.6f, -0.4f, 0.5f)).norm(), 1e-4f);
	// the hue of the colour, at full brightness; glTF has no ambient term
	EXPECT_EQ(red.Diffuse.R, 255);
	EXPECT_NEAR(red.Diffuse.G, 26, 1);
	EXPECT_EQ(blue.Diffuse.B, 255);
	EXPECT_NEAR(blue.Diffuse.G, 51, 1);
	EXPECT_TRUE(red.Ambient == NLMISC::CRGBA::Black);
	// intensity 2 falls with the square of the distance: full colour to 1.41 m, an eighth at 4 m; the
	// range of 1 m ends it first
	EXPECT_NEAR(red.AttenuationEnd, 1.f, 1e-3f);
	EXPECT_NEAR(red.AttenuationBegin, 1.f, 1e-3f);
	EXPECT_FALSE(provider.limits().empty());

	// a file assimp cannot read
	CAssimpFileLights missing(project.file("models/none.gltf").toUtf8().constData());
	EXPECT_FALSE(missing.readLights(lights, error));
	EXPECT_NE(error.find("none.gltf"), std::string::npos);
}

TEST(CUTMtledLighting, assimpLightsAreThoseOfTheShownLoad)
{
	// the lights of an open model come from the import its document shows: the same lights as a read of
	// the file, and the file is not read again; a file changed on disk keeps the lights of the load until
	// the model is loaded again
	CEditorFixture f;
	const QString path = f.Project.writeLitGltfModel("models/lamps.gltf");
	std::vector<SLight> fromFile;
	std::string error;
	ASSERT_TRUE(CAssimpFileLights(path.toUtf8().constData()).readLights(fromFile, error)) << error;
	QString message;
	ASSERT_TRUE(f.start(message)) << message.toStdString();
	ASSERT_TRUE(f.open("models/lamps.gltf", message)) << message.toStdString();
	std::unique_ptr<IFileLights> provider = createFileLights(f.active());
	ASSERT_TRUE(provider);
	std::vector<SLight> fromLoad;
	ASSERT_TRUE(provider->readLights(fromLoad, error)) << error;
	ASSERT_EQ(fromFile.size(), 2u);
	// (the lights of a document also say which node of its scene each is, for the helpers of the view; a read of the
	// file alone has no scene)
	const auto withoutNodes = [](std::vector<SLight> lights) {
		for (SLight &light : lights)
			light.SceneNode = 0;
		return lights;
	};
	ASSERT_EQ(fromLoad.size(), 2u);
	EXPECT_NE(0u, fromLoad[0].SceneNode);
	EXPECT_NE(0u, fromLoad[1].SceneNode);
	EXPECT_NE(fromLoad[0].SceneNode, fromLoad[1].SceneNode);
	EXPECT_EQ(0u, fromFile[0].SceneNode);
	EXPECT_TRUE(withoutNodes(fromLoad) == fromFile);
	EXPECT_EQ(provider->limits(), CAssimpFileLights(path.toUtf8().constData()).limits());

	// another file in its place: the shown load keeps its lights, also in the lighting of the window
	QFile::remove(path);
	f.Project.writeGltfModel("models/lamps.gltf");
	std::vector<SLight> again;
	ASSERT_TRUE(createFileLights(f.active())->readLights(again, error)) << error;
	EXPECT_TRUE(withoutNodes(again) == fromFile);
	CLightingController *lighting = f.window()->lighting();
	lighting->setDocument(f.active());
	EXPECT_EQ(lighting->lighting().lightsOf(LightSetFile).size(), 2u);
	// loaded again: the lights of the new load, none
	QString revertError;
	ASSERT_TRUE(f.active()->revert(revertError)) << revertError.toStdString();
	ASSERT_TRUE(waitUntil([&f]() { return f.document() && f.document()->isLoaded(); }, 60000));
	f.settle();
	ASSERT_TRUE(createFileLights(f.active())->readLights(again, error)) << error;
	EXPECT_TRUE(again.empty());
	EXPECT_EQ(lighting->lighting().lightsOf(LightSetFile).size(), 0u);
	EXPECT_EQ(lighting->fileMessage(), QString("This file has no lights."));
}
#endif

TEST(CUTMtledLighting, fileLightsLightTheModel)
{
	CEditorFixture f;
	f.Project.writeLitGltfModel("models/lamps.gltf");
	f.Project.writeGltfModel("models/dark.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	CLightingController *lighting = f.window()->lighting();
	ASSERT_TRUE(f.open("models/lamps.gltf", error)) << error.toStdString();
	EXPECT_TRUE(lighting->fileMessage().isEmpty()) << lighting->fileMessage().toStdString();
	const std::vector<const SLight *> lamps = lighting->lighting().lightsOf(LightSetFile);
	ASSERT_EQ(lamps.size(), 2u);
	EXPECT_EQ(lighting->lighting().setState(LightSetFile), SetOn);
	const std::string red = lamps[0]->Name == "RedLamp" ? lamps[0]->Id : lamps[1]->Id;

	// the file's lights alone
	SLighting next = lighting->lighting();
	next.setSetEnabled(LightSetView, false);
	next.setSetEnabled(LightSetScene, false);
	next.Ambient = NLMISC::CRGBA::Black;
	lighting->setLighting(next);
	CViewportCore &core = f.window()->viewport()->core();
	placeCamera(core, NLMISC::CVector(0.f, -3.f, 0.5f), NLMISC::CVector(0.f, 0.f, 0.5f));
	QImage frame = f.frame();
	ASSERT_FALSE(frame.isNull());
	frame.save(testOutputDir() + "/lighting_file_lights.png");
	const QPoint left = pixelOf(core, NLMISC::CVector(-0.6f, 0.f, 0.5f), (uint32)frame.width(), (uint32)frame.height());
	const QPoint right = pixelOf(core, NLMISC::CVector(0.6f, 0.f, 0.5f), (uint32)frame.width(), (uint32)frame.height());
	const QColor leftColour = frame.pixelColor(left);
	const QColor rightColour = frame.pixelColor(right);
	EXPECT_GT(leftColour.red(), leftColour.blue() + 30) << leftColour.name().toStdString();
	EXPECT_GT(rightColour.blue(), rightColour.red() + 30) << rightColour.name().toStdString();
	// the red lamp off: the left quad goes dark, the right one stays
	ASSERT_TRUE(lighting->setLightEnabled(red, false));
	EXPECT_EQ(lighting->lighting().setState(LightSetFile), SetPartial);
	frame = f.frame();
	EXPECT_LT(frame.pixelColor(left).red(), 12);
	EXPECT_GT(frame.pixelColor(right).blue(), rightColour.blue() - 12);

	// a model without lights says so; the switch of the lamp comes back with the model in this run
	ASSERT_TRUE(f.open("models/dark.gltf", error)) << error.toStdString();
	EXPECT_EQ(lighting->lighting().setState(LightSetFile), SetEmpty);
	EXPECT_EQ(lighting->fileMessage(), QString("This file has no lights."));
	EXPECT_EQ(f.window()->lightingPanel()->fileMessage()->text(), QString("This file has no lights."));
	EXPECT_FALSE(f.window()->lightingPanel()->fileMessage()->isHidden());
	EXPECT_EQ(f.window()->lightingPanel()->noticeLevel(), ProblemInformation) << "a file without lights is as it is";
	ASSERT_TRUE(f.open("models/lamps.gltf", error)) << error.toStdString();
	EXPECT_EQ(lighting->lighting().setState(LightSetFile), SetPartial);
	EXPECT_FALSE(lighting->lighting().find(red)->Enabled);
	// and the built-in lights are kept in the settings, the lights of the file are not
	QSettings store(f.Project.scratch().filePath("settings.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	EXPECT_EQ(settings.lighting().lightsOf(LightSetFile).size(), 0u);
	EXPECT_EQ(settings.lighting().setState(LightSetView), SetOff);
}

TEST(CUTMtledLighting, manyFileLights)
{
	// more lights than the largest ligo village of the graphics checkout has (1,333)
	CEditorFixture f;
	writeManyLightsGltf(f.Project, "models/many.gltf", 1500);
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	QElapsedTimer clock;
	clock.start();
	ASSERT_TRUE(f.open("models/many.gltf", error)) << error.toStdString();
	const qint64 opened = clock.restart();
	CLightingController *lighting = f.window()->lighting();
	ASSERT_EQ(lighting->lighting().lightsOf(LightSetFile).size(), 1500u);
	f.window()->showLightingPanel();
	f.frame();
	f.window()->lightingPanel()->refresh();
	processEvents();
	const qint64 shown = clock.restart();
	// a switch of a set over all of them, and a frame
	lighting->setSetEnabled(LightSetFile, false);
	f.frame();
	const qint64 switched = clock.restart();
	std::cout << "1500 file lights: open " << opened << " ms, panel " << shown << " ms, switch and frame " << switched << " ms" << std::endl;
	EXPECT_LT(shown, 10000);
	EXPECT_LT(switched, 5000);
	// the menu lists the first ones and says where the rest are
	QAction *fileMenu = nullptr;
	for (QAction *action : f.window()->lightingMenu()->actions())
		if (action->menu() && action->text().remove('&') == "File Lights")
			fileMenu = action;
	ASSERT_NE(fileMenu, nullptr);
	bool more = false;
	for (QAction *action : fileMenu->menu()->actions())
		more = more || action->text().contains("more in the Lights tab");
	EXPECT_TRUE(more);
	f.window()->leftTabs()->setCurrentIndex(0);
}

namespace {

/// The controls of the rows of the lights and of the head of the Lighting panel that are shown.
QList<QWidget *> shownControls(CLightingPanel *panel, const SLighting &lighting)
{
	QList<QWidget *> controls;
	controls << panel->presetCombo() << panel->resetButton() << panel->lightmapsCheck() << panel->lightmapSettingsCombo() << panel->ambientSwatch() << panel->perModelSpinner()
	         << panel->fileMessage();
	for (int set = 0; set < LightSetCount; ++set)
		controls << panel->setCheck((TLightSet)set);
	for (const SLight &light : lighting.Lights)
	{
		controls << panel->lightCheck(light.Id) << panel->lightMenuButton(light.Id) << panel->roleLabel(light.Id) << panel->lightmapMarker(light.Id)
		         << panel->azimuthSpinner(light.Id) << panel->elevationSpinner(light.Id) << panel->radiusSpinner(light.Id, false) << panel->radiusSpinner(light.Id, true)
		         << panel->findChild<QLabel *>(QString("light_%1_details").arg(QString::fromStdString(light.Id)));
		for (int which = 0; which < 3; ++which)
			controls << panel->lightSwatch(light.Id, which);
	}
	QList<QWidget *> shown;
	for (QWidget *control : controls)
	{
		if (control && control->isVisibleTo(panel))
			shown << control;
	}
	return shown;
}

/// Whether a widget is inside the width of each widget it is in, up to `top`: nothing of it is cut off at a side, and nothing
/// of it is where only scrolling sideways shows it.
::testing::AssertionResult insideTheWidthOf(QWidget *widget, QWidget *top)
{
	for (QWidget *parent = widget->parentWidget(); parent; parent = parent->parentWidget())
	{
		const int left = widget->mapTo(parent, QPoint(0, 0)).x();
		if (left < 0 || left + widget->width() > parent->width())
		{
			return ::testing::AssertionFailure() << widget->objectName().toStdString() << " (" << widget->metaObject()->className() << ") is at " << left << " to "
			                                     << left + widget->width() << " in " << parent->objectName().toStdString() << " (" << parent->metaObject()->className()
			                                     << "), which is " << parent->width() << " wide";
		}
		if (parent == top)
			break;
	}
	return ::testing::AssertionSuccess();
}

/// Whether the role of a light is under its switch (a light on two lines) and not beside it (on one line).
bool onTwoLines(CLightingPanel *panel, const std::string &id)
{
	const QWidget *check = panel->lightCheck(id);
	const QWidget *role = panel->roleLabel(id);
	return role->mapTo(panel, QPoint(0, 0)).y() >= check->mapTo(panel, QPoint(0, check->height())).y();
}

} // namespace

// The Lights tab takes the width of the left panel: at no width of the panel is there anything to scroll to sideways, and every
// control of every light is inside what the tab shows. A light is one line in a panel as wide as the columns of the lights, and
// two lines in a narrower one (its switch and name, its color and its menu; under them, further in, its role and its direction),
// all the lights together. The controls of a light on two lines work as on one
TEST(CUTMtledLighting, theLightsTabTakesTheWidthOfTheLeftPanel)
{
	CEditorFixture f;
	// lights of the file with names longer than their column, more than their list shows at once
	writeManyLightsGltf(f.Project, "models/hall.gltf", 14, "A lamp of the great hall, number ");
	QString error;
	ASSERT_TRUE(f.start(error, true, QSize(1600, 900))) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open("models/hall.gltf", error)) << error.toStdString();
	CMainWindow *window = f.window();
	CLightingController *lighting = window->lighting();
	ASSERT_EQ(lighting->lighting().lightsOf(LightSetFile).size(), 14u);
	window->showLightingPanel();
	f.settle();
	CLightingPanel *panel = window->lightingPanel();
	QScrollArea *scroll = window->findChild<QScrollArea *>("lightsScroll");
	ASSERT_TRUE(scroll != nullptr);
	ASSERT_EQ(scroll, (QScrollArea *)panel->rolloutStack());
	QWidget *rollouts = scroll->widget();
	QSplitter *upper = window->upperSplitter();
	const int total = upper->width() - upper->handleWidth();
	const int asShown = upper->sizes().at(0);
	const struct
	{
		const char *Name;
		int Width;
		/// 1: every light on one line; 2: on two; 0: either, all the same
		int Lines;
	} widths[] = { { "as the window gives it", asShown, 0 }, { "the least", 1, 2 }, { "wide", 720, 1 }, { "the least again", 1, 2 } };
	for (const auto &width : widths)
	{
		SCOPED_TRACE(width.Name);
		upper->setSizes(QList<int>() << width.Width << total - width.Width);
		f.settle();
		// nothing to scroll to sideways: the rollouts are as wide as the tab shows, up to the width one line of the longest name needs
		EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
		EXPECT_FALSE(scroll->horizontalScrollBar()->isVisible());
		EXPECT_EQ(rollouts->width(), std::min(rollouts->maximumWidth(), scroll->viewport()->width()));
		// and as high as their lines are at that width: the tab scrolls down to its last line, not past it
		ASSERT_GT(rollouts->height(), scroll->viewport()->height());
		{
			const QWidget *last = panel->roleLabel(lighting->lighting().lightsOf(LightSetFile).back()->Id);
			const int below = rollouts->height() - last->mapTo(rollouts, QPoint(0, last->height())).y();
			EXPECT_GE(below, 0);
			EXPECT_LE(below, 12);
		}
		const QList<QWidget *> controls = shownControls(panel, lighting->lighting());
		EXPECT_GE(controls.size(), 20 * 4);
		for (QWidget *control : controls)
			EXPECT_TRUE(insideTheWidthOf(control, scroll->viewport()));
		// the lights are all on one line or all on two
		const bool two = onTwoLines(panel, "view.key");
		if (width.Lines != 0)
			EXPECT_EQ(two, width.Lines == 2);
		for (const SLight &light : lighting->lighting().Lights)
		{
			SCOPED_TRACE(light.Id);
			EXPECT_EQ(onTwoLines(panel, light.Id), two);
			// the color and the menu stay on the line of the switch
			const int line = panel->lightCheck(light.Id)->mapTo(panel, QPoint(0, 0)).y() + panel->lightCheck(light.Id)->height() / 2;
			const QWidget *menu = panel->lightMenuButton(light.Id);
			EXPECT_LE(menu->mapTo(panel, QPoint(0, 0)).y(), line);
			EXPECT_GE(menu->mapTo(panel, QPoint(0, menu->height())).y(), line);
			// the second line starts further in than the name
			if (two)
				EXPECT_GT(panel->roleLabel(light.Id)->mapTo(panel, QPoint(0, 0)).x(), panel->lightCheck(light.Id)->mapTo(panel, QPoint(0, 0)).x());
		}
		// the direction of a built-in light is beside its role, on either line
		const QWidget *role = panel->roleLabel("scene.sun");
		const QWidget *azimuth = panel->azimuthSpinner("scene.sun");
		EXPECT_GT(azimuth->mapTo(panel, QPoint(0, 0)).x(), role->mapTo(panel, QPoint(0, 0)).x());
		EXPECT_LT(azimuth->mapTo(panel, QPoint(0, 0)).y(), role->mapTo(panel, QPoint(0, role->height())).y());
		EXPECT_GT(azimuth->mapTo(panel, QPoint(0, azimuth->height())).y(), role->mapTo(panel, QPoint(0, 0)).y());

		// the switches work where they are: a built-in light, and a light of the file in its list
		const std::string fileLight = lighting->lighting().lightsOf(LightSetFile)[9]->Id;
		// a name longer than its column is cut in its middle: the end, where such names differ, stays. A tab with room to spare
		// gives it to the names
		{
			const NLMTLUI::CElidedCheckBox *name = dynamic_cast<const NLMTLUI::CElidedCheckBox *>(panel->lightCheck(fileLight));
			ASSERT_TRUE(name != nullptr);
			if (width.Lines != 0)
				EXPECT_EQ(name->isElided(), width.Lines == 2) << name->shownText().toStdString();
			EXPECT_TRUE(name->shownText().endsWith(name->text().right(2))) << name->shownText().toStdString();
			EXPECT_TRUE(name->toolTip().startsWith(QString::fromStdString(lighting->lighting().find(fileLight)->Name)));
		}
		for (const std::string &id : { std::string("scene.sun"), fileLight })
		{
			SCOPED_TRACE(id);
			QCheckBox *check = panel->lightCheck(id);
			scroll->ensureWidgetVisible(check, 0, 4);
			f.settle();
			const QPoint box(8, check->height() / 2);
			EXPECT_EQ(window->childAt(check->mapTo(window, box)), (QWidget *)check) << "the switch is under the pointer";
			const bool before = lighting->lighting().find(id)->Enabled;
			sendMouse(window->childAt(check->mapTo(window, box)), QEvent::MouseButtonPress, box, Qt::LeftButton, Qt::LeftButton);
			sendMouse(window->childAt(check->mapTo(window, box)), QEvent::MouseButtonRelease, box, Qt::LeftButton, Qt::NoButton);
			f.settle();
			EXPECT_EQ(lighting->lighting().find(id)->Enabled, !before);
			EXPECT_EQ(check->isChecked(), !before);
		}
		scroll->verticalScrollBar()->setValue(0);
	}
	window->leftTabs()->setCurrentIndex(0);
}

// The list of the lights of the file is as high as its lights, however many they are, and scrolls with the tab alone: there is no
// second scroll bar in it. In a window that holds every light nothing scrolls
TEST(CUTMtledLighting, theLightsOfTheFileAreAllInTheTab)
{
	CEditorFixture f;
	writeManyLightsGltf(f.Project, "models/hall.gltf", 14, "A lamp of the great hall, number ");
	writeManyLightsGltf(f.Project, "models/city.gltf", 200, "A lamp of the city, number ");
	QString error;
	ASSERT_TRUE(f.start(error, true, QSize(1600, 700))) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open("models/hall.gltf", error)) << error.toStdString();
	CMainWindow *window = f.window();
	window->setBottomPanelShown(false);
	window->showLightingPanel();
	f.settle();
	CLightingPanel *panel = window->lightingPanel();
	QScrollArea *tab = panel->rolloutStack();
	QWidget *list = window->findChild<QWidget *>("lightingFileLights");
	ASSERT_TRUE(list != nullptr);
	const auto holdsEveryLight = [&]() {
		QScrollArea *own = nullptr;
		for (QWidget *parent = list->parentWidget(); parent && parent != tab && !own; parent = parent->parentWidget())
			own = qobject_cast<QScrollArea *>(parent);
		EXPECT_EQ(own, nullptr) << "the list scrolls in the tab alone";
		for (const SLight *light : window->lighting()->lighting().lightsOf(LightSetFile))
		{
			const QWidget *check = panel->lightCheck(light->Id);
			if (!list->rect().contains(QRect(check->mapTo(list, QPoint(0, 0)), check->size())))
				return ::testing::AssertionFailure() << light->Id << " is outside the list";
		}
		return ::testing::AssertionSuccess();
	};
	EXPECT_TRUE(holdsEveryLight());
	EXPECT_GT(tab->verticalScrollBar()->maximum(), 0) << "the window is low: the built-in lights alone fill the tab";
	const int fourteen = list->height();

	window->resize(1600, 1700);
	f.settle();
	EXPECT_TRUE(holdsEveryLight());
	EXPECT_EQ(fourteen, list->height());
	EXPECT_EQ(0, tab->verticalScrollBar()->maximum()) << "the 14 lights fit";

	// more lights than any window: the tab scrolls to the last of them
	ASSERT_TRUE(f.open("models/city.gltf", error)) << error.toStdString();
	f.settle();
	EXPECT_TRUE(holdsEveryLight());
	EXPECT_GT(list->height(), 10 * fourteen);
	EXPECT_GT(tab->verticalScrollBar()->maximum(), 0);
	QCheckBox *last = panel->lightCheck(window->lighting()->lighting().lightsOf(LightSetFile).back()->Id);
	tab->ensureWidgetVisible(last, 0, 4);
	EXPECT_TRUE(tab->viewport()->rect().contains(last->mapTo(tab->viewport(), QPoint(4, last->height() / 2))));
	window->leftTabs()->setCurrentIndex(0);
}

// The lights are on two lines each exactly where the panel is narrower than its columns take in one line: one line at that
// width, two lines a pixel narrower, and one line again when the panel is given the width back
TEST(CUTMtledLighting, theLightsAreOnTwoLinesWhereOneLineNoLongerFits)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("window.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CMainWindow window(&settings, ViewportOpenGl);
	// (high enough for the lights on two lines: the scroll bar of the tab takes no width at any point of this test)
	window.resize(1600, 1400);
	window.show();
	window.showLightingPanel();
	processEvents();
	CLightingPanel *panel = window.lightingPanel();
	QScrollArea *scroll = panel->rolloutStack();
	QSplitter *upper = window.upperSplitter();
	const int total = upper->width() - upper->handleWidth();
	const auto give = [&](int width) {
		upper->setSizes(QList<int>() << width << total - width);
		processEvents();
	};
	give(600);
	const int around = upper->sizes().at(0) - panel->width();
	const int need = panel->oneLineWidth();
	EXPECT_GT(need, 300);
	EXPECT_LT(need, 560);
	const QList<QWidget *> first = { panel->lightCheck("view.key"), panel->lightSwatch("view.key"), panel->lightMenuButton("view.key"), panel->lightCheck("scene.back"),
		panel->lightmapMarker("view.camera") };
	const QList<QWidget *> second = { panel->roleLabel("view.key"), panel->azimuthSpinner("scene.sun"), panel->elevationSpinner("scene.back"), panel->radiusSpinner("view.camera", true) };
	for (int width : { need + 2, need + 1, need, need - 1, need - 2, need - 1, need, need + 1 })
	{
		SCOPED_TRACE(width);
		give(width + around);
		ASSERT_FALSE(scroll->verticalScrollBar()->isVisible());
		ASSERT_EQ(panel->width(), width);
		const bool two = width < need;
		EXPECT_EQ(panel->rowsWrapped(), two);
		for (QWidget *control : first)
		{
			ASSERT_TRUE(control != nullptr);
			EXPECT_EQ(panel->lineOf(control), 0) << control->objectName().toStdString();
		}
		for (QWidget *control : second)
		{
			ASSERT_TRUE(control != nullptr);
			EXPECT_EQ(panel->lineOf(control), two ? 1 : 0) << control->objectName().toStdString();
		}
		EXPECT_EQ(panel->lineOf(panel->presetCombo()), -1);
		EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
	}
	window.close();
}

TEST(CUTMtledLighting, maxFileLights)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	// an outdoor building: a Sun directional and an ambient light in group 1, lamps in groups 0 and 2
	const QString file = "stuff/generique/decors/constructions/gen_bt_atelier.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CLightingController *lighting = f.window()->lighting();
	const std::vector<const SLight *> lights = lighting->lighting().lightsOf(LightSetFile);
	ASSERT_GE(lights.size(), 3u) << lighting->fileMessage().toStdString();
	EXPECT_FALSE(lighting->fileLimits().isEmpty());
	bool directional = false, ambient = false, point = false, groupOne = false;
	for (const SLight *light : lights)
	{
		EXPECT_FALSE(light->Name.empty());
		EXPECT_TRUE(light->Static);
		directional = directional || light->Kind == LightDirectional;
		ambient = ambient || light->Kind == LightAmbient;
		point = point || light->Kind == LightPoint || light->Kind == LightSpot;
		groupOne = groupOne || light->LightGroup == 1;
	}
	EXPECT_TRUE(directional);
	EXPECT_TRUE(ambient);
	EXPECT_TRUE(point);
	EXPECT_TRUE(groupOne);
	// every light has a role the panel can say
	const std::vector<TLightRole> roles = lighting->roles();
	for (size_t i = 0; i < lighting->lighting().Lights.size(); ++i)
		EXPECT_NE(QString::fromLatin1(lightRoleName(roles[i])), QString());
	f.frame();
#ifdef NL_MTLED_WITH_MAX
	// the lights come from the load, read in its thread under the shared shape build: the thread of the
	// window reads them with the scene out of its reach, the same lights
	NLMTLDOC::CMaxBackend *backend = dynamic_cast<NLMTLDOC::CMaxBackend *>(f.document()->backend());
	ASSERT_NE(backend, nullptr);
	std::vector<SLight> before, without;
	std::string readError;
	ASSERT_TRUE(createFileLights(f.active())->readLights(before, readError)) << readError;
	PIPELINE::MAX::CScene *scene = backend->scene().Scene;
	backend->scene().Scene = nullptr;
	const bool read = createFileLights(f.active())->readLights(without, readError);
	backend->scene().Scene = scene;
	ASSERT_TRUE(read) << readError;
	EXPECT_EQ(before.size(), lights.size());
	EXPECT_TRUE(without == before);
#endif
}

#ifdef NL_MTLED_WITH_MAX
// A light of the file switched off in the Lighting panel stays off through the rename of its node, its undo and its redo: each
// reads the lights of the file again, and the panel keeps the switch by the node of the light, not by its name
TEST(CUTMtledLighting, aFileLightSwitchedOffStaysOffThroughTheRenameOfItsNode)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/generique/decors/constructions/gen_bt_atelier.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CLightingController *lighting = f.window()->lighting();
	NLMTLDOC::CDocument *doc = f.document();
	uint32 node = 0;
	std::string id;
	for (const SLight *light : lighting->lighting().lightsOf(LightSetFile))
	{
		if (!light->Decoded || light->SceneNode == 0 || !light->Enabled)
			continue;
		node = light->SceneNode;
		id = light->Id;
		break;
	}
	ASSERT_NE(0u, node) << "no light of the file is the light of a node";
	ASSERT_TRUE(lighting->setLightEnabled(id, false));
	// the switch of the light of the node: 1 off, 0 on, -1 no such light
	const auto switched = [&]() {
		for (const SLight *light : lighting->lighting().lightsOf(LightSetFile))
			if (light->SceneNode == node)
				return light->Enabled ? 0 : 1;
		return -1;
	};
	const auto lights = [&]() { return lighting->lighting().lightsOf(LightSetFile).size(); };
	const size_t count = lights();
	EXPECT_EQ(1, switched());
	ASSERT_TRUE(doc->renameSceneNode((NLMTLDOC::TSceneNodeId)node, "renamed_light", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_EQ(count, lights());
	EXPECT_EQ("renamed_light", doc->sceneNode((NLMTLDOC::TSceneNodeId)node)->Name.toStdString());
	EXPECT_EQ(1, switched()) << "renamed";
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(1, switched()) << "the rename undone";
	doc->undoStack()->redo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(1, switched()) << "the rename done again";
	// the other lights as they were: on
	for (const SLight *light : lighting->lighting().lightsOf(LightSetFile))
		if (light->SceneNode != node && light->Decoded)
			EXPECT_TRUE(light->Enabled) << light->Name;
	doc->undoStack()->undo();
}
#endif

// ---------------------------------------------------------------------------------------------
// The panel, the menu and the settings

TEST(CUTMtledLighting, panelMenuAndSettings)
{
	CScratchDir scratch;
	const QString iniPath = scratch.filePath("window.ini");
	{
		QSettings store(iniPath, QSettings::IniFormat);
		CEditorSettings settings(&store);
		CMainWindow window(&settings, ViewportOpenGl);
		window.resize(900, 600);
		window.show();
		processEvents();
		CLightingController *lighting = window.lighting();
		// the panel is the page of the Lights tab of the left panel, which Show Lights Panel shows
		CLightingPanel *panel = window.lightingPanel();
		EXPECT_FALSE(window.isLightingPanelShown());
		EXPECT_FALSE(panel->isVisible());
		window.showLightingPanel();
		processEvents();
		EXPECT_TRUE(window.isLightingPanelShown());
		ASSERT_TRUE(panel->isVisible());
		EXPECT_EQ(window.leftTabs()->currentName(), QString("lights"));
		EXPECT_TRUE(window.leftTabs()->currentPage()->isAncestorOf(panel));
		EXPECT_EQ(panel->presetCombo()->currentIndex(), (int)PresetNeutralStudio);
		// the key and the fill, not the camera light
		EXPECT_EQ(panel->setCheck(LightSetView)->checkState(), Qt::PartiallyChecked);
		EXPECT_EQ(panel->setCheck(LightSetScene)->checkState(), Qt::Unchecked);
		EXPECT_FALSE(panel->setCheck(LightSetFile)->isEnabled());
		EXPECT_FALSE(panel->setCheck(LightSetFile)->isVisible()) << "nothing to switch";
		EXPECT_TRUE(panel->fileMessage()->isVisible());

		// a set's check: all on, then a light off makes it partial, a click all on, a click all off
		clickAt(panel->setCheck(LightSetScene));
		EXPECT_EQ(lighting->lighting().setState(LightSetScene), SetOn);
		EXPECT_EQ(panel->setCheck(LightSetScene)->checkState(), Qt::Checked);
		clickAt(panel->lightCheck("scene.fill"));
		EXPECT_FALSE(lighting->lighting().find("scene.fill")->Enabled);
		EXPECT_EQ(panel->setCheck(LightSetScene)->checkState(), Qt::PartiallyChecked);
		clickAt(panel->setCheck(LightSetScene));
		EXPECT_EQ(lighting->lighting().setState(LightSetScene), SetOn);
		clickAt(panel->setCheck(LightSetScene));
		EXPECT_EQ(lighting->lighting().setState(LightSetScene), SetOff);
		EXPECT_EQ(panel->setCheck(LightSetScene)->checkState(), Qt::Unchecked);

		// the menu mirrors the switches both ways
		QMenu *menu = window.lightingMenu();
		QAction *sceneMenu = nullptr;
		for (QAction *action : menu->actions())
			if (action->menu() && action->text().remove('&') == "Scene Lights")
				sceneMenu = action;
		ASSERT_NE(sceneMenu, nullptr);
		QAction *sunEntry = nullptr;
		for (QAction *action : sceneMenu->menu()->actions())
			if (action->text().remove('&') == "Sun")
				sunEntry = action;
		ASSERT_NE(sunEntry, nullptr);
		EXPECT_FALSE(sunEntry->isChecked());
		sunEntry->trigger();
		EXPECT_TRUE(lighting->lighting().find("scene.sun")->Enabled);
		EXPECT_TRUE(panel->lightCheck("scene.sun")->isChecked());
		EXPECT_EQ(panel->setCheck(LightSetScene)->checkState(), Qt::PartiallyChecked);
		clickAt(panel->lightCheck("view.key"));
		QAction *viewMenu = nullptr;
		for (QAction *action : menu->actions())
			if (action->menu() && action->text().remove('&') == "View Lights")
				viewMenu = action;
		ASSERT_NE(viewMenu, nullptr);
		EXPECT_FALSE(viewMenu->menu()->actions().at(0)->isChecked());
		// with the key off and the sun on, the scene's sun is the sun
		EXPECT_EQ(panel->roleLabel("scene.sun")->text(), QString("sun"));
		EXPECT_TRUE(panel->summary()->text().contains("Sun: Scene Sun")) << panel->summary()->text().toStdString();
		EXPECT_EQ(panel->presetCombo()->currentText(), QString("Custom"));

		// a preset from the panel's list, and from the menu
		emit panel->presetCombo()->activated((int)PresetNight);
		EXPECT_EQ(lighting->preset(), (int)PresetNight);
		EXPECT_EQ(panel->presetCombo()->currentIndex(), (int)PresetNight);
		for (QAction *action : menu->actions())
			if (action->text() == "Flat")
				action->trigger();
		EXPECT_EQ(lighting->preset(), (int)PresetFlat);
		EXPECT_EQ(panel->setCheck(LightSetView)->checkState(), Qt::Unchecked);

		// a colour through the swatch and the Colour Selector, live
		lighting->applyPreset(PresetNeutralStudio);
		clickAt(panel->lightSwatch("view.key"));
		NLMTLUI::CColorSelectorDialog *selector = NLMTLUI::CColorSelectorDialog::current();
		ASSERT_NE(selector, nullptr);
		EXPECT_TRUE(selector->isVisible());
		EXPECT_EQ(selector->target(), panel->lightSwatch("view.key"));
		selector->setColor(QColor(250, 20, 10));
		EXPECT_TRUE(lighting->lighting().find("view.key")->Diffuse == NLMISC::CRGBA(250, 20, 10));
		EXPECT_EQ(panel->lightSwatch("view.key")->color(), QColor(250, 20, 10));
		// the ambient and the specular colours from the row's menu
		panel->editColour("view.fill", 1);
		EXPECT_EQ(selector->target(), panel->lightSwatch("view.fill", 1));
		selector->setColor(QColor(0, 40, 0));
		EXPECT_TRUE(lighting->lighting().find("view.fill")->Ambient == NLMISC::CRGBA(0, 40, 0));
		panel->editColour("view.fill", 2);
		selector->setColor(QColor(7, 8, 9));
		EXPECT_TRUE(lighting->lighting().find("view.fill")->Specular == NLMISC::CRGBA(7, 8, 9));
		selector->close();
		processEvents();
		// the scene's ambient
		clickAt(panel->ambientSwatch());
		EXPECT_EQ(selector->target(), panel->ambientSwatch());
		selector->setColor(QColor(30, 31, 32));
		EXPECT_TRUE(lighting->lighting().Ambient == NLMISC::CRGBA(30, 31, 32));
		selector->close();
		processEvents();

		// the direction of a built-in light and the per-model limit, typed into their spinners
		NLMTLUI::CSpinner *azimuth = panel->azimuthSpinner("scene.sun");
		ASSERT_NE(azimuth, nullptr);
		azimuth->lineEdit()->selectAll();
		typeText(azimuth->lineEdit(), "135");
		keyClick(azimuth->lineEdit(), Qt::Key_Return);
		EXPECT_EQ(lighting->lighting().find("scene.sun")->Azimuth, 135.f);
		NLMTLUI::CSpinner *perModel = panel->perModelSpinner();
		perModel->lineEdit()->selectAll();
		typeText(perModel->lineEdit(), "5");
		keyClick(perModel->lineEdit(), Qt::Key_Return);
		EXPECT_EQ(lighting->lighting().LightsPerModel, 5u);
		// a spinner changes its own angle: the other keeps its fraction of a degree
		SLight sun = *lighting->lighting().find("scene.sun");
		sun.Elevation = 12.5f;
		lighting->updateLight(sun);
		azimuth->lineEdit()->selectAll();
		typeText(azimuth->lineEdit(), "140");
		keyClick(azimuth->lineEdit(), Qt::Key_Return);
		EXPECT_EQ(lighting->lighting().find("scene.sun")->Azimuth, 140.f);
		EXPECT_EQ(lighting->lighting().find("scene.sun")->Elevation, 12.5f);
		// the file's lights have no direction to set
		EXPECT_EQ(panel->azimuthSpinner("file.0"), nullptr);

		// Reset Lighting from the panel
		clickAt(panel->resetButton());
		EXPECT_EQ(lighting->preset(), (int)PresetNeutralStudio);
		EXPECT_EQ(lighting->lighting().LightsPerModel, SLighting::GameLightsPerModel);
		EXPECT_EQ(lighting->lighting().find("scene.sun")->Azimuth, SLighting().find("scene.sun")->Azimuth);

		// what is kept: switch, colours, places
		lighting->setLightEnabled("scene.back", true);
		SLight back = *lighting->lighting().find("scene.back");
		back.Elevation = 12.f;
		back.Diffuse = NLMISC::CRGBA(1, 100, 200);
		lighting->updateLight(back);
		processEvents();
		window.close();
	}
	// a new run reads them back
	{
		QSettings store(iniPath, QSettings::IniFormat);
		CEditorSettings settings(&store);
		CMainWindow window(&settings, ViewportOpenGl);
		EXPECT_TRUE(settings.takeProblems().isEmpty());
		const SLight *back = window.lighting()->lighting().find("scene.back");
		EXPECT_TRUE(back->Enabled);
		EXPECT_EQ(back->Elevation, 12.f);
		EXPECT_TRUE(back->Diffuse == NLMISC::CRGBA(1, 100, 200));
		EXPECT_EQ(window.lightingPanel()->lightCheck("scene.back")->isChecked(), true);
	}
}

// View > Lighting > Lightmap Settings and the list beside the Lightmaps switch of the panel choose one setting: each shows what the
// other, or the lighting set as the control endpoint sets it (view.lighting lightmap_settings), chose; the settings keep it for the
// next run, whose menu shows it
TEST(CUTMtledLighting, theLightmapSettingsOfTheMenuAreThoseOfThePanel)
{
	CScratchDir scratch;
	const QString iniPath = scratch.filePath("window.ini");
	{
		QSettings store(iniPath, QSettings::IniFormat);
		CEditorSettings settings(&store);
		CMainWindow window(&settings, ViewportOpenGl);
		window.resize(900, 600);
		window.show();
		processEvents();
		CLightingController *lighting = window.lighting();
		QAction *project = window.lightmapSettingsAction(LightmapSettingsProject);
		QAction *fast = window.lightmapSettingsAction(LightmapSettingsFast);
		ASSERT_NE(project, nullptr);
		ASSERT_NE(fast, nullptr);
		// in View > Lighting, beside the switch, as in the panel
		const QList<QAction *> entries = window.lightingMenu()->actions();
		QAction *settingsMenu = entries.value(entries.indexOf(window.lightmapsAction()) + 1);
		ASSERT_NE(settingsMenu, nullptr);
		EXPECT_EQ(settingsMenu->menu(), window.lightmapSettingsMenu());
		EXPECT_EQ(settingsMenu->text().remove('&'), QString("Lightmap Settings"));
		EXPECT_EQ(project->text(), QString("As the project builds them"));
		EXPECT_EQ(fast->text(), QString("Fast"));
		EXPECT_TRUE(project->toolTip().startsWith("As the project builds them: ")) << project->toolTip().toStdString();
		EXPECT_TRUE(fast->toolTip().startsWith("Fast: ")) << fast->toolTip().toStdString();
		// the default, though the switch has nothing to light without a model
		EXPECT_TRUE(project->isChecked());
		EXPECT_FALSE(fast->isChecked());
		EXPECT_TRUE(fast->isEnabled());
		// the menu's choice is the lighting's and the panel's
		fast->trigger();
		EXPECT_EQ(lighting->lighting().LightmapSettings, LightmapSettingsFast);
		EXPECT_TRUE(fast->isChecked());
		EXPECT_FALSE(project->isChecked());
		window.showLightingPanel();
		processEvents();
		CLightingPanel *panel = window.lightingPanel();
		panel->refresh();
		processEvents();
		EXPECT_EQ(panel->lightmapSettingsCombo()->currentIndex(), (int)LightmapSettingsFast);
		// the panel's choice shows in the menu
		emit panel->lightmapSettingsCombo()->activated((int)LightmapSettingsProject);
		processEvents();
		EXPECT_EQ(lighting->lighting().LightmapSettings, LightmapSettingsProject);
		EXPECT_TRUE(project->isChecked());
		EXPECT_FALSE(fast->isChecked());
		// the lighting set whole, as view.lighting sets it, shows in both
		SLighting next = lighting->lighting();
		next.LightmapSettings = LightmapSettingsFast;
		lighting->setLighting(next);
		processEvents();
		EXPECT_TRUE(fast->isChecked());
		EXPECT_FALSE(project->isChecked());
		panel->refresh();
		processEvents();
		EXPECT_EQ(panel->lightmapSettingsCombo()->currentIndex(), (int)LightmapSettingsFast);
		window.leftTabs()->setCurrentIndex(0);
		window.close();
	}
	// a new run reads it back, and its menu shows it
	{
		QSettings store(iniPath, QSettings::IniFormat);
		CEditorSettings settings(&store);
		CMainWindow window(&settings, ViewportOpenGl);
		EXPECT_TRUE(settings.takeProblems().isEmpty());
		EXPECT_EQ(window.lighting()->lighting().LightmapSettings, LightmapSettingsFast);
		EXPECT_TRUE(window.lightmapSettingsAction(LightmapSettingsFast)->isChecked());
		EXPECT_FALSE(window.lightmapSettingsAction(LightmapSettingsProject)->isChecked());
	}
}

// The Lights tab is a panel of the window, no drop-down: it stays shown while the Color Selector edits one of its colors, with
// the light following the selector live, and at a press anywhere else in the window
TEST(CUTMtledLighting, theLightsTabStaysWhileTheColorSelectorEditsOneOfItsColors)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("window.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CMainWindow window(&settings, ViewportOpenGl);
	window.resize(900, 600);
	window.show();
	processEvents();
	CLightingController *lighting = window.lighting();
	lighting->applyPreset(PresetNeutralStudio);
	window.showLightingPanel();
	processEvents();
	CLightingPanel *panel = window.lightingPanel();
	ASSERT_TRUE(panel->isVisible());
	// no window of its own: nothing for the control endpoint to tell as a popup
	EXPECT_EQ(panel->window(), (QWidget *)&window);

	// a swatch of the panel opens the Color Selector on the light
	clickAt(panel->lightSwatch("view.key"));
	NLMTLUI::CColorSelectorDialog *selector = NLMTLUI::CColorSelectorDialog::current();
	ASSERT_NE(selector, nullptr);
	ASSERT_TRUE(selector->isVisible());
	ASSERT_EQ(selector->target(), panel->lightSwatch("view.key"));
	// the selector in use, by presses in it: the panel stays open and the light follows live
	NLMTLUI::CGradientSlider *red = selector->findChildren<NLMTLUI::CGradientSlider *>().value(1);
	ASSERT_NE(red, nullptr);
	const NLMISC::CRGBA before = lighting->lighting().find("view.key")->Diffuse;
	sendMouse(red, QEvent::MouseButtonPress, QPoint(red->width() / 5, red->height() / 2), Qt::LeftButton, Qt::LeftButton);
	sendMouse(red, QEvent::MouseButtonRelease, QPoint(red->width() / 5, red->height() / 2), Qt::LeftButton, Qt::NoButton);
	processEvents();
	EXPECT_TRUE(panel->isVisible());
	EXPECT_FALSE(lighting->lighting().find("view.key")->Diffuse == before) << "the light follows the selector";
	EXPECT_EQ(panel->lightSwatch("view.key")->color(), selector->color());
	selector->setColor(QColor(12, 34, 56));
	EXPECT_TRUE(lighting->lighting().find("view.key")->Diffuse == NLMISC::CRGBA(12, 34, 56));
	EXPECT_TRUE(panel->isVisible());
	// a press elsewhere in the window, and Escape: the tab stays
	QWidget *outside = window.findChild<QWidget *>("materialPanel");
	ASSERT_NE(outside, nullptr);
	clickAt(outside, QPoint(10, 10));
	processEvents();
	EXPECT_TRUE(panel->isVisible());
	selector->close();
	processEvents();
	keyClick(panel, Qt::Key_Escape);
	EXPECT_TRUE(panel->isVisible());
	EXPECT_TRUE(window.isLightingPanelShown());
	// the Scene tab hides it, and its tab is the one the settings keep
	window.leftTabs()->setCurrentName("scene");
	processEvents();
	EXPECT_FALSE(panel->isVisible());
	EXPECT_FALSE(window.isLightingPanelShown());
	EXPECT_EQ(settings.panelTab("left"), QString("scene"));
	window.showLightingPanel();
	EXPECT_EQ(settings.panelTab("left"), QString("lights"));
}

// The toolbar's lighting button opens a menu of the switches that are changed often: a check for each set of lights as a whole,
// Lightmaps, the presets, Reset Lighting and Lights Panel. The entries View > Lighting has are the same actions, and the Lights
// tab follows them at once
TEST(CUTMtledLighting, theLightingButtonHasTheSwitchesOfWholeSets)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("window.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CMainWindow window(&settings, ViewportOpenGl);
	window.resize(1280, 800);
	window.show();
	processEvents();
	CLightingController *lighting = window.lighting();
	lighting->reset();
	CLightingPanel *panel = window.lightingPanel();
	QToolButton *button = window.lightingButton();
	QMenu *menu = window.lightingQuickMenu();
	ASSERT_TRUE(button && menu);
	EXPECT_EQ(button->popupMode(), QToolButton::InstantPopup);
	EXPECT_EQ(button->menu(), menu);
	EXPECT_FALSE(button->icon().isNull());
	EXPECT_TRUE(menu->toolTipsVisible());

	// the entries, in their order: the sets, Lightmaps, the presets, Reset Lighting, Lights Panel
	QList<QAction *> entries;
	for (QAction *action : menu->actions())
	{
		if (!action->isSeparator())
			entries.append(action);
	}
	ASSERT_EQ(entries.size(), LightSetCount + 1 + LightingPresetCount + 2);
	for (int s = 0; s < LightSetCount; ++s)
	{
		EXPECT_EQ(entries[s], window.lightSetAction((TLightSet)s));
		EXPECT_TRUE(entries[s]->isCheckable());
		EXPECT_EQ(entries[s]->text(), QString("%1 Lights").arg(lightSetLabel((TLightSet)s)));
	}
	EXPECT_EQ(entries[LightSetCount], window.lightmapsAction());
	EXPECT_TRUE(window.lightingMenu()->actions().contains(window.lightmapsAction())) << "the action of View > Lighting";
	QList<QAction *> presets;
	for (QAction *action : window.lightingMenu()->actions())
	{
		for (int i = 0; i < LightingPresetCount; ++i)
		{
			if (action->text() == QString::fromLatin1(lightingPresetLabel((TLightingPreset)i)))
				presets.append(action);
		}
	}
	ASSERT_EQ(presets.size(), (int)LightingPresetCount);
	for (int i = 0; i < LightingPresetCount; ++i)
	{
		EXPECT_EQ(entries[LightSetCount + 1 + i], presets[i]) << "the preset entries of View > Lighting";
		EXPECT_TRUE(presets[i]->isCheckable());
		EXPECT_TRUE(presets[i]->actionGroup() && presets[i]->actionGroup()->isExclusive());
	}
	QAction *reset = entries[LightSetCount + 1 + LightingPresetCount];
	EXPECT_EQ(reset->text(), QString("&Reset Lighting"));
	EXPECT_TRUE(window.lightingMenu()->actions().contains(reset));
	QAction *showPanel = entries.last();
	EXPECT_EQ(showPanel, window.lightingPanelAction());
	EXPECT_EQ(showPanel->text(), QString("Lights &Panel"));
	EXPECT_TRUE(window.lightingMenu()->actions().contains(showPanel));
	// nothing of single lights: no entry with a submenu, no widget
	for (QAction *action : entries)
		EXPECT_EQ(action->menu(), nullptr) << action->text().toStdString();

	// Neutral Studio: the key and the fill of the View set, the Scene set off, no file: the File set greyed with its reason
	EXPECT_FALSE(window.lightSetAction(LightSetView)->isChecked()) << "the camera light is off: not the whole set";
	EXPECT_TRUE(window.lightSetAction(LightSetView)->isEnabled());
	EXPECT_FALSE(window.lightSetAction(LightSetScene)->isChecked());
	EXPECT_FALSE(window.lightSetAction(LightSetFile)->isEnabled());
	EXPECT_FALSE(window.lightSetAction(LightSetFile)->toolTip().isEmpty());
	EXPECT_EQ(window.lightSetAction(LightSetFile)->toolTip(), lighting->fileMessage().isEmpty() ? QString("This set has no lights.") : lighting->fileMessage());
	EXPECT_EQ(window.lightSetAction(LightSetFile)->statusTip(), window.lightSetAction(LightSetFile)->toolTip());
	// Lightmaps: the switch of the controller, greyed with the controller's reason when it has nothing to light
	QString unavailable;
	const bool available = lighting->lightmapsAvailable(&unavailable);
	EXPECT_EQ(window.lightmapsAction()->isEnabled(), available);
	EXPECT_TRUE(window.lightmapsAction()->isCheckable());
	if (!available)
		EXPECT_EQ(window.lightmapsAction()->toolTip(), unavailable);
	// the preset the lighting matches is the one checked
	EXPECT_TRUE(presets[PresetNeutralStudio]->isChecked());

	// a set from the menu: the controller, and the check box of the set in the Lights tab
	window.lightSetAction(LightSetScene)->trigger();
	EXPECT_EQ(lighting->lighting().setState(LightSetScene), SetOn);
	EXPECT_TRUE(window.lightSetAction(LightSetScene)->isChecked());
	EXPECT_EQ(panel->setCheck(LightSetScene)->checkState(), Qt::Checked);
	EXPECT_TRUE(panel->lightCheck("scene.sun")->isChecked());
	EXPECT_FALSE(presets[PresetNeutralStudio]->isChecked()) << "the lighting matches no preset any more";
	// one light of it off, in the tab: the entry is not checked; a click on it switches all on again, the next all off
	window.showLightingPanel();
	processEvents();
	ASSERT_TRUE(panel->isVisible());
	clickAt(panel->lightCheck("scene.fill"));
	EXPECT_EQ(lighting->lighting().setState(LightSetScene), SetPartial);
	EXPECT_FALSE(window.lightSetAction(LightSetScene)->isChecked());
	EXPECT_TRUE(window.lightSetAction(LightSetScene)->toolTip().startsWith("Some of the Scene lights are on")) << window.lightSetAction(LightSetScene)->toolTip().toStdString();
	window.lightSetAction(LightSetScene)->trigger();
	EXPECT_EQ(lighting->lighting().setState(LightSetScene), SetOn);
	EXPECT_EQ(panel->setCheck(LightSetScene)->checkState(), Qt::Checked);
	window.lightSetAction(LightSetScene)->trigger();
	EXPECT_EQ(lighting->lighting().setState(LightSetScene), SetOff);
	EXPECT_EQ(panel->setCheck(LightSetScene)->checkState(), Qt::Unchecked);
	EXPECT_FALSE(panel->lightCheck("scene.sun")->isChecked());
	// the set of the tab changes the entry
	clickAt(panel->setCheck(LightSetView));
	EXPECT_TRUE(window.lightSetAction(LightSetView)->isChecked());

	// a preset, the reset
	presets[PresetDay]->trigger();
	EXPECT_EQ(lighting->preset(), (int)PresetDay);
	EXPECT_EQ(panel->presetCombo()->currentIndex(), (int)PresetDay);
	reset->trigger();
	EXPECT_EQ(lighting->preset(), (int)PresetNeutralStudio);
	EXPECT_TRUE(presets[PresetNeutralStudio]->isChecked());

	// Lights Panel: the Lights tab of the left panel
	window.leftTabs()->setCurrentName("scene");
	processEvents();
	EXPECT_FALSE(window.isLightingPanelShown());
	EXPECT_FALSE(panel->isVisible());
	showPanel->trigger();
	processEvents();
	EXPECT_TRUE(window.isLightingPanelShown());
	EXPECT_EQ(window.leftTabs()->currentName(), QString("lights"));
	EXPECT_TRUE(panel->isVisible());
	window.close();
}

// The File set in the menu of the lighting button: greyed with the reason for a file without lights, a switch of all its lights
// for a file that has some
TEST(CUTMtledLighting, theFileLightsEntryOfTheLightingButton)
{
	CEditorFixture f;
	f.Project.writeGltfModel("models/dark.gltf");
	f.Project.writeLitGltfModel("models/lamps.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	CLightingController *lighting = f.window()->lighting();
	QAction *entry = f.window()->lightSetAction(LightSetFile);
	ASSERT_TRUE(f.open("models/dark.gltf", error)) << error.toStdString();
	EXPECT_FALSE(entry->isEnabled());
	EXPECT_EQ(entry->toolTip(), QString("This file has no lights."));
	EXPECT_EQ(entry->statusTip(), QString("This file has no lights."));
	ASSERT_TRUE(f.open("models/lamps.gltf", error)) << error.toStdString();
	f.settle(100);
	EXPECT_TRUE(entry->isEnabled());
	EXPECT_EQ(lighting->lighting().setState(LightSetFile), SetOn) << "the lights of a file are on when it opens";
	EXPECT_TRUE(entry->isChecked());
	entry->trigger();
	EXPECT_EQ(lighting->lighting().setState(LightSetFile), SetOff);
	EXPECT_EQ(f.window()->lightingPanel()->setCheck(LightSetFile)->checkState(), Qt::Unchecked);
	entry->trigger();
	EXPECT_EQ(lighting->lighting().setState(LightSetFile), SetOn);
	EXPECT_EQ(f.window()->lightingPanel()->setCheck(LightSetFile)->checkState(), Qt::Checked);
}

// ---------------------------------------------------------------------------------------------
// LightMap materials, which the view shows without their lightmaps

TEST(CUTMtledLighting, theLightThatReachesLightmaps)
{
	// the panel marks the one light the engine would let reach lightmapped surfaces, with the rule
	CScratchDir scratch;
	QSettings store(scratch.filePath("window.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CMainWindow window(&settings, ViewportOpenGl);
	window.resize(900, 600);
	window.show();
	processEvents();
	window.showLightingPanel();
	processEvents();
	CLightingPanel *panel = window.lightingPanel();
	QLabel *marker = panel->lightmapMarker("view.camera");
	ASSERT_NE(marker, nullptr);
	EXPECT_TRUE(marker->isVisibleTo(panel));
	EXPECT_TRUE(marker->toolTip().startsWith(QString::fromLatin1(lightmapLightRule()))) << marker->toolTip().toStdString();
	EXPECT_TRUE(marker->toolTip().contains("at most one dynamic point light")) << marker->toolTip().toStdString();
	EXPECT_TRUE(marker->toolTip().contains("the sun never reaches it")) << marker->toolTip().toStdString();
	// the camera light is a point light: nothing keeps it from reaching lightmapped surfaces
	EXPECT_FALSE(marker->toolTip().contains("it reaches none")) << marker->toolTip().toStdString();
	EXPECT_EQ(panel->lightmapMarker("view.key"), nullptr);
	// its radii are in the columns of the directions
	ASSERT_NE(panel->radiusSpinner("view.camera", false), nullptr);
	ASSERT_NE(panel->radiusSpinner("view.camera", true), nullptr);
	EXPECT_EQ(panel->azimuthSpinner("view.camera"), nullptr);
	EXPECT_DOUBLE_EQ(panel->radiusSpinner("view.camera", true)->value(), 20.0);
	panel->radiusSpinner("view.camera", true)->setValue(8.0);
	emit panel->radiusSpinner("view.camera", true)->valueEdited(8.0);
	// the begin radius follows the end one down
	EXPECT_EQ(window.lighting()->lighting().find("view.camera")->AttenuationEnd, 8.f);
	EXPECT_EQ(window.lighting()->lighting().find("view.camera")->AttenuationBegin, 8.f);
	// the settings keep them
	EXPECT_EQ(settings.lighting().find("view.camera")->AttenuationEnd, 8.f);
	for (const SLight &light : window.lighting()->lighting().Lights)
		EXPECT_EQ(panel->lightmapMarker(light.Id) != nullptr, light.InfluencesLightmaps) << light.Id;
	EXPECT_EQ(panel->lightmapMarker("scene.sun"), nullptr);
	window.leftTabs()->setCurrentIndex(0);
}

TEST(CUTMtledLighting, aLightMapMaterialSaysItIsShownWithoutItsLightmaps)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	ASSERT_TRUE(f.open("props/crate.obj", error)) << error.toStdString();
	const TMaterialId wood = f.material("Wood");
	ASSERT_NE(wood, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(wood));
	IMaterialEditTarget *target = f.target();
	ASSERT_NE(target, nullptr);
	// the line about what the view shows of it, and its level
	QString text;
	const auto lightmapLine = [target, &text]() {
		const QStringList problems = target->problems();
		const QVector<int> levels = target->problemLevels();
		for (int i = 0; i < problems.size(); ++i)
		{
			if (problems[i].contains("the view shows this material", Qt::CaseInsensitive))
			{
				text = problems[i];
				return i < levels.size() ? levels[i] : -1;
			}
		}
		text.clear();
		return -2;
	};
	EXPECT_EQ(lightmapLine(), -2);
	target->requestPreset(PresetShaderType, NLMTL::ShaderLightMap);
	f.settle();
	ASSERT_EQ(f.params().iShaderType, (sint32)NLMTL::ShaderLightMap);
	QString unavailable;
	const bool available = f.controller()->lightmaps()->available(&unavailable);

	// the line says what the Lightmaps switch shows: off, the Normal stand-in
	f.window()->lighting()->setLightmaps(false);
	f.settle();
	EXPECT_EQ(lightmapLine(), (int)ProblemInformation);
	EXPECT_TRUE(text.contains("without its lightmaps")) << text.toStdString();
	EXPECT_TRUE(text.startsWith(available ? "Lightmaps is off" : "The view shows")) << text.toStdString();
	EXPECT_TRUE(f.window()->materialPanel()->messageText().contains("without its lightmaps")) << f.window()->materialPanel()->messageText().toStdString();
	// on: the lightmaps of the preview, when the model can have them
	f.window()->lighting()->setLightmaps(true);
	f.settle();
	EXPECT_EQ(lightmapLine(), (int)ProblemInformation);
	if (available)
	{
		EXPECT_TRUE(text.startsWith("Lightmaps is on")) << text.toStdString();
		EXPECT_FALSE(text.contains("without its lightmaps")) << text.toStdString();
		EXPECT_FALSE(f.window()->materialPanel()->messageText().contains("without its lightmaps")) << f.window()->materialPanel()->messageText().toStdString();
	}
	else
	{
		EXPECT_TRUE(text.contains(unavailable)) << text.toStdString();
	}

	target->requestPreset(PresetShaderType, NLMTL::ShaderNormal);
	f.settle();
	EXPECT_EQ(lightmapLine(), -2);
	EXPECT_FALSE(f.window()->materialPanel()->messageText().contains("lightmaps"));
}
