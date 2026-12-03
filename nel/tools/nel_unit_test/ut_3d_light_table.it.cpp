/**
 * \file ut_3d_light_table.it.cpp
 * \brief The light table of the render traversal lights a model as the lights set up one by one in the
 * driver do, drawn with the drivers of the build into a window that is never shown.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The render traversal has two ways to give the lights of a model to the driver. The first sets up each
 * light of the model in a driver light slot (CRenderTrav::changeLightSetup): for a model without local
 * attenuation the lighting manager has put the attenuation by the distance and the cone of the light in
 * its factor, and the light is a point light without attenuation; a model with local attenuation gets the
 * light with its own attenuation and cone. The light table uploads each light once per frame and each
 * model selects lights by index with a factor (CRenderTrav::changeLightSetupTable, IDriver::setLights).
 * The two must light a model the same: each case is drawn both ways and the pictures are compared. The
 * first way is selected with the public switch of the traversal, CRenderTrav::_LightTableMode.
 *
 * A case is one model in front of the camera with the sun and the point lights of the case: one point
 * light at several distances, a spot light with the model inside its cone and near its edge, a point
 * light with an ambient colour, several lights up to the number a model takes and beyond it, the sun
 * alone; on a model without and with local attenuation, a model drawn by the wind tree vertex program,
 * and a model with a lightmapped material drawn before a lit one. With NL_UT_LIGHT_TABLE_PICTURES set to
 * a directory, the pictures of both ways are written there.
 *
 * A disabled test measures what drawing many lit models with many lights costs both ways.
 */

// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <nel/misc/types_nl.h>
#include <nel/misc/app_context.h>
#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/matrix.h>
#include <nel/misc/rgba.h>
#include <nel/misc/time_nl.h>
#include <nel/misc/uv.h>
#include <nel/misc/vector.h>

#include <nel/3d/driver.h>
#include <nel/3d/driver_user.h>
#include <nel/3d/frustum.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/meshvp_wind_tree.h>
#include <nel/3d/render_trav.h>
#include <nel/3d/scene.h>
#include <nel/3d/scene_user.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/texture_mem.h>
#include <nel/3d/u_camera.h>
#include <nel/3d/u_driver.h>
#include <nel/3d/u_instance.h>
#include <nel/3d/u_point_light.h>
#include <nel/3d/u_scene.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/viewport.h>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

const uint32 s_Size = 160;
// The camera looks along +Y at the model, which is at the origin
const float s_CameraDistance = 4.5f;
const float s_Fov = (float)NLMISC::Pi / 3.5f;
const float s_SphereRadius = 1.f;
// The point lights are on this side of the model, which the camera sees
const NLMISC::CVector s_LightSide(0.6f, -1.f, 0.7f);
const float s_AttenuationBegin = 1.f;
const float s_AttenuationEnd = 8.f;
const NLMISC::CRGBA s_Background(0, 0, 0, 255);

class CNelEnvironment : public ::testing::Environment
{
public:
	void SetUp() override
	{
		if (!NLMISC::INelContext::isContextInitialised())
			m_Context = new NLMISC::CApplicationContext();
	}
	void TearDown() override
	{
		delete m_Context;
		m_Context = nullptr;
	}

private:
	NLMISC::CApplicationContext *m_Context = nullptr;
};

::testing::Environment *const s_NelEnvironment = ::testing::AddGlobalTestEnvironment(new CNelEnvironment());

#ifdef NL_OS_WINDOWS
/// A top level window that is never shown, with a child window the driver draws into
class CHiddenRenderWindow
{
public:
	CHiddenRenderWindow(int width, int height)
	{
		WNDCLASSEXW windowClass = {};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.lpfnWndProc = DefWindowProcW;
		windowClass.hInstance = GetModuleHandleW(nullptr);
		windowClass.lpszClassName = L"nl_ut_3d_light_table";
		RegisterClassExW(&windowClass);
		// the top level window has no WS_VISIBLE, and nothing shows it
		m_TopLevel = CreateWindowExW(WS_EX_NOACTIVATE, windowClass.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, width + 64, height + 64,
		    nullptr, nullptr, windowClass.hInstance, nullptr);
		if (m_TopLevel)
			m_Child = CreateWindowExW(0, windowClass.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, width,
			    height, m_TopLevel, nullptr, windowClass.hInstance, nullptr);
		if (!m_Child)
			m_Error = NLMISC::toString("The hidden window could not be made (error %u).", (uint)GetLastError());
	}
	~CHiddenRenderWindow()
	{
		if (m_TopLevel)
			DestroyWindow(m_TopLevel);
	}
	bool isValid() const { return m_Child != nullptr && !IsWindowVisible(m_TopLevel); }
	const std::string &error() const { return m_Error; }
	nlWindow child() const { return m_Child; }

private:
	HWND m_TopLevel = nullptr;
	HWND m_Child = nullptr;
	std::string m_Error;
};
#endif

const char *driverName(NL3D::UDriver::TDriver driver)
{
	switch (driver)
	{
	case NL3D::UDriver::OpenGl:
		return "OpenGl";
	case NL3D::UDriver::OpenGl3:
		return "OpenGl3";
	case NL3D::UDriver::Direct3d:
		return "Direct3d";
	default:
		return "Other";
	}
}

/// Whether this build has the driver; the test depends on the drivers it has, so a missing library is a fault
bool driverBuilt(NL3D::UDriver::TDriver driver)
{
	switch (driver)
	{
	case NL3D::UDriver::OpenGl:
#ifdef NL_UT_DRIVER_OPENGL
		return true;
#else
		return false;
#endif
	case NL3D::UDriver::OpenGl3:
#ifdef NL_UT_DRIVER_OPENGL3
		return true;
#else
		return false;
#endif
	case NL3D::UDriver::Direct3d:
#ifdef NL_UT_DRIVER_DIRECT3D
		return true;
#else
		return false;
#endif
	default:
		return false;
	}
}

/// The models of the cases, each a shape of its own
enum TModel
{
	SphereModel, // lit, without local attenuation
	SphereLocalModel, // lit, with local attenuation
	WindTreeModel, // lit by the wind tree vertex program, without local attenuation
	WindTreeLocalModel, // lit by the wind tree vertex program, with local attenuation
	LightmapModel, // a lightmapped half drawn before a lit half, without local attenuation
	LightmapLastModel, // a lit half drawn before a lightmapped half, without local attenuation
	NumModels
};

const char *s_ShapeNames[NumModels] = { "ut_lt_sphere.shape", "ut_lt_sphere_local.shape", "ut_lt_wind_tree.shape", "ut_lt_wind_tree_local.shape",
	"ut_lt_lightmap.shape", "ut_lt_lightmap_last.shape" };

struct CLightDesc
{
	NLMISC::CVector Pos;
	NLMISC::CRGBA Ambient;
	NLMISC::CRGBA Diffuse;
	NLMISC::CRGBA Specular;
	bool Spot;
	// the spot points at the origin, turned away from it by this angle
	float SpotTurn;
	bool InfluenceLightMap;
	float AttenuationBegin;
	float AttenuationEnd;

	CLightDesc()
	    : Ambient(NLMISC::CRGBA::Black)
	    , Diffuse(255, 225, 170)
	    , Specular(200, 200, 200)
	    , Spot(false)
	    , SpotTurn(0.f)
	    , InfluenceLightMap(false)
	    , AttenuationBegin(s_AttenuationBegin)
	    , AttenuationEnd(s_AttenuationEnd)
	{
	}
};

struct CModelDesc
{
	TModel Model;
	NLMISC::CVector Pos;

	CModelDesc(TModel model, const NLMISC::CVector &pos)
	    : Model(model)
	    , Pos(pos)
	{
	}
};

struct CCaseDesc
{
	std::string Name;
	std::vector<CModelDesc> Models;
	uint MaxLightContribution;
	std::vector<CLightDesc> Lights;
	// the distance of the camera from the origin, on the -Y side
	float CameraDistance;
	// the frame before the one that is read has the camera elsewhere
	bool MoveCamera;
	// a light table of this many entries, smaller than the one of the driver (CRenderTrav::LightTableLimit)
	uint TableLimit;

	CCaseDesc()
	    : MaxLightContribution(3)
	    , CameraDistance(s_CameraDistance)
	    , MoveCamera(false)
	    , TableLimit(0)
	{
	}

	/// One model of the case, at the origin
	void setModel(TModel model)
	{
		Models.assign(1, CModelDesc(model, NLMISC::CVector::Null));
	}
};

NLMISC::CVector lightAt(float distance)
{
	return s_LightSide.normed() * distance;
}

/// The lights around the model, on a ring on its side towards the camera
std::vector<CLightDesc> ringOfLights(uint count)
{
	static const NLMISC::CRGBA colours[6] = { NLMISC::CRGBA(255, 60, 60), NLMISC::CRGBA(60, 255, 60), NLMISC::CRGBA(60, 60, 255),
		NLMISC::CRGBA(255, 255, 60), NLMISC::CRGBA(60, 255, 255), NLMISC::CRGBA(255, 60, 255) };
	std::vector<CLightDesc> lights;
	for (uint i = 0; i < count; ++i)
	{
		const float angle = 2.f * (float)NLMISC::Pi * (float)i / (float)count + 0.3f;
		CLightDesc light;
		// at several distances, so that the lighting manager orders them
		const float distance = 2.2f + 0.35f * (float)i;
		light.Pos = NLMISC::CVector(cosf(angle) * 0.8f, -0.9f, sinf(angle) * 0.8f).normed() * distance;
		light.Diffuse = colours[i % 6];
		light.Specular = NLMISC::CRGBA(colours[i % 6].R / 2, colours[i % 6].G / 2, colours[i % 6].B / 2);
		lights.push_back(light);
	}
	return lights;
}

/// The cases of the lit models, without and with local attenuation
std::vector<CCaseDesc> litCases()
{
	std::vector<CCaseDesc> cases;
	const TModel litModels[2] = { SphereModel, SphereLocalModel };
	const char *suffix[2] = { "", "_local" };
	for (uint m = 0; m < 2; ++m)
	{
		CCaseDesc c;
		c.setModel(litModels[m]);

		c.Name = std::string("sun_only") + suffix[m];
		c.Lights.clear();
		cases.push_back(c);

		const float distances[4] = { 1.5f, 3.f, 5.f, 7.f };
		for (uint d = 0; d < 4; ++d)
		{
			c.Name = NLMISC::toString("point_at_%.1f", distances[d]) + suffix[m];
			c.Lights.assign(1, CLightDesc());
			c.Lights[0].Pos = lightAt(distances[d]);
			cases.push_back(c);
		}

		c.Name = std::string("spot_inside") + suffix[m];
		c.Lights.assign(1, CLightDesc());
		c.Lights[0].Pos = lightAt(4.f);
		c.Lights[0].Spot = true;
		cases.push_back(c);

		c.Name = std::string("spot_near_edge") + suffix[m];
		// the cone is from 22.5 to 45 degrees: the model centre is at 37 degrees off the axis
		c.Lights[0].SpotTurn = (float)NLMISC::Pi * 37.f / 180.f;
		cases.push_back(c);

		c.Name = std::string("point_with_ambient") + suffix[m];
		c.Lights.assign(1, CLightDesc());
		c.Lights[0].Pos = lightAt(3.f);
		c.Lights[0].Ambient = NLMISC::CRGBA(90, 60, 30);
		cases.push_back(c);

		c.Name = std::string("lights_3_of_3") + suffix[m];
		c.Lights = ringOfLights(3);
		cases.push_back(c);

		c.Name = std::string("lights_5_of_3") + suffix[m];
		c.Lights = ringOfLights(5);
		cases.push_back(c);

		c.Name = std::string("lights_6_of_6") + suffix[m];
		c.MaxLightContribution = 6;
		c.Lights = ringOfLights(6);
		cases.push_back(c);

		c.Name = std::string("lights_8_of_6") + suffix[m];
		c.Lights = ringOfLights(8);
		cases.push_back(c);
	}
	return cases;
}

