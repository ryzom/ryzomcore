/**
 * \file viewport_core.cpp
 * \brief The NeL side of the viewport: driver, scene, camera, lights and navigation, for a native
 * window owned by someone else (the Qt widget, or a test).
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

#include "viewport/viewport_core.h"
#include "viewport/test_sphere.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/debug.h>
#include <nel/misc/line.h>

#include <nel/3d/driver.h>
#include <nel/3d/driver_user.h>
#include <nel/3d/init_3d.h>
#include <nel/3d/landscape_model.h>
#include <nel/3d/light_contribution.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/point_light_model.h>
#include <nel/3d/scene_user.h>
#include <nel/3d/shape.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/u_camera.h>
#include <nel/3d/u_driver.h>
#include <nel/3d/u_scene.h>
#include <nel/3d/viewport.h>

#include "viewport/zone_view.h"

#include <algorithm>
#include <cmath>
#include <set>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

/// The shape cache of the instances of the viewport: no room, so a shape leaves the bank with its
/// last instance (the viewport holds its own reference for as long as it shows it).
const char *s_ShapeCache = "nl_material_editor";

/// The load balancing group of the instances: a budget no model reaches, with balancing on, so that
/// every model is drawn at its finest level (the first slot of a multi LOD mesh, the full MRM
/// detail) however far the camera is. Coarse meshes would need the build's coarse texture, which the
/// graphics folder does not have.
const char *s_LoadBalancingGroup = "nl_material_editor";
const uint s_LoadBalancingFaces = 0x7fffffff;

/// Vertical field of view; with the framing distance of the navigation (twice the radius) the
/// bounding sphere of what is framed fits the height of the view.
const float s_VerticalFov = (float)(60.0 * NLMISC::Pi / 180.0);

/// The test object: a ball of a metre.
const float s_TestObjectRadius = 0.5f;

NL3D::UDriver::TDriver nelDriver(TViewportDriver driver)
{
	switch (driver)
	{
	case ViewportOpenGl3:
		return NL3D::UDriver::OpenGl3;
	case ViewportDirect3d:
		return NL3D::UDriver::Direct3d;
	default:
		return NL3D::UDriver::OpenGl;
	}
}

} // namespace

CViewportCore::CViewportCore()
    : m_Driver(nullptr)
    , m_Scene(nullptr)
    , m_Window(EmptyWindow)
    , m_DriverType(ViewportOpenGl)
    , m_Width(0)
    , m_Height(0)
    , m_SceneCentre(NLMISC::CVector::Null)
    , m_SceneRadius(1.f)
    , m_ViewPlaced(false)
    , m_NextId(1)
    , m_TestObjectId(0)
    , m_TextureSet(0)
    , m_AnimationTime(0.0)
{
	// the shapes and materials are made before the driver
	NL3D::init3d();
	updateScale();
	updateFrustum();
}

CViewportCore::~CViewportCore()
{
	release();
}

bool CViewportCore::init(TViewportDriver driverType, nlWindow window, uint32 width, uint32 height, std::string &error)
{
	release();
	NL3D::init3d();

	NL3D::UDriver *driver = nullptr;
	try
	{
		driver = NL3D::UDriver::createDriver(0, nelDriver(driverType));
	}
	catch (const NLMISC::Exception &e)
	{
		error = NLMISC::toString("The %s driver cannot be loaded: %s. Choose another driver in View > Driver, or start with --driver.",
		    viewportDriverLabel(driverType), e.what());
		return false;
	}
	if (!driver)
	{
		error = NLMISC::toString("The %s driver cannot be created. Choose another driver in View > Driver, or start with --driver.",
		    viewportDriverLabel(driverType));
		return false;
	}
	// the window belongs to the caller, which shows it: the driver does not
	if (!driver->setDisplay(window, NL3D::UDriver::CMode((uint16)width, (uint16)height, 32, true), false, true))
	{
		error = NLMISC::toString("The %s driver cannot render into the window of the view (its log says why). Choose another driver in "
		                         "View > Driver, or start with --driver.",
		    viewportDriverLabel(driverType));
		driver->release();
		delete driver;
		return false;
	}

	m_Driver = driver;
	m_Window = window;
	m_DriverType = driverType;
	m_Width = width;
	m_Height = height;
	notifyDriverSize();

	m_Scene = m_Driver->createScene(false);
	m_Scene->enableLightingSystem(true);
	// as the game's scenes: the ambient of a model is the sun's (and what its lights merge into it),
	// not the driver's global ambient on top (50 grey by default)
	m_Scene->setAmbientGlobal(NLMISC::CRGBA::Black);
	m_Scene->setViewport(NL3D::CViewport());
	NL3D::CShapeBank *bank = static_cast<NL3D::CSceneUser *>(m_Scene)->getScene().getShapeBank();
	bank->addShapeCache(s_ShapeCache);
	bank->setShapeCacheSize(s_ShapeCache, 0);
	m_Scene->setPolygonBalancingMode(NL3D::UScene::PolygonBalancingOn);
	m_Scene->setGroupLoadMaxPolygon(s_LoadBalancingGroup, s_LoadBalancingFaces);
	// the lines of the grid take their colours, behind what the scene drew
	m_GridMaterial = m_Driver->createMaterial();
	m_GridMaterial.initUnlit();
	m_GridMaterial.setZWrite(false);
	m_GridMaterial.setZFunc(NL3D::UMaterial::lessequal);
	m_GridMaterial.setDoubleSided(true);

	for (std::map<uint32, SInstance>::iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
		createInstance(it->second);
	createLandscape();
	if (!m_ViewPlaced)
		resetView();
	updateFrustum();
	return true;
}

void CViewportCore::release()
{
	if (!m_Driver)
		return;
	for (std::map<uint32, SInstance>::iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
		destroyInstance(it->second);
	destroyLandscape();
	releaseLights();
	if (!m_GridMaterial.empty())
		m_Driver->deleteMaterial(m_GridMaterial);
	m_GridMaterial = NL3D::UMaterial();
	if (m_Scene)
	{
		m_Driver->deleteScene(m_Scene);
		m_Scene = nullptr;
	}
	// the bank went with the scene: the names are made again with the instances
	m_BankNames.clear();
	m_Retired.clear();
	m_Driver->release();
	delete m_Driver;
	m_Driver = nullptr;
	m_Window = EmptyWindow;
}

void CViewportCore::resize(uint32 width, uint32 height)
{
	m_Width = width;
	m_Height = height;
	if (m_Driver)
		notifyDriverSize();
	updateFrustum();
}

void CViewportCore::notifyDriverSize()
{
	if (!m_Driver || m_Width == 0 || m_Height == 0)
		return;
#if defined(NL_OS_WINDOWS)
	// The driver learns the size of a window it did not create from WM_SIZE, which reaches it only
	// through its window procedure; the messages of the host's window are not passed on (the input
	// comes from the host's own events), so the size change is handed over here. The procedure reads
	// the client area of the window itself.
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	typedef void (*TWindowProc)(NL3D::IDriver *, HWND, UINT, WPARAM, LPARAM);
	TWindowProc proc = (TWindowProc)driver->getWindowProc();
	if (proc)
		proc(driver, (HWND)m_Window, WM_SIZE, SIZE_RESTORED, MAKELPARAM(m_Width, m_Height));
#elif defined(NL_OS_UNIX) && !defined(NL_OS_MAC)
	// on X11 the driver gets no events of such a window: its owner gives the size through setMode
	m_Driver->setMode(NL3D::UDriver::CMode((uint16)m_Width, (uint16)m_Height, 32, true));
#endif
}

bool CViewportCore::render(bool swap)
{
	if (!m_Driver || !m_Scene || m_Width == 0 || m_Height == 0)
		return false;
	// the context of this view (a process may hold several drivers)
	m_Driver->activate();
	bool drawn = false;
	if (!m_Driver->isLost())
	{
		updateFrustum();
		NL3D::UCamera camera = m_Scene->getCam();
		camera.setTransformMode(NL3D::UTransformable::DirectMatrix);
		camera.setMatrix(m_Navigation.getViewMatrix());
		camera.setFrustum(m_Frustum);
		applyLights();
		updateLandscapeLighting();
		for (uint group = 0; group < m_LightGroupColors.size(); ++group)
			m_Scene->setLightGroupColor(group, m_LightGroupColors[group]);
		m_Driver->clearBuffers(m_Options.Background);
		m_Scene->animate(m_AnimationTime);
		if (m_Options.Grid)
		{
			// the grid after the opaque part, against its depth, and before the transparent one: a surface that
			// blends and writes no depth is drawn over the grid behind it, as over the rest of the scene
			m_Scene->beginPartRender();
			m_Scene->renderPart(NL3D::UScene::RenderOpaque);
			drawGrid();
			m_Scene->renderPart((NL3D::UScene::TRenderPart)(NL3D::UScene::RenderTransparent | NL3D::UScene::RenderFlare));
			m_Scene->endPartRender();
		}
		else
		{
			m_Scene->render();
		}
		releaseRetiredShapes();
		updateLightingReport();
		drawn = true;
	}
	if (swap)
		m_Driver->swapBuffers();
	return drawn;
}

void CViewportCore::setLightGroupColors(const std::vector<NLMISC::CRGBA> &colours)
{
	m_LightGroupColors = colours;
}

void CViewportCore::gridLayout(float &step, NLMISC::CVector &centre, float &halfExtent, uint &lines) const
{
	// a power of ten that gives 10 to 100 cells across the scene
	const float size = std::max(m_SceneRadius * 2.f, 0.001f);
	step = powf(10.f, floorf(log10f(size / 10.f)));
	// on the steps, under the scene, and beyond it
	centre = NLMISC::CVector(floorf(m_SceneCentre.x / step + 0.5f) * step, floorf(m_SceneCentre.y / step + 0.5f) * step, 0.f);
	halfExtent = ceilf(m_SceneRadius * 1.5f / step) * step;
	lines = (uint)(halfExtent / step + 0.5f) * 2 + 1;
}

void CViewportCore::gridColours(const NLMISC::CRGBA &background, NLMISC::CRGBA &minor, NLMISC::CRGBA &major, NLMISC::CRGBA &axis)
{
	// lighter than a dark background, darker than a light one, by steps a line of one pixel shows with
	const bool dark = (299 * background.R + 587 * background.G + 114 * background.B) < 128 * 1000;
	const auto shifted = [&background, dark](int amount) {
		const int signedAmount = dark ? amount : -amount;
		return NLMISC::CRGBA((uint8)std::clamp((int)background.R + signedAmount, 0, 255), (uint8)std::clamp((int)background.G + signedAmount, 0, 255),
		    (uint8)std::clamp((int)background.B + signedAmount, 0, 255));
	};
	minor = shifted(30);
	major = shifted(62);
	axis = shifted(105);
}

float CViewportCore::gridFade(float distance) const
{
	float step, half;
	NLMISC::CVector centre;
	uint lines;
	gridLayout(step, centre, half, lines);
	const float inner = std::min(m_SceneRadius, half * 0.9f);
	const float t = std::clamp((distance - inner) / std::max(half - inner, 0.0001f), 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

void CViewportCore::buildGrid()
{
	float step, half;
	NLMISC::CVector centre;
	uint lines;
	gridLayout(step, centre, half, lines);
	if (m_GridSegments != 0 && step == m_GridStep && half == m_GridHalf && centre == m_GridCentre && m_SceneRadius == m_GridRadius
	    && m_Options.Background == m_GridBackground)
		return;
	m_GridStep = step;
	m_GridHalf = half;
	m_GridCentre = centre;
	m_GridRadius = m_SceneRadius;
	m_GridBackground = m_Options.Background;
	NLMISC::CRGBA minor, major, axis;
	gridColours(m_Options.Background, minor, major, axis);
	// each line a segment per step, its points faded into the background by their distance from the centre
	const sint first = -(sint)(lines / 2);
	const uint points = lines;
	m_GridVertices.setVertexFormat(NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::PrimaryColorFlag);
	m_GridVertices.setName("CViewportCore::m_GridVertices");
	m_GridVertices.setNumVertices(2 * lines * points);
	// at most 151 lines each way (fewer than 75 steps on each side): 45602 points, 16 bit indices
	m_GridIndices.setFormat(NL3D::CIndexBuffer::Indices16);
	m_GridSegments = 2 * lines * (points - 1);
	m_GridIndices.setNumIndexes(2 * m_GridSegments);
	NL3D::CVertexBufferReadWrite vertices;
	m_GridVertices.lock(vertices);
	NL3D::CIndexBufferReadWrite indices;
	m_GridIndices.lock(indices);
	uint32 vertex = 0, segment = 0;
	for (uint direction = 0; direction < 2; ++direction)
	{
		for (sint i = first; i <= -first; ++i)
		{
			// the line at i steps from the centre, along y (direction 0) or along x (direction 1)
			const float offset = (direction == 0 ? centre.x : centre.y) + (float)i * step;
			const sint64 index = (sint64)floorf(offset / step + 0.5f);
			const NLMISC::CRGBA colour = index == 0 ? axis : (index % 10 == 0 ? major : minor);
			for (sint j = first; j <= -first; ++j)
			{
				const float along = (direction == 0 ? centre.y : centre.x) + (float)j * step;
				const NLMISC::CVector point = direction == 0 ? NLMISC::CVector(offset, along, 0.f) : NLMISC::CVector(along, offset, 0.f);
				const float fade = gridFade((point - centre).norm());
				NLMISC::CRGBA shown;
				shown.blendFromui(colour, m_Options.Background, (uint)(fade * 256.f));
				shown.A = 255;
				vertices.setVertexCoord(vertex, point);
				vertices.setColor(vertex, shown);
				if (j != first)
				{
					indices.setLine(2 * segment, vertex - 1, vertex);
					++segment;
				}
				++vertex;
			}
		}
	}
}

void CViewportCore::drawGrid()
{
	if (m_GridMaterial.empty())
		return;
	buildGrid();
	if (m_GridSegments == 0)
		return;
	NL3D::UCamera camera = m_Scene->getCam();
	m_Driver->setMatrixMode3D(camera);
	m_Driver->setModelMatrix(NLMISC::CMatrix::Identity);
	// one draw for the whole grid (the driver of the scene, with the matrices set above)
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	driver->activeVertexBuffer(m_GridVertices);
	driver->activeIndexBuffer(m_GridIndices);
	driver->renderLines(*m_GridMaterial.getObjectPtr(), 0, m_GridSegments);
}

uint CViewportCore::lightmapsPerMaterial() const
{
	return m_DriverType == ViewportDirect3d ? 4 : 256;
}

void CViewportCore::readBack(NLMISC::CBitmap &bitmap)
{
	bitmap.reset();
	if (m_Driver)
		m_Driver->getBuffer(bitmap);
}

void CViewportCore::setLighting(const SLighting &lighting)
{
	if (lighting == m_Lighting)
		return;
	m_Lighting = lighting;
	// what the engine makes of the new lights is known after the next frame
	m_LightingReport.Valid = false;
}

SLightingSpace CViewportCore::lightingSpace() const
{
	SLightingSpace space;
	space.Camera = m_Navigation.getViewMatrix();
	space.Target = m_Navigation.target();
	space.SceneCentre = m_SceneCentre;
	space.SceneRadius = m_SceneRadius;
	return space;
}

void CViewportCore::applyLights()
{
	realiseLighting(m_Lighting, lightingSpace(), m_LightingFrame);
	const SLightingFrame &frame = m_LightingFrame;

	// the sun: one directional light per scene, driver light 0 of every model
	m_Scene->setSunAmbient(frame.SunAmbient);
	m_Scene->setSunDiffuse(frame.SunDiffuse);
	m_Scene->setSunSpecular(frame.SunSpecular);
	m_Scene->setSunDirection(frame.SunDirection);
	m_Scene->setMaxLightContribution(frame.LightsPerModel);
	NL3D::CScene &scene = static_cast<NL3D::CSceneUser *>(m_Scene)->getScene();
	scene.getLightTrav().LightingManager.setNoAttLightRadius(frame.NoAttenuationRadius);

	// the point light models, made and removed as the lights come and go
	std::set<std::string> wanted;
	for (const SRealisedLight &light : frame.Lights)
	{
		if (!light.isPointLightModel())
			continue;
		wanted.insert(light.Id);
		NL3D::UPointLight &handle = m_PointLights[light.Id];
		if (handle.empty())
		{
			handle = m_Scene->createPointLight();
			handle.setTransformMode(NL3D::UTransformable::DirectMatrix);
		}
		NL3D::CPointLightModel *model = static_cast<NL3D::CPointLightModel *>(handle.getObjectPtr());
		NL3D::CPointLight &point = model->PointLight;
		switch (light.Role)
		{
		case RoleSpot:
			point.setType(NL3D::CPointLight::SpotLight);
			point.setupSpotAngle(light.SpotAngleBegin, light.SpotAngleEnd);
			break;
		case RoleAmbientPoint:
			point.setType(NL3D::CPointLight::AmbientLight);
			break;
		default:
			point.setType(NL3D::CPointLight::PointLight);
			break;
		}
		NLMISC::CRGBA ambient = light.Ambient;
		ambient.A = 255;
		point.setAmbient(ambient);
		point.setDiffuse(light.Diffuse);
		point.setSpecular(light.Specular);
		point.setupAttenuation(light.AttenuationBegin, light.AttenuationEnd);
		// the one light that reaches lightmapped surfaces (a LightMap material takes no other)
		handle.setInfluenceLightMap(light.InfluencesLightmaps);
		// the spot shines along the J axis of the model
		NLMISC::CVector j = light.Direction.normed();
		NLMISC::CVector i = j ^ NLMISC::CVector::K;
		if (i.norm() < 1e-4f)
			i = j ^ NLMISC::CVector::J;
		i.normalize();
		const NLMISC::CVector k = (i ^ j).normed();
		NLMISC::CMatrix matrix;
		matrix.identity();
		matrix.setRot(i, j, k, true);
		matrix.setPos(light.Position);
		handle.setMatrix(matrix);
	}
	for (std::map<std::string, NL3D::UPointLight>::iterator it = m_PointLights.begin(); it != m_PointLights.end();)
	{
		if (wanted.count(it->first) == 0)
		{
			m_Scene->deletePointLight(it->second);
			it = m_PointLights.erase(it);
		}
		else
		{
			++it;
		}
	}
}

void CViewportCore::releaseLights()
{
	if (m_Scene)
	{
		for (std::map<std::string, NL3D::UPointLight>::iterator it = m_PointLights.begin(); it != m_PointLights.end(); ++it)
			m_Scene->deletePointLight(it->second);
	}
	m_PointLights.clear();
	m_LightingReport = SLightingReport();
}

void CViewportCore::updateLightingReport()
{
	SLightingReport report;
	report.Valid = true;
	report.LightsPerModel = m_LightingFrame.LightsPerModel;
	report.Reached.assign(m_LightingFrame.Lights.size(), 0);
	report.InReach.assign(m_LightingFrame.Lights.size(), 0);
	std::map<const NL3D::CPointLight *, size_t> indexOf;
	for (size_t i = 0; i < m_LightingFrame.Lights.size(); ++i)
	{
		std::map<std::string, NL3D::UPointLight>::const_iterator found = m_PointLights.find(m_LightingFrame.Lights[i].Id);
		if (found != m_PointLights.end() && m_LightingFrame.Lights[i].isPointLightModel())
			indexOf[&static_cast<NL3D::CPointLightModel *>(found->second.getObjectPtr())->PointLight] = i;
	}
	for (std::map<uint32, SInstance>::const_iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
	{
		const NL3D::CTransform *model = it->second.Instance.empty() ? nullptr : it->second.Instance.getObjectPtr();
		// the models the lighting computed this frame: those drawn that take dynamic light
		if (!model || !model->isLightable() || !model->isClipVisible())
			continue;
		++report.Models;
		// the lights whose sphere holds the model's hot spot (CLightingManager::getDynamicPointLightList)
		// with an influence above zero there (its distance and spot attenuation, as the manager weighs
		// them): those the manager gives the model, or merges into its ambient when they are too many
		NLMISC::CVector hotSpot;
		float hotSpotRadius = 0.f;
		model->getLightHotSpotInWorld(hotSpot, hotSpotRadius);
		for (std::map<const NL3D::CPointLight *, size_t>::const_iterator light = indexOf.begin(); light != indexOf.end(); ++light)
		{
			const NL3D::CPointLight &point = *light->first;
			const float reach = point.getAttenuationEnd() > 0.f ? point.getAttenuationEnd() : m_LightingFrame.NoAttenuationRadius;
			const float distance = (point.getPosition() - hotSpot).norm();
			if (distance <= reach && point.computeLinearAttenuation(hotSpot, distance, hotSpotRadius) > 0.f)
				++report.InReach[light->second];
		}
		const NL3D::CLightContribution &contribution = model->getLightContribution();
		for (uint k = 0; k < NL3D_MAX_LIGHT_CONTRIBUTION && contribution.PointLight[k]; ++k)
		{
			std::map<const NL3D::CPointLight *, size_t>::const_iterator found = indexOf.find(contribution.PointLight[k]);
			if (found != indexOf.end() && contribution.Factor[k] > 0)
				++report.Reached[found->second];
		}
		if (contribution.UseMergedPointLight)
			++report.ModelsMerging;
	}
	// the sun and the ambient lights reach every model that takes light
	for (size_t i = 0; i < m_LightingFrame.Lights.size(); ++i)
	{
		const TLightRole role = m_LightingFrame.Lights[i].Role;
		if (role == RoleSun || role == RoleAmbient)
		{
			report.Reached[i] = report.Models;
			report.InReach[i] = report.Models;
		}
	}
	m_LightingReport = report;
}

void CViewportCore::updateFrustum()
{
	const float aspect = (m_Width != 0 && m_Height != 0) ? (float)m_Width / (float)m_Height : 4.f / 3.f;
	// CFrustum takes the horizontal angle
	const float horizontalFov = 2.f * atanf(tanf(s_VerticalFov * 0.5f) * aspect);
	// near and far around what can be seen of the scene from where the camera is
	const float distance = (m_Navigation.getViewMatrix().getPos() - m_SceneCentre).norm();
	const float nearest = distance - m_SceneRadius;
	float nearPlane = nearest > 0.f ? nearest * 0.5f : 0.f;
	nearPlane = std::max(nearPlane, m_Navigation.targetDistance() * 0.01f);
	nearPlane = std::max(nearPlane, m_SceneRadius * 0.0005f);
	nearPlane = std::max(nearPlane, 0.0001f);
	float farPlane = std::max((distance + m_SceneRadius) * 2.f, nearPlane * 100.f);
	if (m_Options.Grid)
	{
		// the far corners of the grid, which lies in the plane z = 0 wherever the scene stands
		float step, half;
		NLMISC::CVector centre;
		uint lines;
		gridLayout(step, centre, half, lines);
		const NLMISC::CVector eye = m_Navigation.getViewMatrix().getPos();
		for (int corner = 0; corner < 4; ++corner)
		{
			const NLMISC::CVector point(centre.x + ((corner & 1) ? half : -half), centre.y + ((corner & 2) ? half : -half), 0.f);
			farPlane = std::max(farPlane, (point - eye).norm() * 1.05f);
		}
	}
	m_Frustum.initPerspective(horizontalFov, aspect, nearPlane, farPlane);
	m_Navigation.setFrustrum(m_Frustum);
}

void CViewportCore::updateScale()
{
	NLMISC::CAABBox box;
	if (sceneBounds(box))
	{
		m_SceneCentre = box.getCenter();
		m_SceneRadius = std::max(box.getRadius(), 0.001f);
	}
	else
	{
		m_SceneCentre = NLMISC::CVector::Null;
		m_SceneRadius = 1.f;
	}
	// close-ups of a hundredth of the scene, whatever its size
	m_Navigation.setMinFrameRadius(m_SceneRadius * 0.01f);
	m_Navigation.setMinTargetDistance(m_SceneRadius * 0.01f);
}

void CViewportCore::resetView()
{
	NLMISC::CAABBox box;
	if (!sceneBounds(box))
	{
		box.setCenter(NLMISC::CVector::Null);
		box.setHalfSize(NLMISC::CVector(0.5f, 0.5f, 0.5f));
	}
	const NLMISC::CVector centre = box.getCenter();
	// the bounding sphere fits the narrower of the two angles of view (a view taller than wide is
	// narrower across), with a little room around it
	const float aspect = (m_Width != 0 && m_Height != 0) ? (float)m_Width / (float)m_Height : 4.f / 3.f;
	const float halfVertical = s_VerticalFov * 0.5f;
	const float halfAngle = std::min(halfVertical, atanf(tanf(halfVertical) * aspect));
	const float distance = std::max(box.getRadius(), 0.001f) / sinf(halfAngle) * 1.05f;
	// the Zone Painter's three-quarter view
	const NLMISC::CVector direction = NLMISC::CVector(-0.55f, -0.65f, 0.55f).normed();
	const NLMISC::CVector position = centre + direction * distance;
	const NLMISC::CVector j = (centre - position).normed();
	const NLMISC::CVector i = (j ^ NLMISC::CVector::K).normed();
	const NLMISC::CVector k = i ^ j;
	NLMISC::CMatrix camera;
	camera.identity();
	camera.setRot(i, j, k, true);
	camera.setPos(position);
	m_Navigation.setMatrix(camera);
	m_Navigation.setTarget(centre);
	m_ViewPlaced = true;
	updateFrustum();
}

void CViewportCore::frameAll()
{
	NLMISC::CAABBox box;
	if (sceneBounds(box))
		frameBox(box);
}

void CViewportCore::frameBox(const NLMISC::CAABBox &box)
{
	m_Navigation.frameBox(box);
	m_ViewPlaced = true;
	updateFrustum();
}

bool CViewportCore::sceneBounds(NLMISC::CAABBox &box) const
{
	return instanceBounds(instanceIds(), box);
}

bool CViewportCore::instanceBounds(const std::vector<uint32> &ids, NLMISC::CAABBox &box) const
{
	bool any = false;
	for (uint32 id : ids)
	{
		std::map<uint32, SInstance>::const_iterator it = m_Instances.find(id);
		if (it == m_Instances.end())
			continue;
		NLMISC::CAABBox local;
		// a multi LOD mesh is drawn at its first level (see s_LoadBalancingGroup): its box, not the
		// one of every level
		NL3D::CMeshMultiLod *multiLod = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)it->second.Shape);
		bool coarse = false;
		NL3D::IMeshGeom *first = multiLod && multiLod->getNumSlotMesh() > 0 ? multiLod->getSlotMesh(0, coarse) : nullptr;
		if (first)
			local = first->getBoundingBox().getAABBox();
		else
			it->second.Shape->getAABBox(local);
		const NLMISC::CAABBox world = NLMISC::CAABBox::transformAABBox(it->second.Matrix, local);
		if (!any)
		{
			box = world;
			any = true;
		}
		else
		{
			box = NLMISC::CAABBox::computeAABBoxUnion(box, world);
		}
	}
	return any;
}

bool CViewportCore::createInstance(SInstance &entry)
{
	if (!m_Scene)
		return false;
	NL3D::CShapeBank *bank = static_cast<NL3D::CSceneUser *>(m_Scene)->getScene().getShapeBank();
	entry.BankName = bankName(entry.Shape);
	if (bank->getPresentState(entry.BankName) != NL3D::CShapeBank::Present)
	{
		bank->linkShapeToShapeCache(entry.BankName, s_ShapeCache);
		bank->add(entry.BankName, entry.Shape);
	}
	m_Retired.erase(std::remove(m_Retired.begin(), m_Retired.end(), entry.BankName), m_Retired.end());
	entry.Instance = m_Scene->createInstance(entry.BankName);
	if (entry.Instance.empty())
	{
		nlwarning("Material editor: the scene made no instance of the shape '%s'", entry.BankName.c_str());
		return false;
	}
	entry.Instance.setTransformMode(NL3D::UTransformable::DirectMatrix);
	entry.Instance.setMatrix(entry.Matrix);
	// The view shows the whole scene: the scene would skip a model farther from the camera than the LOD
	// distance of its shape (1000 m by default, the last level of a multi LOD mesh), which the framing of a
	// large scene is
	entry.Instance.setDistMax(-1.f);
	if (entry.Hidden)
		entry.Instance.hide();
	entry.Instance.selectTextureSet(m_TextureSet);
	entry.Instance.setLoadBalancingGroup(s_LoadBalancingGroup);
	if (dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)entry.Shape))
	{
		// A multi LOD mesh puts its instance in the opaque and the transparent pass after the flags of
		// the slot it draws. The headless shape build leaves both flags off (the reference exporter
		// set them from the materials), which would draw it in neither pass: the view draws it in
		// both, and the mesh draws each material in its own pass.
		entry.Instance.setBypassLODOpacityFlag(true);
		entry.Instance.setOpacity(true);
		entry.Instance.setTransparency(true);
	}
	return true;
}

void CViewportCore::destroyInstance(SInstance &entry)
{
	if (m_Scene && !entry.Instance.empty())
		m_Scene->deleteInstance(entry.Instance);
	entry.Instance = NL3D::UInstance();
	// the bank keeps the shape until no instance shows it and the bank holds its last reference
	bool shown = false;
	for (std::map<uint32, SInstance>::const_iterator it = m_Instances.begin(); it != m_Instances.end() && !shown; ++it)
		shown = &it->second != &entry && it->second.Shape == entry.Shape && !it->second.Instance.empty();
	if (!shown && std::find(m_Retired.begin(), m_Retired.end(), entry.BankName) == m_Retired.end())
		m_Retired.push_back(entry.BankName);
}

std::string CViewportCore::bankName(NL3D::IShape *shape)
{
	std::map<NL3D::IShape *, std::string>::const_iterator found = m_BankNames.find(shape);
	if (found != m_BankNames.end())
		return found->second;
	const std::string name = NLMISC::toString("nl_material_editor_shape_%u", m_NextBankName++);
	m_BankNames[shape] = name;
	return name;
}

void CViewportCore::releaseRetiredShapes()
{
	if (!m_Scene || m_Retired.empty())
		return;
	NL3D::CShapeBank *bank = static_cast<NL3D::CSceneUser *>(m_Scene)->getScene().getShapeBank();
	std::vector<std::string> kept;
	for (const std::string &name : m_Retired)
	{
		NL3D::IShape *shape = bank->getShape(name);
		bool used = false;
		for (std::map<uint32, SInstance>::const_iterator it = m_Instances.begin(); it != m_Instances.end() && !used; ++it)
			used = it->second.BankName == name && !it->second.Instance.empty();
		if (used)
			continue;
		if (!shape)
		{
			for (std::map<NL3D::IShape *, std::string>::iterator it = m_BankNames.begin(); it != m_BankNames.end(); ++it)
			{
				if (it->second == name)
				{
					m_BankNames.erase(it);
					break;
				}
			}
			continue;
		}
		if (shape->getRefCount() == 1)
		{
			// the bank's reference is the last: it caches the shape in the view's cache of no room, which
			// frees it
			m_BankNames.erase(shape);
			bank->release(shape);
			continue;
		}
		kept.push_back(name);
	}
	m_Retired.swap(kept);
}

void CViewportCore::setLandscapeBank(const NL3D::CTileBank *bank)
{
	destroyLandscape();
	m_LandscapeZones.clear();
	m_LandscapeBank.reset(bank ? new NL3D::CTileBank(*bank) : nullptr);
	createLandscape();
}

void CViewportCore::createLandscape()
{
	if (!m_Scene || !m_LandscapeBank || m_LandscapeModel)
		return;
	m_LandscapeLit = false;
	NL3D::CScene &scene = static_cast<NL3D::CSceneUser *>(m_Scene)->getScene();
	m_LandscapeModel = static_cast<NL3D::CLandscapeModel *>(scene.createModel(NL3D::LandscapeModelId));
	NL3D::CLandscape &land = m_LandscapeModel->Landscape;
	// every tile near, with its own textures (the far tiles would need the far bank, a build output)
	land.setTileNear(100000.f);
	land.TileBank = *m_LandscapeBank;
	land.initTileBanks();
	m_LandscapeModel->enableAdditive(true);
	if (!m_LandscapeVisible)
		m_LandscapeModel->hide();
	for (std::map<uint16, SLandscapeZone>::const_iterator it = m_LandscapeZones.begin(); it != m_LandscapeZones.end(); ++it)
		if (it->second.Visible)
			addLandscapeZone(it->first);
}

void CViewportCore::destroyLandscape()
{
	if (!m_LandscapeModel)
		return;
	if (m_Scene)
		static_cast<NL3D::CSceneUser *>(m_Scene)->getScene().deleteModel(m_LandscapeModel);
	m_LandscapeModel = nullptr;
}

void CViewportCore::addLandscapeZone(uint16 id)
{
	std::map<uint16, SLandscapeZone>::const_iterator it = m_LandscapeZones.find(id);
	if (!m_LandscapeModel || it == m_LandscapeZones.end())
		return;
	NL3D::CZone zone;
	buildViewZone(it->second.Patches, it->second.ExportId, id, zone);
	if (!m_LandscapeModel->Landscape.addZone(zone))
		nlwarning("Material editor: the landscape refused zone %u", (uint)id);
}

void CViewportCore::setLandscapeZone(uint16 id, const std::vector<NL3D::CPatchInfo> &patches, sint32 exportId)
{
	if (!m_LandscapeBank)
		return;
	// a zone the view hides stays hidden with its new patches
	std::map<uint16, SLandscapeZone>::const_iterator old = m_LandscapeZones.find(id);
	const bool visible = old == m_LandscapeZones.end() || old->second.Visible;
	removeLandscapeZone(id);
	SLandscapeZone &zone = m_LandscapeZones[id];
	zone.Patches = patches;
	zone.ExportId = exportId;
	zone.Visible = visible;
	if (visible)
		addLandscapeZone(id);
}

const std::vector<NL3D::CPatchInfo> *CViewportCore::landscapeZonePatches(uint16 id) const
{
	std::map<uint16, SLandscapeZone>::const_iterator it = m_LandscapeZones.find(id);
	return it != m_LandscapeZones.end() ? &it->second.Patches : nullptr;
}

void CViewportCore::removeLandscapeZone(uint16 id)
{
	std::map<uint16, SLandscapeZone>::iterator it = m_LandscapeZones.find(id);
	if (it == m_LandscapeZones.end())
		return;
	if (m_LandscapeModel && it->second.Visible)
		m_LandscapeModel->Landscape.removeZone(id);
	m_LandscapeZones.erase(it);
}

void CViewportCore::setLandscapeZoneVisible(uint16 id, bool visible)
{
	std::map<uint16, SLandscapeZone>::iterator it = m_LandscapeZones.find(id);
	if (it == m_LandscapeZones.end() || it->second.Visible == visible)
		return;
	it->second.Visible = visible;
	if (!m_LandscapeModel)
		return;
	if (visible)
		addLandscapeZone(id);
	else
		m_LandscapeModel->Landscape.removeZone(id);
}

void CViewportCore::setLandscapeVisible(bool visible)
{
	m_LandscapeVisible = visible;
	if (!m_LandscapeModel)
		return;
	if (visible)
		m_LandscapeModel->show();
	else
		m_LandscapeModel->hide();
}

NL3D::CLandscape *CViewportCore::landscape() const
{
	return m_LandscapeModel ? &m_LandscapeModel->Landscape : nullptr;
}

void CViewportCore::setLandscapeStaticLighting(bool lumels)
{
	m_LandscapeStaticLighting = lumels;
}

void CViewportCore::updateLandscapeLighting()
{
	if (!m_LandscapeModel)
	{
		m_LandscapeLit = false;
		return;
	}
	const SLightingFrame &frame = m_LightingFrame;
	// the landscape's lighting is its tiles' lightmaps, computed again in whole: it takes the sun that stands in the
	// world, never a light that turns with the camera (an orbit would light the whole landscape again every frame),
	// and with the lumels of the zone lighter the direction plays no part
	const NLMISC::CVector direction = worldSunDirection(m_Lighting, frame);
	const bool sameDirection = m_LandscapeStaticLighting || (direction - m_LandscapeLitDirection).norm() < 1e-4f;
	if (m_LandscapeLit && m_LandscapeLitStatic == m_LandscapeStaticLighting && sameDirection && m_LandscapeLitDiffuse == frame.SunDiffuse
	    && m_LandscapeLitAmbient == frame.SunAmbient)
		return;
	NL3D::CLandscape &land = m_LandscapeModel->Landscape;
	// the lumels through the static light, as the game lights its landscape with the colours of its sun
	land.setupStaticLight(frame.SunDiffuse, frame.SunAmbient, 1.f);
	land.enableAutomaticLighting(!m_LandscapeStaticLighting);
	land.setupAutomaticLightDir(direction);
	land.updateLightingAll();
	m_LandscapeLit = true;
	m_LandscapeLitStatic = m_LandscapeStaticLighting;
	m_LandscapeLitDirection = direction;
	m_LandscapeLitDiffuse = frame.SunDiffuse;
	m_LandscapeLitAmbient = frame.SunAmbient;
	++m_LandscapeRelights;
}

void CViewportCore::clear()
{
	setLandscapeBank(nullptr);
	for (std::map<uint32, SInstance>::iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
		destroyInstance(it->second);
	m_Instances.clear();
	releaseRetiredShapes();
	m_TestObjectId = 0;
	updateScale();
}

uint32 CViewportCore::addInstance(NL3D::IShape *shape, const NLMISC::CMatrix &matrix)
{
	nlassert(shape);
	const uint32 id = m_NextId++;
	SInstance &entry = m_Instances[id];
	entry.Shape = shape;
	entry.Matrix = matrix;
	createInstance(entry);
	updateScale();
	return id;
}

bool CViewportCore::removeInstance(uint32 id)
{
	std::map<uint32, SInstance>::iterator it = m_Instances.find(id);
	if (it == m_Instances.end())
		return false;
	destroyInstance(it->second);
	m_Instances.erase(it);
	releaseRetiredShapes();
	if (id == m_TestObjectId)
		m_TestObjectId = 0;
	updateScale();
	return true;
}

NL3D::UInstance CViewportCore::instance(uint32 id) const
{
	std::map<uint32, SInstance>::const_iterator it = m_Instances.find(id);
	if (it == m_Instances.end())
		return NL3D::UInstance();
	return it->second.Instance;
}

void CViewportCore::setInstanceVisible(uint32 id, bool visible)
{
	std::map<uint32, SInstance>::iterator it = m_Instances.find(id);
	if (it == m_Instances.end())
		return;
	it->second.Hidden = !visible;
	if (it->second.Instance.empty())
		return;
	if (visible)
		it->second.Instance.show();
	else
		it->second.Instance.hide();
}

NL3D::IShape *CViewportCore::shape(uint32 id) const
{
	std::map<uint32, SInstance>::const_iterator it = m_Instances.find(id);
	if (it == m_Instances.end())
		return nullptr;
	return it->second.Shape;
}

std::vector<uint32> CViewportCore::instanceIds() const
{
	std::vector<uint32> ids;
	for (std::map<uint32, SInstance>::const_iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
		ids.push_back(it->first);
	return ids;
}

void CViewportCore::setTestObjectVisible(bool visible)
{
	if (visible == testObjectVisible())
		return;
	if (visible)
	{
		NLMISC::CMatrix matrix;
		matrix.identity();
		m_TestObjectId = addInstance(buildSphereMesh(s_TestObjectRadius, 48, 24, testObjectMaterial()), matrix);
	}
	else
	{
		removeInstance(m_TestObjectId);
	}
}

void CViewportCore::selectTextureSet(uint index)
{
	m_TextureSet = index;
	for (std::map<uint32, SInstance>::iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
	{
		if (!it->second.Instance.empty())
			it->second.Instance.selectTextureSet(index);
	}
}