/// The cases of the model drawn by the vertex program of the wind tree, without and with local attenuation
std::vector<CCaseDesc> windTreeCases()
{
	std::vector<CCaseDesc> cases;
	const TModel models[2] = { WindTreeModel, WindTreeLocalModel };
	const char *suffix[2] = { "", "_local" };
	for (uint m = 0; m < 2; ++m)
	{
		CCaseDesc c;
		c.setModel(models[m]);
		c.Name = std::string("wind_tree_point_at_3.0") + suffix[m];
		c.Lights.assign(1, CLightDesc());
		c.Lights[0].Pos = lightAt(3.f);
		cases.push_back(c);

		// the cone of a spot is in the factor of a model without local attenuation, in the program otherwise
		c.Name = std::string("wind_tree_spot_near_edge") + suffix[m];
		c.Lights[0].Pos = lightAt(4.f);
		c.Lights[0].Spot = true;
		c.Lights[0].SpotTurn = (float)NLMISC::Pi * 37.f / 180.f;
		cases.push_back(c);

		c.Name = std::string("wind_tree_lights_3_of_3") + suffix[m];
		c.Lights = ringOfLights(3);
		cases.push_back(c);
	}
	return cases;
}

/// The cases of the model with a lightmapped material, which is drawn before its lit material
std::vector<CCaseDesc> lightmapCases()
{
	std::vector<CCaseDesc> cases;
	CCaseDesc c;
	c.setModel(LightmapModel);
	c.Name = "lightmap_then_lit_point_at_3.0";
	c.Lights.assign(1, CLightDesc());
	c.Lights[0].Pos = lightAt(3.f);
	cases.push_back(c);

	c.Name = "lightmap_dynamic_light_then_lit";
	c.Lights[0].InfluenceLightMap = true;
	cases.push_back(c);

	// lit models before, between and after models with a lightmap, which leave the lighting of the
	// driver to the lightmap (the last material of the second model is lightmapped)
	c.Name = "models_lightmaps_between_lit_models";
	c.CameraDistance = 10.f;
	c.Models.clear();
	c.Models.push_back(CModelDesc(SphereModel, NLMISC::CVector(-3.6f, -1.5f, 0.f)));
	c.Models.push_back(CModelDesc(LightmapLastModel, NLMISC::CVector(-1.2f, -0.5f, 0.f)));
	c.Models.push_back(CModelDesc(SphereModel, NLMISC::CVector(1.2f, 0.5f, 0.f)));
	c.Models.push_back(CModelDesc(LightmapModel, NLMISC::CVector(3.6f, 1.5f, 0.f)));
	c.Models.push_back(CModelDesc(SphereModel, NLMISC::CVector(0.f, 3.f, 2.5f)));
	c.Lights.assign(1, CLightDesc());
	c.Lights[0].Pos = NLMISC::CVector(0.f, -3.f, 1.5f);
	c.Lights[0].AttenuationBegin = 9.f;
	c.Lights[0].AttenuationEnd = 18.f;
	c.Lights[0].InfluenceLightMap = true;
	cases.push_back(c);

	return cases;
}

/// The cases of several models in a frame, which the light table sets up one after the other
std::vector<CCaseDesc> severalModelCases()
{
	std::vector<CCaseDesc> cases;
	const float row[4] = { -3.6f, -1.2f, 1.2f, 3.6f };
	CCaseDesc c;
	c.CameraDistance = 10.f;
	for (uint i = 0; i < 4; ++i)
		c.Models.push_back(CModelDesc(SphereModel, NLMISC::CVector(row[i], 0.f, 0.f)));

	// one light that reaches the four models before its attenuation begins: one light setup for them all
	c.Name = "models_same_lights";
	c.Lights.assign(1, CLightDesc());
	c.Lights[0].Pos = NLMISC::CVector(0.f, -3.f, 1.5f);
	c.Lights[0].AttenuationBegin = 8.f;
	c.Lights[0].AttenuationEnd = 16.f;
	cases.push_back(c);

	// small lights: three for the first and the third model, one for the second and none for the last,
	// so that slots are disabled and enabled again from one model to the next
	std::vector<CLightDesc> smallLights;
	{
		CLightDesc light;
		light.AttenuationBegin = 0.5f;
		light.AttenuationEnd = 2.f;
		const NLMISC::CVector offsets[3] = { NLMISC::CVector(-0.6f, -1.3f, 0.6f), NLMISC::CVector(0.6f, -1.3f, 0.6f),
			NLMISC::CVector(0.f, -1.3f, -0.7f) };
		const NLMISC::CRGBA colours[3] = { NLMISC::CRGBA(255, 80, 80), NLMISC::CRGBA(80, 255, 80), NLMISC::CRGBA(80, 80, 255) };
		for (uint k = 0; k < 3; ++k)
		{
			light.Diffuse = colours[k];
			light.Pos = NLMISC::CVector(row[0], 0.f, 0.f) + offsets[k];
			smallLights.push_back(light);
			light.Pos = NLMISC::CVector(row[2], 0.f, 0.f) + offsets[k];
			smallLights.push_back(light);
		}
		light.Diffuse = NLMISC::CRGBA(255, 255, 120);
		light.Pos = NLMISC::CVector(row[1], -1.3f, 0.5f);
		smallLights.push_back(light);
	}
	c.Name = "models_light_counts";
	c.Lights = smallLights;
	cases.push_back(c);

	// one light at several distances from the models: the same entry of the table at other factors
	c.Name = "models_same_light_other_factors";
	c.Lights.assign(1, CLightDesc());
	c.Lights[0].Pos = NLMISC::CVector(row[0] - 1.f, -1.5f, 0.5f);
	c.Lights[0].AttenuationBegin = 1.f;
	c.Lights[0].AttenuationEnd = 9.f;
	cases.push_back(c);

	// models without and with local attenuation in turn, in the same two lights
	c.Name = "models_local_attenuation_in_turn";
	for (uint i = 0; i < 4; ++i)
		c.Models[i].Model = (i % 2) ? SphereLocalModel : SphereModel;
	c.Lights.assign(2, CLightDesc());
	c.Lights[0].Pos = NLMISC::CVector(-2.f, -2.5f, 1.f);
	c.Lights[0].AttenuationEnd = 9.f;
	c.Lights[1].Pos = NLMISC::CVector(2.5f, -2.f, -1.f);
	c.Lights[1].Diffuse = NLMISC::CRGBA(120, 160, 255);
	c.Lights[1].AttenuationEnd = 9.f;
	cases.push_back(c);
	for (uint i = 0; i < 4; ++i)
		c.Models[i].Model = SphereModel;

	// the camera somewhere else in the frame before, with the lights of the models as they were
	c.Name = "models_camera_moved";
	c.MoveCamera = true;
	c.Lights = smallLights;
	cases.push_back(c);
	c.MoveCamera = false;

	// a table of four entries, which the traversal flushes within the frame: an entry holds another light after
	c.Name = "models_table_flushed";
	c.TableLimit = 4;
	c.Lights.clear();
	{
		CLightDesc shared;
		shared.Pos = NLMISC::CVector(0.f, -3.f, 2.f);
		shared.AttenuationBegin = 8.f;
		shared.AttenuationEnd = 16.f;
		shared.Diffuse = NLMISC::CRGBA(120, 120, 120);
		c.Lights.push_back(shared);
		const NLMISC::CRGBA colours[4] = { NLMISC::CRGBA(255, 80, 80), NLMISC::CRGBA(80, 255, 80), NLMISC::CRGBA(80, 80, 255),
			NLMISC::CRGBA(255, 255, 80) };
		for (uint i = 0; i < 4; ++i)
		{
			CLightDesc own;
			own.Pos = NLMISC::CVector(row[i] + 0.5f, -1.3f, 0.5f);
			own.AttenuationBegin = 0.5f;
			own.AttenuationEnd = 2.f;
			own.Diffuse = colours[i];
			c.Lights.push_back(own);
		}
	}
	cases.push_back(c);
	c.TableLimit = 0;

	return cases;
}

/// What a face of the sphere is made of: the index of its material
typedef uint (*TFaceMaterial)(const NLMISC::CVector &centre);

uint singleMaterial(const NLMISC::CVector & /* centre */)
{
	return 0;
}

/// The half of the sphere on the left of the camera is lightmapped (material 0, drawn first)
uint lightmapLeftHalf(const NLMISC::CVector &centre)
{
	return centre.x < 0.f ? 0 : 1;
}

/// The half of the sphere on the left of the camera is lightmapped (material 1, drawn last)
uint lightmapLeftHalfLast(const NLMISC::CVector &centre)
{
	return centre.x < 0.f ? 1 : 0;
}

void buildSphere(NL3D::CMesh::CMeshBuild &mb, uint rings, uint segments, TFaceMaterial faceMaterial)
{
	const uint row = segments + 1;
	for (uint r = 0; r <= rings; ++r)
	{
		const float theta = (float)NLMISC::Pi * (float)r / (float)rings;
		for (uint s = 0; s <= segments; ++s)
		{
			const float phi = 2.f * (float)NLMISC::Pi * (float)s / (float)segments;
			mb.Vertices.push_back(NLMISC::CVector(sinf(theta) * cosf(phi), sinf(theta) * sinf(phi), cosf(theta)) * s_SphereRadius);
		}
	}
	for (uint r = 0; r < rings; ++r)
	{
		for (uint s = 0; s < segments; ++s)
		{
			const uint quad[4] = { r * row + s, r * row + s + 1, (r + 1) * row + s + 1, (r + 1) * row + s };
			const uint tri[2][3] = { { quad[0], quad[1], quad[2] }, { quad[0], quad[2], quad[3] } };
			for (uint t = 0; t < 2; ++t)
			{
				NL3D::CMesh::CFace face;
				NLMISC::CVector centre = NLMISC::CVector::Null;
				for (uint k = 0; k < 3; ++k)
				{
					const uint v = tri[t][k];
					face.Corner[k].Vertex = (sint32)v;
					face.Corner[k].Normal = mb.Vertices[v].normed();
					const float u = (float)(v % row) / (float)segments;
					const float w = (float)(v / row) / (float)rings;
					face.Corner[k].Uvws[0] = NLMISC::CUVW(u, w, 0.f);
					face.Corner[k].Uvws[1] = NLMISC::CUVW(u, w, 0.f);
					// no wind for the wind tree vertex program: its levels come from the colour
					face.Corner[k].Color = NLMISC::CRGBA(0, 0, 0, 255);
					centre += mb.Vertices[v];
				}
				face.MaterialId = (sint32)faceMaterial(centre / 3.f);
				face.SmoothGroup = 0;
				mb.Faces.push_back(face);
			}
		}
	}
}

NL3D::CMaterial litMaterial()
{
	NL3D::CMaterial mat;
	mat.initLighted();
	mat.setLighting(true, NLMISC::CRGBA::Black, NLMISC::CRGBA(255, 255, 255), NLMISC::CRGBA(230, 230, 230), NLMISC::CRGBA(120, 120, 120), 20.f);
	// the face nearest to the camera is drawn whatever the winding
	mat.setDoubleSided(true);
	return mat;
}

NL3D::CTextureMem *plainTexture(NLMISC::CRGBA colour)
{
	const uint side = 8;
	uint8 *data = new uint8[side * side * 4];
	for (uint i = 0; i < side * side; ++i)
	{
		data[i * 4 + 0] = colour.R;
		data[i * 4 + 1] = colour.G;
		data[i * 4 + 2] = colour.B;
		data[i * 4 + 3] = colour.A;
	}
	NL3D::CTextureMem *texture = new NL3D::CTextureMem(data, side * side * 4, true, false, side, side);
	return texture;
}

NL3D::CMaterial lightmappedMaterial()
{
	NL3D::CMaterial lightmapped;
	lightmapped.setShader(NL3D::CMaterial::LightMap);
	lightmapped.setTexture(0, plainTexture(NLMISC::CRGBA(200, 200, 200, 255)));
	lightmapped.setLightMap(0, plainTexture(NLMISC::CRGBA(90, 90, 90, 255)));
	lightmapped.setLightMapFactor(0, NLMISC::CRGBA::White);
	lightmapped.setLighting(true, NLMISC::CRGBA::Black, NLMISC::CRGBA(255, 255, 255), NLMISC::CRGBA(230, 230, 230));
	lightmapped.setDoubleSided(true);
	return lightmapped;
}

NL3D::CMesh *buildShape(TModel model)
{
	NL3D::CMesh::CMeshBuild mb;
	NL3D::CMeshBase::CMeshBaseBuild mbb;
	mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag;
	switch (model)
	{
	case SphereModel:
	case SphereLocalModel:
		buildSphere(mb, 24, 48, singleMaterial);
		mbb.Materials.push_back(litMaterial());
		mbb.UseLightingLocalAttenuation = model == SphereLocalModel;
		break;
	case WindTreeModel:
	case WindTreeLocalModel: {
		mb.VertexFlags |= NL3D::CVertexBuffer::PrimaryColorFlag;
		buildSphere(mb, 24, 48, singleMaterial);
		mbb.Materials.push_back(litMaterial());
		mbb.UseLightingLocalAttenuation = model == WindTreeLocalModel;
		NL3D::CMeshVPWindTree *windTree = new NL3D::CMeshVPWindTree();
		for (uint i = 0; i < NL3D::CMeshVPWindTree::HrcDepth; ++i)
		{
			windTree->Frequency[i] = 0.f;
			windTree->FrequencyWindFactor[i] = 0.f;
			windTree->PowerXY[i] = 0.f;
			windTree->PowerZ[i] = 0.f;
			windTree->Bias[i] = 0.f;
		}
		windTree->SpecularLighting = true;
		mb.MeshVertexProgram = windTree;
		break;
	}
	case LightmapModel:
	case LightmapLastModel: {
		mb.VertexFlags |= NL3D::CVertexBuffer::TexCoord0Flag | NL3D::CVertexBuffer::TexCoord1Flag;
		const bool last = model == LightmapLastModel;
		buildSphere(mb, 24, 48, last ? lightmapLeftHalfLast : lightmapLeftHalf);
		NL3D::CMaterial lit = litMaterial();
		lit.setTexture(0, plainTexture(NLMISC::CRGBA(200, 200, 200, 255)));
		mbb.Materials.push_back(last ? lit : lightmappedMaterial());
		mbb.Materials.push_back(last ? lightmappedMaterial() : lit);
		break;
	}
	default:
		break;
	}
	NL3D::CMesh *mesh = new NL3D::CMesh();
	mesh->build(mbb, mb);
	return mesh;
}

/// How two pictures of a case differ, over the colour channels of all pixels
struct CPictureDiff
{
	uint MaxDiff = 0; // the largest difference of a channel
	uint PixelsDiffering = 0; // the pixels with a channel that differs
	double MeanFirst = 0.0; // the mean of the channels of each picture
	double MeanSecond = 0.0;
};

CPictureDiff comparePictures(const NLMISC::CBitmap &first, const NLMISC::CBitmap &second)
{
	CPictureDiff diff;
	const uint width = std::min(first.getWidth(), second.getWidth());
	const uint height = std::min(first.getHeight(), second.getHeight());
	double sumFirst = 0.0, sumSecond = 0.0;
	for (uint y = 0; y < height; ++y)
	{
		for (uint x = 0; x < width; ++x)
		{
			const NLMISC::CRGBA a = first.getPixelColor(x, y);
			const NLMISC::CRGBA b = second.getPixelColor(x, y);
			const uint dr = (uint)std::abs((int)a.R - (int)b.R);
			const uint dg = (uint)std::abs((int)a.G - (int)b.G);
			const uint db = (uint)std::abs((int)a.B - (int)b.B);
			const uint d = std::max(dr, std::max(dg, db));
			diff.MaxDiff = std::max(diff.MaxDiff, d);
			if (d)
				++diff.PixelsDiffering;
			sumFirst += (double)a.R + a.G + a.B;
			sumSecond += (double)b.R + b.G + b.B;
		}
	}
	const double channels = 3.0 * (double)width * (double)height;
	if (channels > 0.0)
	{
		diff.MeanFirst = sumFirst / channels;
		diff.MeanSecond = sumSecond / channels;
	}
	return diff;
}

/// Where the pictures of the cases go, when the environment says so
std::string pictureDir()
{
	const char *dir = getenv("NL_UT_LIGHT_TABLE_PICTURES");
	return dir ? std::string(dir) : std::string();
}

void savePicture(const NLMISC::CBitmap &picture, const std::string &name)
{
	const std::string dir = pictureDir();
	if (dir.empty())
		return;
	NLMISC::CBitmap copy = picture;
	NLMISC::COFile file;
	const std::string path = dir + "/" + name + ".png";
	if (file.open(path))
		copy.writePNG(file, 24);
	else
		ADD_FAILURE() << "The picture " << path << " cannot be written.";
}

/// Sees, while a frame is drawn, whether the render traversal draws with the light table: the scene calls it
/// in the opaque part of each render, between the start and the end of the light setup of the traversal
class CLightPathObserver : public NL3D::ILandscapePolyDrawingCallback
{
public:
	CLightPathObserver()
	    : RenderTrav(nullptr)
	    , TableActive(0)
	    , TableInactive(0)
	{
	}
	void beginPolyDrawing() override
	{
		if (RenderTrav->_LightTableActive)
			++TableActive;
		else
			++TableInactive;
	}
	void endPolyDrawing() override { }

	NL3D::CRenderTrav *RenderTrav;
	uint TableActive;
	uint TableInactive;
};

class CLitScene
{
public:
	CLitScene()
	    : m_Driver(nullptr)
	    , m_Scene(nullptr)
	    , m_CameraDistance(s_CameraDistance)
	    , m_MoveCamera(false)
	{
	}
	~CLitScene() { release(); }

	/// Driver, scene and the shapes of the cases; false with the reason when the driver cannot draw here. The diagnostic
	/// options are given to the driver before its display is set (IDriver::setDiagnostics)
	bool init(NL3D::UDriver::TDriver driverType, nlWindow window, const std::vector<CCaseDesc> &cases, std::string &error,
	    uint32 diagnostics = 0)
	{
		try
		{
			m_Driver = NL3D::UDriver::createDriver(0, driverType);
		}
		catch (const NLMISC::Exception &e)
		{
			error = NLMISC::toString("The %s driver cannot be loaded: %s", driverName(driverType), e.what());
			m_Driver = nullptr;
			return false;
		}
		if (!m_Driver)
		{
			error = NLMISC::toString("The %s driver cannot be loaded.", driverName(driverType));
			return false;
		}
		if (diagnostics)
			static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver()->setDiagnostics(diagnostics);
		if (!m_Driver->setDisplay(window, NL3D::UDriver::CMode((uint16)s_Size, (uint16)s_Size, 32, true), false, true))
		{
			error = NLMISC::toString("The %s driver cannot draw into the hidden window (its log says why).", driverName(driverType));
			return false;
		}
#ifdef NL_OS_WINDOWS
		// The driver learns the size of a window it did not create from WM_SIZE, which reaches it only
		// through its window procedure: nothing passes the messages of the hidden window on
		NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
		typedef void (*TWindowProc)(NL3D::IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)driver->getWindowProc();
		if (proc)
			proc(driver, (HWND)window, WM_SIZE, SIZE_RESTORED, MAKELPARAM(s_Size, s_Size));
#endif
		// the graphics card the pictures and the tolerances are from
		printf("LTDRIVER|%s|%s\n", driverName(driverType), idriver().getVideocardInformation());
		m_Scene = m_Driver->createScene(false);
		// the shapes of the models of the cases, and only those: a shape is compiled when its instance is made
		NL3D::CScene &scene = this->scene();
		for (uint m = 0; m < NumModels; ++m)
		{
			bool used = false;
			for (uint c = 0; c < cases.size(); ++c)
			{
				for (uint i = 0; i < cases[c].Models.size(); ++i)
					used = used || cases[c].Models[i].Model == (TModel)m;
			}
			if (!used)
				continue;
			scene.getShapeBank()->add(s_ShapeNames[m], buildShape((TModel)m));
			// a hidden instance keeps the shape in the bank, which releases a shape without instances
			NL3D::UInstance anchor = m_Scene->createInstance(s_ShapeNames[m]);
			if (anchor.empty())
			{
				error = NLMISC::toString("The shape %s has no instance.", s_ShapeNames[m]);
				return false;
			}
			anchor.hide();
			m_Anchors.push_back(anchor);
		}
		m_Camera = m_Scene->getCam();
		m_Camera.setTransformMode(NL3D::UTransformable::DirectMatrix);
		m_Camera.setPerspective(s_Fov, 1.f, 0.1f, 100.f);
		placeCamera(false);

		// a weak sun from the camera side and above, so that the point lights show
		m_Scene->enableLightingSystem(true);
		m_Scene->setAmbientGlobal(NLMISC::CRGBA(8, 8, 8));
		m_Scene->setSunAmbient(NLMISC::CRGBA(25, 25, 30));
		m_Scene->setSunDiffuse(NLMISC::CRGBA(70, 65, 60));
		m_Scene->setSunSpecular(NLMISC::CRGBA(70, 65, 60));
		m_Scene->setSunDirection(NLMISC::CVector(-0.4f, 1.f, -0.8f));

		m_Observer.RenderTrav = &scene.getRenderTrav();
		m_Scene->setLandscapePolyDrawingCallback(&m_Observer);
		return true;
	}

	void release()
	{
		clear();
		if (m_Scene)
		{
			for (uint i = 0; i < m_Anchors.size(); ++i)
				m_Scene->deleteInstance(m_Anchors[i]);
			m_Anchors.clear();
			m_Scene->setLandscapePolyDrawingCallback(nullptr);
			m_Driver->deleteScene(m_Scene);
			m_Scene = nullptr;
		}
		if (m_Driver)
		{
			m_Driver->release();
			delete m_Driver;
			m_Driver = nullptr;
		}
	}

	NL3D::UDriver &driver() { return *m_Driver; }
	NL3D::IDriver &idriver() { return *static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver(); }
	NL3D::UScene &uscene() { return *m_Scene; }
	NL3D::CScene &scene() { return static_cast<NL3D::CSceneUser *>(m_Scene)->getScene(); }

	/// The models and the lights of a case
	void setup(const CCaseDesc &c)
	{
		clear();
		for (uint i = 0; i < c.Models.size(); ++i)
		{
			NL3D::UInstance instance = m_Scene->createInstance(s_ShapeNames[c.Models[i].Model]);
			if (instance.empty())
			{
				ADD_FAILURE() << "The shape " << s_ShapeNames[c.Models[i].Model] << " has no instance.";
				continue;
			}
			NLMISC::CMatrix m;
			m.identity();
			m.setPos(c.Models[i].Pos);
			instance.setTransformMode(NL3D::UTransformable::DirectMatrix);
			instance.setMatrix(m);
			m_Instances.push_back(instance);
		}
		m_CameraDistance = c.CameraDistance;
		m_MoveCamera = c.MoveCamera;
		placeCamera(false);
		scene().getRenderTrav().LightTableLimit = c.TableLimit;
		m_Scene->setMaxLightContribution(c.MaxLightContribution);
		for (uint i = 0; i < c.Lights.size(); ++i)
		{
			const CLightDesc &desc = c.Lights[i];
			NL3D::UPointLight light = m_Scene->createPointLight();
			light.setAmbient(desc.Ambient);
			light.setDiffuse(desc.Diffuse);
			light.setSpecular(desc.Specular);
			light.setupAttenuation(desc.AttenuationBegin, desc.AttenuationEnd);
			light.setInfluenceLightMap(desc.InfluenceLightMap);
			// the light points along its J vector, at the origin
			NLMISC::CVector j = (-desc.Pos).normed();
			NLMISC::CVector i0 = (j ^ NLMISC::CVector::K).normed();
			NLMISC::CVector k = i0 ^ j;
			if (desc.SpotTurn != 0.f)
			{
				// turn the axis away from the origin about K
				NLMISC::CMatrix turn;
				turn.identity();
				turn.rotate(NLMISC::CVector(0.f, 0.f, desc.SpotTurn), NLMISC::CMatrix::XYZ);
				NLMISC::CMatrix basis;
				basis.identity();
				basis.setRot(i0, j, k);
				basis = basis * turn;
				i0 = basis.getI();
				j = basis.getJ();
				k = basis.getK();
			}
			NLMISC::CMatrix m;
			m.identity();
			m.setRot(i0, j, k);
			m.setPos(desc.Pos);
			light.setTransformMode(NL3D::UTransformable::DirectMatrix);
			light.setMatrix(m);
			if (desc.Spot)
			{
				light.enableSpotlight(true);
				light.setupSpotAngle((float)NLMISC::Pi / 8.f, (float)NLMISC::Pi / 4.f);
			}
			m_Lights.push_back(light);
			m_LightDiffuse.push_back(desc.Diffuse);
		}
	}

	/// No model and no light
	void clear()
	{
		if (!m_Scene)
			return;
		for (uint i = 0; i < m_Lights.size(); ++i)
			m_Scene->deletePointLight(m_Lights[i]);
		m_Lights.clear();
		m_LightDiffuse.clear();
		for (uint i = 0; i < m_Instances.size(); ++i)
			m_Scene->deleteInstance(m_Instances[i]);
		m_Instances.clear();
		scene().getRenderTrav().LightTableLimit = 0;
	}

	/** The picture of the current case through the light table or through the lights set up one by one.
	 *  False when a render of the frames did not draw the way it was asked to.
	 */
	bool draw(bool lightTable, NLMISC::CBitmap &picture)
	{
		scene().getRenderTrav()._LightTableMode = lightTable;
		m_Observer.TableActive = 0;
		m_Observer.TableInactive = 0;
		// the second frame is the one that is read: the lights of the first are set up while it is drawn
		for (uint frame = 0; frame < 2; ++frame)
		{
			placeCamera(m_MoveCamera && frame == 0);
			m_Driver->clearBuffers(s_Background);
			m_Scene->render();
			if (frame == 1)
				m_Driver->getBuffer(picture);
			m_Driver->swapBuffers();
		}
		scene().getRenderTrav()._LightTableMode = true;
		return lightTable ? (m_Observer.TableActive > 0 && m_Observer.TableInactive == 0)
		                  : (m_Observer.TableActive == 0 && m_Observer.TableInactive > 0);
	}

	/** The light uploads of the driver for one frame of the current case, drawn through the light table or not.
	 *  The lights have another colour in the frame before, so that a driver that keeps what it uploaded from
	 *  one frame to the next (the uniform blocks of the OpenGL 3 driver) uploads them in the frame that counts.
	 */
	uint32 countLightUploads(bool lightTable)
	{
		scene().getRenderTrav()._LightTableMode = lightTable;
		uint32 uploads = 0;
		for (uint frame = 0; frame < 2; ++frame)
		{
			for (uint i = 0; i < m_Lights.size(); ++i)
				m_Lights[i].setDiffuse(frame == 0 ? NLMISC::CRGBA(40, 90, 140) : m_LightDiffuse[i]);
			placeCamera(false);
			m_Driver->clearBuffers(s_Background);
			m_Scene->render();
			uploads = idriver().profileSetupedLights();
			m_Driver->swapBuffers();
		}
		scene().getRenderTrav()._LightTableMode = true;
		return uploads;
	}

	/// The statistics of the programs of the driver, false for a driver without programs of its own
	bool programStats(NL3D::IDriver::CProgramStats &stats) { return idriver().getProgramStats(stats); }

private:
	/// The camera looks along +Y; elsewhere, it is to the side and above
	void placeCamera(bool elsewhere)
	{
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setPos(elsewhere ? NLMISC::CVector(2.f, -m_CameraDistance - 1.5f, 1.f) : NLMISC::CVector(0.f, -m_CameraDistance, 0.f));
		m_Camera.setMatrix(camera);
	}

	NL3D::UDriver *m_Driver;
	NL3D::UScene *m_Scene;
	std::vector<NL3D::UInstance> m_Instances;
	std::vector<NL3D::UInstance> m_Anchors;
	NL3D::UCamera m_Camera;
	std::vector<NL3D::UPointLight> m_Lights;
	std::vector<NLMISC::CRGBA> m_LightDiffuse;
	CLightPathObserver m_Observer;
	float m_CameraDistance;
	bool m_MoveCamera;
};

/// The kinds of cases, which differ in what their lights have
enum TCaseClass
{
	// the cases of models in a scene: the sun and up to seven lights, at most one of them with an ambient
	SceneCases,
	// the lights set up by the driver test of the slots: three lights besides the sun, with ambients and factors
	// from 90 to 255
	DriverSlotCases
};

/** The largest difference of a channel between the two ways, for a driver and a class of cases: none where the
 *  driver sets up the lights of a draw from the same values both ways, as the fixed function drivers and the
 *  programs the OpenGL 3 driver generates for each material do.
 *
 *  The combined programs of the OpenGL 3 driver read a table light and multiply its colour by the factor in
 *  floating point, where a light set up alone has its colour multiplied by the factor in 8 bits
 *  (CRGBA::modulateFromuiRGBOnly, which truncates) and a factor of 1. For each light whose factor is below 255,
 *  each of its diffuse and specular colours is then up to 1/255 brighter through the table, and so is its
 *  ambient for a light after the first slot (the first slot has the ambient of the object). Before it reaches a
 *  pixel, each term is scaled by the colour of the material, the angle and the attenuation, all at most 1. For n
 *  lights, the sun among them, the bound is then 2 + 3 (n - 1) steps of 1/255: two for the first slot, three for
 *  each other one; the truncated parts are spread between 0 and 1/255 and scaled down, so that they add up to far
 *  less. Measured on AMD Radeon 610M and NVIDIA GeForce RTX 5070 Laptop GPU, the same on both, case by case:
 *  - scene cases: 0 for the sun alone and with local attenuation where the factors are 255, 1 for one point or
 *    spot light, 2 for one light with an ambient and for three to seven lights;
 *  - the driver test of the slots: 3, its three lights having ambients and factors as low as 90.
 *  The tolerance is the measured largest difference of the class.
 */
uint tolerance(NL3D::UDriver::TDriver driver, TCaseClass caseClass = SceneCases)
{
	if (driver != NL3D::UDriver::OpenGl3)
		return 0;
	return caseClass == DriverSlotCases ? 3 : 2;
}

/** The OpenGL 3 driver draws with its combined programs: the programs it generates for each material are a
 *  fallback and a reference of the same definition, which CUT3DLightTablePerMaterial selects and compares with
 *  them. A driver that fell back here fails, as does a draw since the display was set that was drawn otherwise
 *  (drawn: after the draws). The other drivers have no programs of their own.
 */
bool checkCombinedPrograms(CLitScene &scene, NL3D::UDriver::TDriver driverType, bool drawn)
{
	if (driverType != NL3D::UDriver::OpenGl3)
		return true;
	NL3D::IDriver::CProgramStats stats;
	if (!scene.programStats(stats))
	{
		ADD_FAILURE() << "the OpenGL 3 driver gives no statistics of its programs";
		return false;
	}
	if (!stats.CombinedPrograms)
	{
		ADD_FAILURE() << "the OpenGL 3 driver fell back to the programs it generates for each material (its log says which "
		              << "combined program it could not build): the light table is tested with its combined programs";
		return false;
	}
	if (!drawn)
		return true;
	printf("LTPROGRAMS|%s|linked %u|separable %u|unlinked %u|per material %u|failed %u\n", driverName(driverType), stats.LinkedDraws,
	    stats.SeparableDraws, stats.UnlinkedDraws, stats.PerMaterialDraws, stats.FailedDraws);
	EXPECT_GT(stats.LinkedDraws + stats.SeparableDraws, 0u) << "no draw was drawn with the combined programs";
	EXPECT_EQ(stats.UnlinkedDraws, 0u) << "draws had a program of their own that could not be linked with the combined pixel program";
	EXPECT_EQ(stats.PerMaterialDraws, 0u) << "draws were drawn with programs generated for their material";
	EXPECT_EQ(stats.FailedDraws, 0u) << "draws had no program";
	return true;
}

#ifdef NL_OS_WINDOWS
/// Each case drawn with the lights set up one by one and with the light table, and the pictures compared
void checkCases(NL3D::UDriver::TDriver driverType, const std::vector<CCaseDesc> &cases)
{
	CHiddenRenderWindow window(s_Size, s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	CLitScene scene;
	std::string error;
	ASSERT_TRUE(scene.init(driverType, window.child(), cases, error)) << error;
	ASSERT_TRUE(checkCombinedPrograms(scene, driverType, false));

	printf("LT|driver|case|max diff|pixels differing|mean one by one|mean table|light shows (pixels)\n");
	for (uint c = 0; c < cases.size(); ++c)
	{
		const CCaseDesc &desc = cases[c];
		SCOPED_TRACE(desc.Name);

		// without the lights of the case: the lights must show in the picture
		CCaseDesc unlit = desc;
		unlit.Lights.clear();
		scene.setup(unlit);
		NLMISC::CBitmap sunOnly;
		EXPECT_TRUE(scene.draw(false, sunOnly)) << "the render traversal drew with the light table";

		// each way is the one that drew: the light table is active while the table frames are drawn only
		scene.setup(desc);
		NLMISC::CBitmap oneByOne, table, oneByOneAgain;
		EXPECT_TRUE(scene.draw(false, oneByOne)) << "the render traversal drew with the light table";
		EXPECT_TRUE(scene.draw(true, table)) << "the render traversal did not draw with the light table";
		EXPECT_TRUE(scene.draw(false, oneByOneAgain)) << "the render traversal drew with the light table";
		ASSERT_EQ(oneByOne.getWidth(), s_Size);
		ASSERT_EQ(oneByOne.getHeight(), s_Size);
		ASSERT_EQ(table.getWidth(), s_Size);
		ASSERT_EQ(table.getHeight(), s_Size);

		const std::string pictureName = std::string(driverName(driverType)) + "_" + desc.Name;
		savePicture(oneByOne, pictureName + "_one_by_one");
		savePicture(table, pictureName + "_table");

		// the model is drawn, and the lights of the case light it
		const CPictureDiff lightShows = comparePictures(oneByOne, sunOnly);
		EXPECT_GT(lightShows.MeanSecond, 1.0) << "the model is not drawn";
		if (!desc.Lights.empty())
			EXPECT_GT(lightShows.PixelsDiffering, 200u) << "the lights of the case do not show on the model";
		// the lights set up one by one give the same picture each time
		const CPictureDiff again = comparePictures(oneByOne, oneByOneAgain);
		EXPECT_EQ(again.MaxDiff, 0u) << "the lights set up one by one give another picture when drawn again";

		const CPictureDiff diff = comparePictures(oneByOne, table);
		printf("LT|%s|%s|%u|%u|%.2f|%.2f|%u\n", driverName(driverType), desc.Name.c_str(), diff.MaxDiff, diff.PixelsDiffering, diff.MeanFirst,
		    diff.MeanSecond, lightShows.PixelsDiffering);
		EXPECT_LE(diff.MaxDiff, tolerance(driverType)) << pictureName << ": " << diff.PixelsDiffering << " pixels differ, by up to "
		                                               << diff.MaxDiff << "; the mean of the channels is " << diff.MeanFirst
		                                               << " with the lights set up one by one and " << diff.MeanSecond << " with the light table";
	}
	checkCombinedPrograms(scene, driverType, true);
	fflush(stdout);
}
#endif

class CUT3DLightTable : public ::testing::TestWithParam<NL3D::UDriver::TDriver>
{
};

TEST_P(CUT3DLightTable, litModels)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const NL3D::UDriver::TDriver driverType = GetParam();
	if (!driverBuilt(driverType))
		GTEST_SKIP() << "this build has no " << driverName(driverType) << " driver";
	checkCases(driverType, litCases());
#endif
}

// The vertex programs of the wind tree are statics that outlive the driver that compiled them: the OpenGL 3
// driver adds a source of its own to them, which a program that another driver compiled does not allow, and
// the OpenGL driver does not draw a program the OpenGL 3 driver compiled. Only the first driver of the
// process draws the wind tree; ctest runs the test once more for each driver alone.
bool s_WindTreeDrawn = false;
NL3D::UDriver::TDriver s_WindTreeDriver = NL3D::UDriver::OpenGl;

TEST_P(CUT3DLightTable, windTreeModels)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const NL3D::UDriver::TDriver driverType = GetParam();
	if (!driverBuilt(driverType))
		GTEST_SKIP() << "this build has no " << driverName(driverType) << " driver";
	if (s_WindTreeDrawn && s_WindTreeDriver != driverType)
		GTEST_SKIP() << "the " << driverName(s_WindTreeDriver) << " driver drew the wind tree in this process; run the test alone for the "
		             << driverName(driverType) << " driver: --gtest_filter=*/" << driverName(driverType);
	s_WindTreeDrawn = true;
	s_WindTreeDriver = driverType;
	checkCases(driverType, windTreeCases());
#endif
}

TEST_P(CUT3DLightTable, lightmapModels)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const NL3D::UDriver::TDriver driverType = GetParam();
	if (!driverBuilt(driverType))
		GTEST_SKIP() << "this build has no " << driverName(driverType) << " driver";
	checkCases(driverType, lightmapCases());
#endif
}

TEST_P(CUT3DLightTable, severalModels)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const NL3D::UDriver::TDriver driverType = GetParam();
	if (!driverBuilt(driverType))
		GTEST_SKIP() << "this build has no " << driverName(driverType) << " driver";
	checkCases(driverType, severalModelCases());
#endif
}

// Models in one light setup cost the driver the light uploads of one model: a fixed function driver leaves a
// light slot that already holds what it would be set up with, the OpenGL 3 driver writes its blocks of lights
// when they change, which the models of one light setup do not do
TEST_P(CUT3DLightTable, sharedLightSetupUploads)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const NL3D::UDriver::TDriver driverType = GetParam();
	if (!driverBuilt(driverType))
		GTEST_SKIP() << "this build has no " << driverName(driverType) << " driver";

	// one light that reaches every model before its attenuation begins: the same factors for all
	CCaseDesc one;
	one.Name = "one_model";
	one.CameraDistance = 10.f;
	one.Lights.assign(1, CLightDesc());
	one.Lights[0].Pos = NLMISC::CVector(0.f, -3.f, 1.5f);
	one.Lights[0].AttenuationBegin = 8.f;
	one.Lights[0].AttenuationEnd = 16.f;
	CCaseDesc eight = one;
	eight.Name = "eight_models";
	for (uint i = 0; i < 8; ++i)
		eight.Models.push_back(CModelDesc(SphereModel, NLMISC::CVector(-3.6f + 2.4f * (float)(i % 4), 0.f, i < 4 ? -1.3f : 1.3f)));
	one.Models.assign(1, eight.Models[0]);
	std::vector<CCaseDesc> cases;
	cases.push_back(one);
	cases.push_back(eight);

	CHiddenRenderWindow window(s_Size, s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	CLitScene scene;
	std::string error;
	ASSERT_TRUE(scene.init(driverType, window.child(), cases, error)) << error;
	ASSERT_TRUE(checkCombinedPrograms(scene, driverType, false));

	uint32 uploads[2][2]; // [one way or the table][one model or eight]
	for (uint c = 0; c < 2; ++c)
	{
		scene.setup(cases[c]);
		uploads[0][c] = scene.countLightUploads(false);
		uploads[1][c] = scene.countLightUploads(true);
	}
	printf("LTUPLOADS|%s|one by one: %u for one model, %u for eight|light table: %u for one model, %u for eight\n", driverName(driverType),
	    uploads[0][0], uploads[0][1], uploads[1][0], uploads[1][1]);
	fflush(stdout);
	checkCombinedPrograms(scene, driverType, true);
	EXPECT_GT(uploads[0][0], 0u) << "the driver counts no light upload";
	EXPECT_GT(uploads[1][0], 0u) << "the driver counts no light upload";
	EXPECT_EQ(uploads[1][1], uploads[1][0]) << "eight models in one light setup cost more light uploads than one through the light table";
	EXPECT_EQ(uploads[0][1], uploads[0][0]) << "eight models in one light setup cost more light uploads than one with the lights set up one by one";
#endif
}

#ifdef NL_OS_WINDOWS
/// A lit sphere drawn with the driver alone, without a scene
class CDriverSphere
{
public:
	CDriverSphere()
	    : m_NumTriangles(0)
	{
		const uint rings = 24, segments = 48, row = segments + 1;
		m_VB.setVertexFormat(NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag);
		m_VB.setNumVertices((rings + 1) * row);
		{
			NL3D::CVertexBufferReadWrite vba;
			m_VB.lock(vba);
			for (uint r = 0; r <= rings; ++r)
			{
				const float theta = (float)NLMISC::Pi * (float)r / (float)rings;
				for (uint s = 0; s <= segments; ++s)
				{
					const float phi = 2.f * (float)NLMISC::Pi * (float)s / (float)segments;
					const NLMISC::CVector n(sinf(theta) * cosf(phi), sinf(theta) * sinf(phi), cosf(theta));
					vba.setVertexCoord(r * row + s, n);
					vba.setNormalCoord(r * row + s, n);
				}
			}
		}
		m_NumTriangles = rings * segments * 2;
		m_IB.setFormat(NL3D::CIndexBuffer::Indices16);
		m_IB.setNumIndexes(m_NumTriangles * 3);
		{
			NL3D::CIndexBufferReadWrite iba;
			m_IB.lock(iba);
			uint tri = 0;
			for (uint r = 0; r < rings; ++r)
			{
				for (uint s = 0; s < segments; ++s)
				{
					const uint a = r * row + s;
					const uint b = a + row;
					iba.setTri(tri++ * 3, a, a + 1, b + 1);
					iba.setTri(tri++ * 3, a, b + 1, b);
				}
			}
		}
		m_Material = litMaterial();
	}

	/// The sphere at the origin, seen from a camera at cameraPos that looks along +Y
	void draw(NL3D::UDriver &udriver, NL3D::IDriver &drv, const NLMISC::CVector &cameraPos, NLMISC::CBitmap &picture)
	{
		udriver.clearBuffers(s_Background);
		NL3D::CViewport viewport;
		viewport.initFullScreen();
		drv.setupViewport(viewport);
		NL3D::CFrustum frustum;
		frustum.initPerspective(s_Fov, 1.f, 0.1f, 100.f);
		drv.setFrustum(frustum.Left, frustum.Right, frustum.Bottom, frustum.Top, frustum.Near, frustum.Far, frustum.Perspective);
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setPos(cameraPos);
		drv.setupViewMatrixEx(camera.inverted(), cameraPos);
		drv.setupModelMatrix(NLMISC::CMatrix::Identity);
		drv.setAmbientColor(NLMISC::CRGBA(8, 8, 8));
		drv.activeVertexBuffer(m_VB);
		drv.activeIndexBuffer(m_IB);
		drv.renderTriangles(m_Material, 0, m_NumTriangles);
		udriver.getBuffer(picture);
		udriver.swapBuffers();
	}

private:
	NL3D::CVertexBuffer m_VB;
	NL3D::CIndexBuffer m_IB;
	NL3D::CMaterial m_Material;
	uint m_NumTriangles;
};

/// The lights of a model for setLights()
struct CSlotSetup
{
	sint16 Indices[4];
	uint8 Factors[4];
	uint Count;
	NLMISC::CRGBA Ambient;
	bool AttenuationInFactors;
};

/** The light a slot is set up with when the lights are set up one by one, from a light of the table: the
 *  colours times the factor in 8 bits, the ambient of the object for slot 0, and without local attenuation
 *  a point light without attenuation (CPointLight::setupDriverLight and setupDriverLightUserAttenuation)
 */
NL3D::CLight lightOfSlot(const NL3D::CLight &raw, uint8 factor, uint slot, NLMISC::CRGBA ambient, bool attenuationInFactors)
{
	const uint ufactor = factor + (factor >> 7);
	NLMISC::CRGBA amb = raw.getAmbiant(), diffuse = raw.getDiffuse(), specular = raw.getSpecular();
	amb.modulateFromuiRGBOnly(raw.getAmbiant(), ufactor);
	if (slot == 0)
		amb = ambient;
	diffuse.modulateFromuiRGBOnly(raw.getDiffuse(), ufactor);
	specular.modulateFromuiRGBOnly(raw.getSpecular(), ufactor);
	NL3D::CLight light;
	if (raw.getMode() == NL3D::CLight::DirectionalLight)
		light.setupDirectional(amb, diffuse, specular, raw.getDirection());
	else if (attenuationInFactors)
		light.setupPointLight(amb, diffuse, specular, raw.getPosition(), NLMISC::CVector::Null, 1.f, 0.f, 0.f);
	else if (raw.getMode() == NL3D::CLight::SpotLight)
		light.setupSpotLight(amb, diffuse, specular, raw.getPosition(), raw.getDirection(), raw.getExponent(), raw.getCutoff(),
		    raw.getConstantAttenuation(), raw.getLinearAttenuation(), raw.getQuadraticAttenuation());
	else
		light.setupPointLight(amb, diffuse, specular, raw.getPosition(), NLMISC::CVector::Null, raw.getConstantAttenuation(),
		    raw.getLinearAttenuation(), raw.getQuadraticAttenuation());
	return light;
}
#endif

// The slots the driver keeps from one setLights() to the next follow what else changes them: the camera, an
// entry of the table, the size of the table, a light or an enable state set by other code, the factor, the
// mode of attenuation, the ambient of the object, the number of lights. After each change the sphere drawn
// with setLights() is compared with the sphere drawn with the same lights set up one by one.
TEST_P(CUT3DLightTable, driverSlotChanges)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const NL3D::UDriver::TDriver driverType = GetParam();
	if (!driverBuilt(driverType))
		GTEST_SKIP() << "this build has no " << driverName(driverType) << " driver";

	CHiddenRenderWindow window(s_Size, s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	CLitScene lit;
	std::string error;
	ASSERT_TRUE(lit.init(driverType, window.child(), std::vector<CCaseDesc>(), error)) << error;
	ASSERT_TRUE(checkCombinedPrograms(lit, driverType, false));
	NL3D::IDriver &drv = lit.idriver();
	CDriverSphere sphere;

	std::vector<NL3D::CLight> table(4);
	table[0].setupDirectional(NLMISC::CRGBA(25, 25, 30), NLMISC::CRGBA(70, 65, 60), NLMISC::CRGBA(70, 65, 60), NLMISC::CVector(-0.4f, 1.f, -0.8f).normed());
	table[1].setupPointLight(NLMISC::CRGBA(40, 20, 10), NLMISC::CRGBA(255, 210, 160), NLMISC::CRGBA(200, 200, 200), NLMISC::CVector(1.3f, -2.f, 1.f),
	    NLMISC::CVector::Null);
	table[1].setupAttenuation(1.f, 6.f);
	table[2].setupSpotLight(NLMISC::CRGBA::Black, NLMISC::CRGBA(120, 160, 255), NLMISC::CRGBA(100, 100, 200), NLMISC::CVector(-1.5f, -2.5f, -0.5f),
	    NLMISC::CVector(1.5f, 2.5f, 0.5f).normed(), 3.f, (float)NLMISC::Pi / 2.f);
	table[2].setupAttenuation(1.f, 7.f);
	table[3].setupPointLight(NLMISC::CRGBA::Black, NLMISC::CRGBA(90, 255, 90), NLMISC::CRGBA(60, 200, 60), NLMISC::CVector(0.f, -2.f, -1.5f),
	    NLMISC::CVector::Null);
	table[3].setupAttenuation(1.f, 5.f);
	// another light for an entry that changes
	NL3D::CLight other;
	other.setupPointLight(NLMISC::CRGBA::Black, NLMISC::CRGBA(255, 80, 255), NLMISC::CRGBA(255, 80, 255), NLMISC::CVector(-1.f, -1.8f, 1.2f),
	    NLMISC::CVector::Null);
	other.setupAttenuation(1.f, 6.f);

	const NLMISC::CVector cameraA(0.f, -s_CameraDistance, 0.f);
	const NLMISC::CVector cameraB(1.5f, -s_CameraDistance - 1.f, 0.8f);

	CSlotSetup base;
	base.Indices[0] = 0;
	base.Indices[1] = 1;
	base.Indices[2] = 2;
	base.Indices[3] = 3;
	base.Factors[0] = 230;
	base.Factors[1] = 200;
	base.Factors[2] = 255;
	base.Factors[3] = 150;
	base.Count = 3;
	base.Ambient = NLMISC::CRGBA(30, 28, 34, 255);
	base.AttenuationInFactors = true;

	// The table as the driver has it, and the picture of a setup through setLights() and one by one
	std::vector<NL3D::CLight> driverTable;
	struct CStep
	{
		static void uploadTable(NL3D::IDriver &drv, std::vector<NL3D::CLight> &driverTable, const std::vector<NL3D::CLight> &table)
		{
			drv.setLightTableSize((uint)table.size());
			for (uint i = 0; i < table.size(); ++i)
				drv.setLightTableEntry(i, table[i]);
			driverTable = table;
		}
	};
	drv.enableLightTableMode(true);
	CStep::uploadTable(drv, driverTable, table);

	printf("LTSLOTS|driver|step|max diff|pixels differing|light uploads of the setLights() that is checked\n");
	// draws the setup through setLights() (after what the caller did since the last draw), then the same lights
	// set up one by one, and compares
	struct CCheck
	{
		static void run(CLitScene &lit, NL3D::IDriver &drv, CDriverSphere &sphere, const std::vector<NL3D::CLight> &driverTable, const CSlotSetup &setup,
		    const NLMISC::CVector &camera, NL3D::UDriver::TDriver driverType, const char *name, uint32 uploadsBefore)
		{
			SCOPED_TRACE(name);
			NLMISC::CBitmap table, oneByOne;
			drv.setLights(setup.Indices, setup.Factors, setup.Count, 0, setup.Ambient, setup.AttenuationInFactors);
			const uint32 uploads = drv.profileSetupedLights() - uploadsBefore;
			sphere.draw(lit.driver(), drv, camera, table);

			drv.enableLightTableMode(false);
			for (uint i = 0; i < drv.getMaxLight(); ++i)
			{
				if (i < setup.Count)
				{
					drv.setLight((uint8)i, lightOfSlot(driverTable[setup.Indices[i]], setup.Factors[i], i, setup.Ambient, setup.AttenuationInFactors));
					drv.enableLight((uint8)i, true);
				}
				else
				{
					drv.enableLight((uint8)i, false);
				}
			}
			sphere.draw(lit.driver(), drv, camera, oneByOne);
			drv.enableLightTableMode(true);

			const CPictureDiff diff = comparePictures(oneByOne, table);
			printf("LTSLOTS|%s|%s|%u|%u|%u\n", driverName(driverType), name, diff.MaxDiff, diff.PixelsDiffering, uploads);
			savePicture(table, std::string(driverName(driverType)) + "_slots_" + name + "_table");
			EXPECT_GT(diff.MeanFirst, 1.0) << "the sphere is not drawn";
			EXPECT_LE(diff.MaxDiff, tolerance(driverType, DriverSlotCases))
			    << name << ": " << diff.PixelsDiffering << " pixels differ, by up to " << diff.MaxDiff;
		}
	};

	// a first setup, then the same again: the slots hold it already
	drv.setLights(base.Indices, base.Factors, base.Count, 0, base.Ambient, base.AttenuationInFactors);
	CCheck::run(lit, drv, sphere, driverTable, base, cameraA, driverType, "same_setup_again", drv.profileSetupedLights());

	// the camera moves; the lights of the slots do not
	drv.setLights(base.Indices, base.Factors, base.Count, 0, base.Ambient, base.AttenuationInFactors);
	NLMISC::CBitmap unused;
	sphere.draw(lit.driver(), drv, cameraA, unused);
	CCheck::run(lit, drv, sphere, driverTable, base, cameraB, driverType, "camera_moved", drv.profileSetupedLights());

	// an entry in use holds another light
	drv.setLights(base.Indices, base.Factors, base.Count, 0, base.Ambient, base.AttenuationInFactors);
	drv.setLightTableEntry(1, other);
	driverTable[1] = other;
	CCheck::run(lit, drv, sphere, driverTable, base, cameraA, driverType, "entry_changed", drv.profileSetupedLights());
	drv.setLightTableEntry(1, table[1]);
	driverTable[1] = table[1];

	// the table is flushed and filled again with other lights at the same entries
	drv.setLights(base.Indices, base.Factors, base.Count, 0, base.Ambient, base.AttenuationInFactors);
	drv.setLightTableSize(1);
	drv.setLightTableSize(4);
	drv.setLightTableEntry(1, table[2]);
	drv.setLightTableEntry(2, table[1]);
	drv.setLightTableEntry(3, table[3]);
	driverTable[1] = table[2];
	driverTable[2] = table[1];
	CCheck::run(lit, drv, sphere, driverTable, base, cameraA, driverType, "table_flushed", drv.profileSetupedLights());
	CStep::uploadTable(drv, driverTable, table);

	// other code sets a slot up, or disables it
	drv.setLights(base.Indices, base.Factors, base.Count, 0, base.Ambient, base.AttenuationInFactors);
	drv.setLight(1, other);
	CCheck::run(lit, drv, sphere, driverTable, base, cameraA, driverType, "slot_set_up_by_other_code", drv.profileSetupedLights());
	drv.setLights(base.Indices, base.Factors, base.Count, 0, base.Ambient, base.AttenuationInFactors);
	drv.enableLight(1, false);
	CCheck::run(lit, drv, sphere, driverTable, base, cameraA, driverType, "slot_disabled_by_other_code", drv.profileSetupedLights());
	drv.setLights(base.Indices, base.Factors, base.Count, 0, base.Ambient, base.AttenuationInFactors);
	drv.setLight(0, other);
	CCheck::run(lit, drv, sphere, driverTable, base, cameraA, driverType, "slot_0_set_up_by_other_code", drv.profileSetupedLights());

	// another factor, the other mode of attenuation, another ambient of the object
	CSlotSetup setup = base;
	drv.setLights(base.Indices, base.Factors, base.Count, 0, base.Ambient, base.AttenuationInFactors);
	setup.Factors[1] = 90;
	CCheck::run(lit, drv, sphere, driverTable, setup, cameraA, driverType, "other_factor", drv.profileSetupedLights());
	setup.AttenuationInFactors = false;
	CCheck::run(lit, drv, sphere, driverTable, setup, cameraA, driverType, "local_attenuation", drv.profileSetupedLights());
	setup.Ambient = NLMISC::CRGBA(60, 20, 20, 255);
	CCheck::run(lit, drv, sphere, driverTable, setup, cameraA, driverType, "other_ambient", drv.profileSetupedLights());

	// fewer lights, then more
	setup = base;
	drv.setLights(base.Indices, base.Factors, base.Count, 0, base.Ambient, base.AttenuationInFactors);
	setup.Count = 1;
	CCheck::run(lit, drv, sphere, driverTable, setup, cameraA, driverType, "fewer_lights", drv.profileSetupedLights());
	drv.setLights(setup.Indices, setup.Factors, setup.Count, 0, setup.Ambient, setup.AttenuationInFactors);
	setup.Count = 4;
	CCheck::run(lit, drv, sphere, driverTable, setup, cameraA, driverType, "more_lights", drv.profileSetupedLights());

	drv.enableLightTableMode(false);
	checkCombinedPrograms(lit, driverType, true);
	fflush(stdout);
#endif
}

// A traversal draws with the light table when it is to, whatever the resets of the light setup before it: the
// mode used to flip at each reset, which the shadow projection does twice within a traversal
TEST_P(CUT3DLightTable, lightTableAfterUnpairedResets)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const NL3D::UDriver::TDriver driverType = GetParam();
	if (!driverBuilt(driverType))
		GTEST_SKIP() << "this build has no " << driverName(driverType) << " driver";

	CCaseDesc c;
	c.setModel(SphereModel);
	c.Name = "resets";
	c.Lights = ringOfLights(3);
	std::vector<CCaseDesc> cases(1, c);
	CHiddenRenderWindow window(s_Size, s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	CLitScene scene;
	std::string error;
	ASSERT_TRUE(scene.init(driverType, window.child(), cases, error)) << error;
	ASSERT_TRUE(checkCombinedPrograms(scene, driverType, false));
	scene.setup(c);

	NLMISC::CBitmap table, oneByOne;
	ASSERT_TRUE(scene.draw(true, table)) << "the render traversal did not draw with the light table";
	ASSERT_TRUE(scene.draw(false, oneByOne)) << "the render traversal drew with the light table";
	NL3D::CRenderTrav &renderTrav = scene.scene().getRenderTrav();
	for (uint resets = 1; resets <= 4; ++resets)
	{
		SCOPED_TRACE(testing::Message() << resets << " resets between the renders");
		for (uint way = 0; way < 2; ++way)
		{
			const bool lightTable = way == 0;
			// the resets ask for one mode and the other in turn, ending with either
			for (uint r = 0; r < resets; ++r)
				renderTrav.resetLightSetup((r + way) % 2 == 0);
			NLMISC::CBitmap picture;
			EXPECT_TRUE(scene.draw(lightTable, picture)) << (lightTable ? "the render traversal did not draw with the light table"
			                                                            : "the render traversal drew with the light table");
			EXPECT_EQ(comparePictures(lightTable ? table : oneByOne, picture).MaxDiff, 0u) << "another picture after the resets";
		}
	}
	checkCombinedPrograms(scene, driverType, true);
#endif
}

/** The largest difference of a channel between a driver and the legacy OpenGL driver, for the same lights set up
 *  the same way: their lighting is computed by other means (the fixed function lighting of each API, the programs
 *  of the OpenGL 3 driver in floating point), which round apart by a step, measured on both graphics cards of
 *  tolerance() for Direct3D and OpenGL 3, the lights set up one by one. The light table of the OpenGL 3 driver has
 *  a difference of its own (tolerance()), which the cases here stay within: 2 measured.
 */
uint crossDriverTolerance(NL3D::UDriver::TDriver driver, bool lightTable)
{
	return lightTable ? std::max(1u, tolerance(driver)) : 1;
}

/** A point light and a spot near the edge of its cone, with an ambient, without and with local attenuation; the
 *  lights and the sun have no specular, which the legacy OpenGL driver lights for a viewer at infinity
 *  (GL_LIGHT_MODEL_LOCAL_VIEWER is left false) where the others light it for the viewer where it is */
std::vector<CCaseDesc> ambientCases()
{
	std::vector<CCaseDesc> cases;
	const TModel models[2] = { SphereModel, SphereLocalModel };
	const char *suffix[2] = { "", "_local" };
	for (uint m = 0; m < 2; ++m)
	{
		CCaseDesc c;
		c.setModel(models[m]);
		c.Name = std::string("point_with_ambient") + suffix[m];
		c.Lights.assign(1, CLightDesc());
		c.Lights[0].Pos = lightAt(3.f);
		c.Lights[0].Ambient = NLMISC::CRGBA(90, 60, 30);
		c.Lights[0].Specular = NLMISC::CRGBA::Black;
		cases.push_back(c);

		c.Name = std::string("spot_with_ambient") + suffix[m];
		c.Lights[0].Pos = lightAt(4.f);
		c.Lights[0].Spot = true;
		c.Lights[0].SpotTurn = (float)NLMISC::Pi * 37.f / 180.f;
		cases.push_back(c);
	}
	return cases;
}

// The ambient of a point or spot light is attenuated with the light by distance and cone, as the fixed function
// lighting of legacy OpenGL and Direct3D does it: the OpenGL 3 driver gives a model with local attenuation the
// lighting of the others. A spot of a scene, a cone of a half space with a spot exponent, is lit by Direct3D as by
// legacy OpenGL
TEST_P(CUT3DLightTable, ambientLikeLegacyOpenGl)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const NL3D::UDriver::TDriver driverType = GetParam();
	if (!driverBuilt(driverType))
		GTEST_SKIP() << "this build has no " << driverName(driverType) << " driver";
	if (driverType == NL3D::UDriver::OpenGl)
		GTEST_SKIP() << "the legacy OpenGL driver is the reference";
	if (!driverBuilt(NL3D::UDriver::OpenGl))
		GTEST_SKIP() << "this build has no legacy OpenGL driver, the reference";

	const std::vector<CCaseDesc> cases = ambientCases();

	// the reference
	std::vector<NLMISC::CBitmap> reference(cases.size());
	{
		CHiddenRenderWindow window(s_Size, s_Size);
		ASSERT_TRUE(window.isValid()) << window.error();
		CLitScene scene;
		std::string error;
		ASSERT_TRUE(scene.init(NL3D::UDriver::OpenGl, window.child(), cases, error)) << error;
		scene.uscene().setSunSpecular(NLMISC::CRGBA::Black);
		for (uint c = 0; c < cases.size(); ++c)
		{
			scene.setup(cases[c]);
			EXPECT_TRUE(scene.draw(false, reference[c])) << "the render traversal drew with the light table";
		}
	}

	CHiddenRenderWindow window(s_Size, s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	CLitScene scene;
	std::string error;
	ASSERT_TRUE(scene.init(driverType, window.child(), cases, error)) << error;
	ASSERT_TRUE(checkCombinedPrograms(scene, driverType, false));
	scene.uscene().setSunSpecular(NLMISC::CRGBA::Black);
	printf("LTCROSS|driver|case|way|max diff|pixels differing|mean legacy OpenGL|mean driver\n");
	for (uint c = 0; c < cases.size(); ++c)
	{
		SCOPED_TRACE(cases[c].Name);
		scene.setup(cases[c]);
		for (uint way = 0; way < 2; ++way)
		{
			const bool lightTable = way == 1;
			NLMISC::CBitmap picture;
			EXPECT_TRUE(scene.draw(lightTable, picture)) << "the render traversal did not draw the way it was asked to";
			const CPictureDiff diff = comparePictures(reference[c], picture);
			const char *wayName = lightTable ? "light table" : "one by one";
			printf("LTCROSS|%s|%s|%s|%u|%u|%.2f|%.2f\n", driverName(driverType), cases[c].Name.c_str(), wayName, diff.MaxDiff, diff.PixelsDiffering,
			    diff.MeanFirst, diff.MeanSecond);
			savePicture(picture, std::string(driverName(driverType)) + "_cross_" + cases[c].Name + (lightTable ? "_table" : "_one_by_one"));
			EXPECT_LE(diff.MaxDiff, crossDriverTolerance(driverType, lightTable))
			    << wayName << ": " << diff.PixelsDiffering << " pixels differ from legacy OpenGL, by up to " << diff.MaxDiff << "; the mean of the channels is "
			    << diff.MeanFirst << " with legacy OpenGL and " << diff.MeanSecond << " with " << driverName(driverType);
		}
	}
	checkCombinedPrograms(scene, driverType, true);
	fflush(stdout);
#endif
}

#ifdef NL_OS_WINDOWS
/// The mean milliseconds of the render call and of the whole frame, over a number of frames
void timeFrames(CLitScene &lit, bool lightTable, uint numFrames, double &renderMs, double &frameMs)
{
	lit.scene().getRenderTrav()._LightTableMode = lightTable;
	for (uint f = 0; f < 10; ++f)
	{
		lit.driver().clearBuffers(s_Background);
		lit.uscene().render();
		lit.driver().swapBuffers();
	}
	lit.driver().finish();
	NLMISC::TTicks render = 0, frame = 0;
	for (uint f = 0; f < numFrames; ++f)
	{
		lit.driver().clearBuffers(s_Background);
		const NLMISC::TTicks start = NLMISC::CTime::getPerformanceTime();
		lit.uscene().render();
		const NLMISC::TTicks rendered = NLMISC::CTime::getPerformanceTime();
		lit.driver().finish();
		const NLMISC::TTicks finished = NLMISC::CTime::getPerformanceTime();
		render += rendered - start;
		frame += finished - start;
		lit.driver().swapBuffers();
	}
	renderMs = NLMISC::CTime::ticksToSecond(render) * 1000.0 / (double)numFrames;
	frameMs = NLMISC::CTime::ticksToSecond(frame) * 1000.0 / (double)numFrames;
	lit.scene().getRenderTrav()._LightTableMode = true;
}
#endif

// What the drawing of many lit models with many lights costs both ways: a measure, not a check, so it is
// disabled. Run it alone with --gtest_also_run_disabled_tests --gtest_filter=*submissionCost*
TEST_P(CUT3DLightTable, DISABLED_submissionCost)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const NL3D::UDriver::TDriver driverType = GetParam();
	if (!driverBuilt(driverType))
		GTEST_SKIP() << "this build has no " << driverName(driverType) << " driver";

	CHiddenRenderWindow window(s_Size, s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	CLitScene lit;
	std::string error;
	ASSERT_TRUE(lit.init(driverType, window.child(), std::vector<CCaseDesc>(), error)) << error;

	// a grid of small spheres in front of the camera, without and with local attenuation
	const uint side = 24;
	const float spacing = 2.5f;
	const float gridDistance = 45.f;
	std::vector<NL3D::UInstance> instances[2];
	for (uint local = 0; local < 2; ++local)
	{
		NL3D::CMesh::CMeshBuild mb;
		NL3D::CMeshBase::CMeshBaseBuild mbb;
		mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag;
		buildSphere(mb, 6, 12, singleMaterial);
		mbb.Materials.push_back(litMaterial());
		mbb.UseLightingLocalAttenuation = local != 0;
		NL3D::CMesh *mesh = new NL3D::CMesh();
		mesh->build(mbb, mb);
		const std::string name = NLMISC::toString("ut_lt_cost_%u.shape", local);
		lit.scene().getShapeBank()->add(name, mesh);
		for (uint z = 0; z < side; ++z)
		{
			for (uint x = 0; x < side; ++x)
			{
				NL3D::UInstance instance = lit.uscene().createInstance(name);
				ASSERT_FALSE(instance.empty());
				NLMISC::CMatrix m;
				m.identity();
				m.setPos(NLMISC::CVector(((float)x - 0.5f * (float)(side - 1)) * spacing, gridDistance, ((float)z - 0.5f * (float)(side - 1)) * spacing));
				instance.setTransformMode(NL3D::UTransformable::DirectMatrix);
				instance.setMatrix(m);
				instances[local].push_back(instance);
			}
		}
	}

	// point lights spread over the grid, a few of them spots
	const uint numLights = 96;
	std::vector<NL3D::UPointLight> lights;
	uint seed = 12345;
	for (uint i = 0; i < numLights; ++i)
	{
		float r[3];
		for (uint k = 0; k < 3; ++k)
		{
			seed = seed * 1103515245u + 12345u;
			r[k] = (float)((seed >> 8) & 0xffff) / 65535.f;
		}
		const float halfWidth = 0.5f * (float)side * spacing;
		NL3D::UPointLight light = lit.uscene().createPointLight();
		light.setDiffuse(NLMISC::CRGBA((uint8)(128 + 127 * r[0]), (uint8)(128 + 127 * r[1]), (uint8)(128 + 127 * r[2])));
		light.setupAttenuation(1.f, 6.f);
		NLMISC::CMatrix m;
		m.identity();
		m.setPos(NLMISC::CVector((2.f * r[0] - 1.f) * halfWidth, gridDistance - 2.f + 4.f * r[1], (2.f * r[2] - 1.f) * halfWidth));
		light.setTransformMode(NL3D::UTransformable::DirectMatrix);
		light.setMatrix(m);
		if (i % 4 == 0)
			light.enableSpotlight(true);
		lights.push_back(light);
	}

	NL3D::UCamera camera = lit.uscene().getCam();
	camera.setPerspective((float)NLMISC::Pi / 2.2f, 1.f, 0.1f, 200.f);

	// Blocks of frames one way and the other in turn; the fastest block and the median of each way are
	// kept, as the machine does other work meanwhile
	const uint numFrames = 50;
	const uint numBlocks = 9;
	for (uint local = 0; local < 2; ++local)
	{
		for (uint i = 0; i < instances[local].size(); ++i)
			instances[local][i].show();
		for (uint i = 0; i < instances[1 - local].size(); ++i)
			instances[1 - local][i].hide();
		std::vector<double> renderMs[2], frameMs[2];
		for (uint block = 0; block < numBlocks; ++block)
		{
			for (uint table = 0; table < 2; ++table)
			{
				double render, frame;
				timeFrames(lit, table != 0, numFrames, render, frame);
				renderMs[table].push_back(render);
				frameMs[table].push_back(frame);
			}
		}
		for (uint table = 0; table < 2; ++table)
		{
			std::sort(renderMs[table].begin(), renderMs[table].end());
			std::sort(frameMs[table].begin(), frameMs[table].end());
			printf("LTCOST|%s|%s|%s|render min %.3f median %.3f ms|frame min %.3f median %.3f ms\n", driverName(driverType),
			    local ? "local attenuation" : "attenuation in factors", table ? "light table" : "one by one", renderMs[table].front(),
			    renderMs[table][numBlocks / 2], frameMs[table].front(), frameMs[table][numBlocks / 2]);
		}
	}
	fflush(stdout);

	for (uint i = 0; i < lights.size(); ++i)
		lit.uscene().deletePointLight(lights[i]);
	for (uint local = 0; local < 2; ++local)
	{
		for (uint i = 0; i < instances[local].size(); ++i)
			lit.uscene().deleteInstance(instances[local][i]);
	}
#endif
}

std::string caseName(const ::testing::TestParamInfo<NL3D::UDriver::TDriver> &info)
{
	return driverName(info.param);
}

#ifdef NL_OS_WINDOWS
/** The pictures of the cases by a driver, the lights set up one by one (way 0) and through the light table (way 1);
 *  the diagnostic options of the driver set before its display (IDriver::DiagnosticPerMaterialPrograms: the programs
 *  of each material of the OpenGL 3 driver). False with the reason when the driver cannot draw here. */
bool drawCases(NL3D::UDriver::TDriver driverType, uint32 diagnostics, const std::vector<CCaseDesc> &cases, bool noSunSpecular,
    std::vector<NLMISC::CBitmap> pictures[2], NL3D::IDriver::CProgramStats &stats, std::string &error)
{
	CHiddenRenderWindow window(s_Size, s_Size);
	if (!window.isValid())
	{
		error = window.error();
		return false;
	}
	CLitScene scene;
	if (!scene.init(driverType, window.child(), cases, error, diagnostics))
		return false;
	if (noSunSpecular)
		scene.uscene().setSunSpecular(NLMISC::CRGBA::Black);
	for (uint way = 0; way < 2; ++way)
		pictures[way].resize(cases.size());
	for (uint c = 0; c < cases.size(); ++c)
	{
		scene.setup(cases[c]);
		for (uint way = 0; way < 2; ++way)
			EXPECT_TRUE(scene.draw(way == 1, pictures[way][c])) << cases[c].Name << ": the render traversal did not draw the way it was asked to";
	}
	if (!scene.programStats(stats))
		stats = NL3D::IDriver::CProgramStats();
	return true;
}

/** The cases drawn by the programs that the OpenGL 3 driver generates for each material, a reference of the same
 *  definition as its combined programs, compared with them (both ways, within tolerance()) and, where the combined
 *  programs have a bound with legacy OpenGL (crossDriverTolerance()), with legacy OpenGL */
void checkPerMaterialCases(const std::vector<CCaseDesc> &cases, bool withLegacy, bool noSunSpecular)
{
	std::vector<NLMISC::CBitmap> combined[2], perMaterial[2], legacy[2];
	NL3D::IDriver::CProgramStats combinedStats, perMaterialStats, legacyStats;
	std::string error;
	ASSERT_TRUE(drawCases(NL3D::UDriver::OpenGl3, 0, cases, noSunSpecular, combined, combinedStats, error)) << error;
	ASSERT_TRUE(drawCases(NL3D::UDriver::OpenGl3, NL3D::IDriver::DiagnosticPerMaterialPrograms, cases, noSunSpecular, perMaterial, perMaterialStats, error))
	    << error;
	EXPECT_TRUE(combinedStats.CombinedPrograms);
	EXPECT_EQ(combinedStats.PerMaterialDraws, 0u) << "draws of the combined programs were drawn with programs generated for their material";
	EXPECT_FALSE(perMaterialStats.CombinedPrograms) << "the display did not draw with the programs of each material";
	printf("LTPROGRAMS|OpenGL3 per material|linked %u|separable %u|unlinked %u|per material %u|failed %u\n", perMaterialStats.LinkedDraws,
	    perMaterialStats.SeparableDraws, perMaterialStats.UnlinkedDraws, perMaterialStats.PerMaterialDraws, perMaterialStats.FailedDraws);
	EXPECT_GT(perMaterialStats.PerMaterialDraws, 0u);
	EXPECT_EQ(perMaterialStats.LinkedDraws, 0u);
	EXPECT_EQ(perMaterialStats.UnlinkedDraws, 0u);
	EXPECT_EQ(perMaterialStats.FailedDraws, 0u);
	const bool legacyDrawn = withLegacy && driverBuilt(NL3D::UDriver::OpenGl)
	    && drawCases(NL3D::UDriver::OpenGl, 0, cases, noSunSpecular, legacy, legacyStats, error);
	printf("LTPERMAT|case|way|with combined max diff|pixels|with legacy OpenGL max diff|pixels (- not compared)\n");
	for (uint c = 0; c < cases.size(); ++c)
	{
		SCOPED_TRACE(cases[c].Name);
		for (uint way = 0; way < 2; ++way)
		{
			const bool lightTable = way == 1;
			const char *wayName = lightTable ? "light table" : "one by one";
			savePicture(perMaterial[way][c], std::string("OpenGL3_per_material_") + cases[c].Name + (lightTable ? "_table" : "_one_by_one"));
			const CPictureDiff withCombined = comparePictures(combined[way][c], perMaterial[way][c]);
			CPictureDiff withLegacy;
			if (legacyDrawn)
				withLegacy = comparePictures(legacy[way][c], perMaterial[way][c]);
			if (legacyDrawn)
				printf("LTPERMAT|%s|%s|%u|%u|%u|%u\n", cases[c].Name.c_str(), wayName, withCombined.MaxDiff, withCombined.PixelsDiffering,
				    withLegacy.MaxDiff, withLegacy.PixelsDiffering);
			else
				printf("LTPERMAT|%s|%s|%u|%u|-|-\n", cases[c].Name.c_str(), wayName, withCombined.MaxDiff, withCombined.PixelsDiffering);
			EXPECT_LE(withCombined.MaxDiff, tolerance(NL3D::UDriver::OpenGl3))
			    << wayName << ": " << withCombined.PixelsDiffering << " pixels differ from the combined programs, by up to " << withCombined.MaxDiff;
			if (legacyDrawn)
				EXPECT_LE(withLegacy.MaxDiff, crossDriverTolerance(NL3D::UDriver::OpenGl3, lightTable))
				    << wayName << ": " << withLegacy.PixelsDiffering << " pixels differ from legacy OpenGL, by up to " << withLegacy.MaxDiff;
		}
	}
	fflush(stdout);
}
#endif

// The programs of each material of the OpenGL 3 driver light the models of the cases as its combined programs do
// (they stay a reference of the same definition, IDriver::DiagnosticPerMaterialPrograms)
TEST(CUT3DLightTablePerMaterial, litModels)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	if (!driverBuilt(NL3D::UDriver::OpenGl3))
		GTEST_SKIP() << "this build has no OpenGL 3 driver";
	checkPerMaterialCases(litCases(), false, false);
#endif
}

TEST(CUT3DLightTablePerMaterial, lightmapModels)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	if (!driverBuilt(NL3D::UDriver::OpenGl3))
		GTEST_SKIP() << "this build has no OpenGL 3 driver";
	checkPerMaterialCases(lightmapCases(), false, false);
#endif
}

TEST(CUT3DLightTablePerMaterial, windTreeModels)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	if (!driverBuilt(NL3D::UDriver::OpenGl3))
		GTEST_SKIP() << "this build has no OpenGL 3 driver";
	// (the display of each set of pictures is released before the next is set: the OpenGL 3 driver objects compile
	// the programs of the wind tree one after the other, see s_WindTreeDrawn)
	if (s_WindTreeDrawn && s_WindTreeDriver != NL3D::UDriver::OpenGl3)
		GTEST_SKIP() << "the " << driverName(s_WindTreeDriver) << " driver drew the wind tree in this process; ctest runs the test "
		             << "alone: --gtest_filter=CUT3DLightTablePerMaterial.*";
	s_WindTreeDrawn = true;
	s_WindTreeDriver = NL3D::UDriver::OpenGl3;
	checkPerMaterialCases(windTreeCases(), false, false);
#endif
}

TEST(CUT3DLightTablePerMaterial, ambientLikeLegacyOpenGl)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	if (!driverBuilt(NL3D::UDriver::OpenGl3))
		GTEST_SKIP() << "this build has no OpenGL 3 driver";
	checkPerMaterialCases(ambientCases(), true, true);
#endif
}

INSTANTIATE_TEST_SUITE_P(Drivers, CUT3DLightTable, ::testing::Values(NL3D::UDriver::OpenGl, NL3D::UDriver::OpenGl3, NL3D::UDriver::Direct3d),
    caseName);

} // namespace
