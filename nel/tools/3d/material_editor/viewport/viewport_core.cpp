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
#include "viewport/display_modes.h"
#include "viewport/test_sphere.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/debug.h>
#include <nel/misc/file.h>
#include <nel/misc/line.h>

#include <nel/3d/driver.h>
#include <nel/3d/driver_user.h>
#include <nel/3d/dru.h>
#include <nel/3d/init_3d.h>
#include <nel/3d/landscape_def.h>
#include <nel/3d/landscape_model.h>
#include <nel/3d/tessellation.h>
#include <nel/3d/light_contribution.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base_instance.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/mesh_multi_lod_instance.h>
#include <nel/3d/point_light_model.h>
#include <nel/3d/render_target_manager.h>
#include <nel/3d/scene_user.h>
#include <nel/3d/scissor.h>
#include <nel/3d/shape.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/texture_mem.h>
#include <nel/3d/texture_user.h>
#include <nel/3d/u_camera.h>
#include <nel/3d/u_driver.h>
#include <nel/3d/u_scene.h>
#include <nel/3d/viewport.h>

#include "viewport/zone_view.h"

#include <algorithm>
#include <cmath>
#include <cstring>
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
/// every model is drawn at its finest level (the full MRM detail) however far the camera is. A multi
/// LOD mesh is told to draw its first slot (createInstance): its level does not follow the budget.
/// Coarse meshes would need the build's coarse texture, which the graphics folder does not have.
const char *s_LoadBalancingGroup = "nl_material_editor";
const uint s_LoadBalancingFaces = 0x7fffffff;

/// Vertical field of view; with the framing distance of the navigation (twice the radius) the
/// bounding sphere of what is framed fits the height of the view.
const float s_VerticalFov = (float)(60.0 * NLMISC::Pi / 180.0);

/// The test object: a ball of a metre.
const float s_TestObjectRadius = 0.5f;

/// How much nearer the wireframe over the surfaces is drawn, as a part of each point's distance to the eye. The edges are
/// drawn with the view's frustum made larger by that part: a perspective projection is the same for a scene scaled about
/// the eye, so every point of an edge stays on its pixel and takes the depth of the point that much nearer on its line of
/// sight. The offset follows the distance (5 mm at a metre, 5 cm at ten), where a step of window depth would grow with its
/// square: close up a surface hides the edges of what is behind it as well as from afar. Over a pixel, a polygon seen at
/// an angle a to the line of sight goes deeper by about (the angle of a pixel) / tan(a) of the distance, the same at any
/// distance: the edges of a triangle win over it down to about 10 degrees in a view 600 pixels high (the drivers offer no
/// offset that follows the slope of a polygon).
const float s_WireDepthScale = 0.005f;

/// The thickness of the selection outline, in pixels at a display scale of 100 %.
const float s_OutlinePixels = 2.f;

/// The flat material of a line of the wireframe for one material of an instance: its colour from a texel, which no vertex
/// colour and no light changes; drawn in the pass of the material it stands for (its blend flag), from both sides or from
/// the material's own.
NL3D::CMaterial wireMaterial(NL3D::ITexture *texel, const NL3D::CMaterial &own, bool bothSides)
{
	NL3D::CMaterial material;
	material.initUnlit();
	material.setColor(NLMISC::CRGBA::White);
	material.setTexture(0, texel);
	material.texEnvOpRGB(0, NL3D::CMaterial::Replace);
	material.texEnvArg0RGB(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcColor);
	material.texEnvOpAlpha(0, NL3D::CMaterial::Replace);
	material.texEnvArg0Alpha(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcAlpha);
	material.setDoubleSided(bothSides || own.getDoubleSided());
	material.setBlend(own.getBlend());
	material.setSrcBlend(NL3D::CMaterial::one);
	material.setDstBlend(NL3D::CMaterial::zero);
	material.setAlphaTest(false);
	material.setZWrite(true);
	material.setZFunc(NL3D::CMaterial::lessequal);
	return material;
}

/// The offsets of the outline's ring, in pixels for a thickness of 1: sixteen around its edge and eight half way, so that a
/// part thinner than the thickness is still ringed all around. Three to a pass (the mask at the pixel takes the fourth stage).
void outlineOffsets(std::vector<NLMISC::CVector2f> &offsets)
{
	offsets.clear();
	for (int i = 0; i < 16; ++i)
	{
		const float angle = (float)i * (float)NLMISC::Pi / 8.f;
		offsets.push_back(NLMISC::CVector2f(cosf(angle), sinf(angle)));
	}
	for (int i = 0; i < 8; ++i)
	{
		const float angle = ((float)i + 0.5f) * (float)NLMISC::Pi / 4.f;
		offsets.push_back(NLMISC::CVector2f(0.5f * cosf(angle), 0.5f * sinf(angle)));
	}
}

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
    , m_LastFrameTicks(NLMISC::CTime::getPerformanceTime())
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
	// the diagnostic options, before the display is set; one the driver does not have is left out, and said
	if (m_DriverDiagnostics)
	{
		const uint32 taken = static_cast<NL3D::CDriverUser *>(driver)->getDriver()->setDiagnostics(m_DriverDiagnostics) & m_DriverDiagnostics;
		if (taken != m_DriverDiagnostics)
			nlwarning("Material editor: the %s driver does not have the diagnostic options 0x%x of the 0x%x it was given (NL3D::IDriver::TDiagnostic): it runs "
			          "without them. The options about the programs of a driver are the OpenGL 3 driver's: start with --driver opengl3",
			    viewportDriverLabel(driverType), m_DriverDiagnostics & ~taken, m_DriverDiagnostics);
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
	m_Scene->setPolygonBalancingMode(m_LodByDistance ? NL3D::UScene::PolygonBalancingOff : NL3D::UScene::PolygonBalancingOn);
	m_Scene->setGroupLoadMaxPolygon(s_LoadBalancingGroup, s_LoadBalancingFaces);
	// the lines of the grid take their colours, behind what the scene drew
	m_GridMaterial = m_Driver->createMaterial();
	m_GridMaterial.initUnlit();
	m_GridMaterial.setZWrite(false);
	m_GridMaterial.setZFunc(NL3D::UMaterial::lessequal);
	m_GridMaterial.setDoubleSided(true);
	// the selection outline (drawOutline): the mask made from the stencil, white and opaque
	m_MaskMaterial = NL3D::CMaterial();
	m_MaskMaterial.initUnlit();
	m_MaskMaterial.setColor(NLMISC::CRGBA(255, 255, 255, 255));
	m_MaskMaterial.setBlend(false);
	m_MaskMaterial.setZWrite(false);
	m_MaskMaterial.setZFunc(NL3D::CMaterial::always);
	m_MaskMaterial.setDoubleSided(true);
	// and the ring: the outline's colour where the mask is set at one of three offsets (stages 0 to 2, added) and not at the
	// pixel itself (stage 3), kept where that is above a half
	m_RingMaterial = NL3D::CMaterial();
	m_RingMaterial.initUnlit();
	m_RingMaterial.setColor(outlineColour());
	for (uint8 stage = 0; stage < 4; ++stage)
	{
		m_RingMaterial.texEnvOpRGB(stage, NL3D::CMaterial::Replace);
		m_RingMaterial.texEnvArg0RGB(stage, stage == 0 ? NL3D::CMaterial::Diffuse : NL3D::CMaterial::Previous, NL3D::CMaterial::SrcColor);
	}
	m_RingMaterial.texEnvOpAlpha(0, NL3D::CMaterial::Replace);
	m_RingMaterial.texEnvArg0Alpha(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcAlpha);
	for (uint8 stage = 1; stage < 3; ++stage)
	{
		m_RingMaterial.texEnvOpAlpha(stage, NL3D::CMaterial::Add);
		m_RingMaterial.texEnvArg0Alpha(stage, NL3D::CMaterial::Previous, NL3D::CMaterial::SrcAlpha);
		m_RingMaterial.texEnvArg1Alpha(stage, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcAlpha);
	}
	m_RingMaterial.texEnvOpAlpha(3, NL3D::CMaterial::Modulate);
	m_RingMaterial.texEnvArg0Alpha(3, NL3D::CMaterial::Previous, NL3D::CMaterial::SrcAlpha);
	m_RingMaterial.texEnvArg1Alpha(3, NL3D::CMaterial::Texture, NL3D::CMaterial::InvSrcAlpha);
	m_RingMaterial.setAlphaTest(true);
	m_RingMaterial.setAlphaTestThreshold(0.5f);
	m_RingMaterial.setBlend(false);
	m_RingMaterial.setZWrite(false);
	m_RingMaterial.setZFunc(NL3D::CMaterial::always);
	m_RingMaterial.setDoubleSided(true);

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
	{
		destroyInstance(it->second);
		it->second.Wire.clear();
		it->second.WireTexture = nullptr;
		it->second.Coverage.clear();
		it->second.CoverageKeys.clear();
	}
	// the materials of the display passes refer to textures of this driver's (the outline's render target)
	m_MaskMaterial = NL3D::CMaterial();
	m_RingMaterial = NL3D::CMaterial();
	m_LandscapeLineMaterial = NL3D::CMaterial();
	m_WireTexture = nullptr;
	// the overlays' textures are made again from their pictures with the next driver
	for (SOverlay &overlay : m_Overlays)
	{
		overlay.Material = NL3D::CMaterial();
		overlay.Texture = nullptr;
	}
	// so are the texture and the materials of the helpers
	m_Helpers.release();
	destroyLandscape();
	// the stand-ins of the tile textures are this driver's
	m_TileStandIns.clear();
	m_TileStandInFiles.clear();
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

bool CViewportCore::render(bool swap, bool overlay)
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
		applyLandscapeTextures();
		updateLandscapeLighting();
		for (uint group = 0; group < m_LightGroupColors.size(); ++group)
			m_Scene->setLightGroupColor(group, m_LightGroupColors[group]);
		m_Driver->clearBuffers(m_Options.Background);
		// the real time since the frame before, at most MaxFrameSeconds; the kinds of animation left out stand still
		const NLMISC::TTicks now = NLMISC::CTime::getPerformanceTime();
		m_SceneTime += std::min(NLMISC::CTime::ticksToSecond(now - m_LastFrameTicks), MaxFrameSeconds);
		m_LastFrameTicks = now;
		m_Scene->animate(m_SceneTime, m_AnimateFlags);
		// the surfaces, or the edges alone; what the engine lit is that of this drawing, in which every node shown takes part
		if (m_Options.Surface == SurfaceWire)
		{
			drawWireframe(false);
		}
		else
		{
			renderScene(m_Options.Grid);
			updateLightingReport();
			if (m_Options.Surface == SurfaceShadedWire)
				drawWireframe(true);
		}
		if (m_Options.Surface == SurfaceWire)
			updateLightingReport();
		// the helpers of the lights and of the PACS primitives: after the scene, against its depth
		drawHelpers();
		// over everything, last: its mask's drawing may take the depth of the frame (Direct3D shares it with the target)
		m_OutlinedDrawn = m_Options.Outline ? drawOutline() : 0;
		// over the outline too: they are no part of the scene
		if (overlay)
			drawOverlays();
		releaseRetiredShapes();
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

void CViewportCore::renderScene(bool grid)
{
	if (grid)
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
}

NLMISC::CRGBA CViewportCore::outlineColour()
{
	// the colour of the flash of the selection, and of the selected zone's outline in the Zone Painter
	return NLMISC::CRGBA(255, 170, 40);
}

float CViewportCore::outlineThickness() const
{
	return std::max(1.f, floorf(s_OutlinePixels * m_DisplayScale + 0.5f));
}

NLMISC::CRGBA CViewportCore::wireColour(const NLMISC::CRGBA &background, bool overSurfaces)
{
	if (overSurfaces)
		return NLMISC::CRGBA(16, 18, 22);
	// alone on the background: lighter than a dark one, darker than a light one
	const bool dark = (299 * background.R + 587 * background.G + 114 * background.B) < 128 * 1000;
	return dark ? NLMISC::CRGBA(210, 216, 226) : NLMISC::CRGBA(34, 38, 46);
}

void CViewportCore::updateWireMaterials(SInstance &entry, const std::vector<NL3D::CMaterial> &own, bool bothSides)
{
	bool same = entry.Wire.size() == own.size() && entry.WireTexture == (NL3D::ITexture *)m_WireTexture;
	for (size_t i = 0; same && i < own.size(); ++i)
		same = entry.Wire[i].getBlend() == own[i].getBlend() && entry.Wire[i].getDoubleSided() == (bothSides || own[i].getDoubleSided());
	if (!same)
	{
		entry.Wire.clear();
		for (const NL3D::CMaterial &material : own)
			entry.Wire.push_back(wireMaterial(m_WireTexture, material, bothSides));
		entry.WireTexture = m_WireTexture;
	}
}

CViewportCore::SCoverageKey::SCoverageKey()
{
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
		Textures[stage] = nullptr;
}

CViewportCore::SCoverageKey::SCoverageKey(const NL3D::CMaterial &material)
    : Flags(material.getFlags())
    , Shader((uint32)material.getShader())
    , SrcBlend((uint32)material.getSrcBlend())
    , DstBlend((uint32)material.getDstBlend())
    , Threshold(material.getAlphaTestThreshold())
    , ColorAlpha(material.getColor().A)
    , DiffuseAlpha(material.getDiffuse().A)
{
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
		Textures[stage] = material.getTexture((uint8)stage);
}

bool CViewportCore::SCoverageKey::operator==(const SCoverageKey &other) const
{
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
	{
		if (Textures[stage] != other.Textures[stage])
			return false;
	}
	return Flags == other.Flags && Shader == other.Shader && SrcBlend == other.SrcBlend && DstBlend == other.DstBlend && Threshold == other.Threshold
	    && ColorAlpha == other.ColorAlpha && DiffuseAlpha == other.DiffuseAlpha;
}

void CViewportCore::updateCoverageMaterials(SInstance &entry, const std::vector<NL3D::CMaterial> &own)
{
	// made again as a whole when one of them changes (an edit, the Textures switch, another texture set)
	bool same = entry.Coverage.size() == own.size();
	for (size_t i = 0; same && i < own.size(); ++i)
		same = entry.CoverageKeys[i] == SCoverageKey(own[i]);
	if (!same)
		makeCoverageMaterials(entry, own);
	// the placement of the texture a coverage material cuts by, as the material has it now: the texture matrix of its first
	// stage (Export texture matrix), which Play animates in the instance's own material every frame, not in this one
	for (size_t i = 0; i < own.size(); ++i)
	{
		NL3D::CMaterial &coverage = entry.Coverage[i];
		if (!coverage.getTexture(0))
			continue;
		const bool placed = own[i].isUserTexMatEnabled(0);
		if (coverage.isUserTexMatEnabled(0) != placed)
			coverage.enableUserTexMat(0, placed);
		if (placed)
			coverage.setUserTexMat(0, own[i].getUserTexMat(0));
	}
}

void CViewportCore::makeCoverageMaterials(SInstance &entry, const std::vector<NL3D::CMaterial> &own)
{
	std::vector<NL3D::CMaterial> made(own.size());
	std::vector<SCoverageKey> keys(own.size());
	for (size_t i = 0; i < own.size(); ++i)
	{
		// What the material covers: all of its polygons, or, where it cuts by the alpha it draws (an alpha test, a blend by
		// the alpha), the parts at least as opaque as its alpha test asks (a fifth for a blend). That alpha is its first
		// texture's times its opacity for the Normal and LightMap shaders (and the per pixel lighting ones, Normal where the
		// driver has none), its opacity alone for the others: the Specular shader draws the alpha of its diffuse, the
		// UserColor shader blends by it, and both take the texture's alpha as a mask. No colour is written and none blends:
		// the instance is drawn in the opaque pass for it (drawOutline)
		const NL3D::CMaterial &material = own[i];
		const bool blendsByAlpha = material.getBlend() && material.getSrcBlend() == NL3D::CMaterial::srcalpha;
		const NL3D::CMaterial::TShader shader = material.getShader();
		const bool textureAlpha = shader == NL3D::CMaterial::Normal || shader == NL3D::CMaterial::LightMap || shader == NL3D::CMaterial::PerPixelLighting
		    || shader == NL3D::CMaterial::PerPixelLightingNoSpec;
		const uint8 opacity = material.isLighted() ? material.getDiffuse().A : material.getColor().A;
		NL3D::CMaterial coverage;
		coverage.initUnlit();
		coverage.setBlend(false);
		coverage.setDoubleSided(material.getDoubleSided());
		coverage.setZWrite(true);
		coverage.setZFunc(NL3D::CMaterial::lessequal);
		const bool textureCuts = textureAlpha && material.getTexture(0) && !material.getTexCoordGen(0);
		if ((material.getAlphaTest() || blendsByAlpha) && !textureCuts)
		{
			// the opacity alone (also for a material without a texture mapped on stage 0): all of the polygons, or none of
			// them
			coverage.setColor(NLMISC::CRGBA(255, 255, 255, opacity));
			coverage.setAlphaTest(true);
			coverage.setAlphaTestThreshold(material.getAlphaTest() ? material.getAlphaTestThreshold() : 0.2f);
		}
		else if (material.getAlphaTest() || blendsByAlpha)
		{
			// the alpha of the texture times the material's opacity, as the Normal shader of the material makes it
			coverage.setColor(NLMISC::CRGBA(255, 255, 255, opacity));
			coverage.setTexture(0, material.getTexture(0));
			coverage.texEnvOpRGB(0, NL3D::CMaterial::Replace);
			coverage.texEnvArg0RGB(0, NL3D::CMaterial::Diffuse, NL3D::CMaterial::SrcColor);
			coverage.texEnvOpAlpha(0, NL3D::CMaterial::Modulate);
			coverage.texEnvArg0Alpha(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcAlpha);
			coverage.texEnvArg1Alpha(0, NL3D::CMaterial::Diffuse, NL3D::CMaterial::SrcAlpha);
			coverage.setAlphaTest(true);
			coverage.setAlphaTestThreshold(material.getAlphaTest() ? material.getAlphaTestThreshold() : 0.2f);
		}
		made[i] = coverage;
		keys[i] = SCoverageKey(own[i]);
	}
	entry.Coverage.swap(made);
	entry.CoverageKeys.swap(keys);
}

void CViewportCore::drawWireframe(bool overSurfaces)
{
	const NLMISC::CRGBA colour = wireColour(m_Options.Background, overSurfaces);
	if (!m_WireTexture || colour != m_WireTextureColour)
	{
		uint8 *pixel = new uint8[4];
		pixel[0] = colour.R;
		pixel[1] = colour.G;
		pixel[2] = colour.B;
		pixel[3] = 255;
		NL3D::CTextureMem *texel = new NL3D::CTextureMem(pixel, 4, true, false, 1, 1);
		texel->setShareName(NLMISC::toString("nl_material_editor:wire:%02x%02x%02x", colour.R, colour.G, colour.B));
		texel->setFilterMode(NL3D::ITexture::Nearest, NL3D::ITexture::NearestMipMapOff);
		m_WireTexture = texel;
		m_WireTextureColour = colour;
	}
	std::vector<std::pair<NL3D::CMeshBaseInstance *, SInstance *>> swapped;
	std::vector<NL3D::UInstance> hidden;
	for (std::map<uint32, SInstance>::iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
	{
		SInstance &entry = it->second;
		if (entry.Hidden || entry.Instance.empty())
			continue;
		NL3D::CMeshBaseInstance *mesh = dynamic_cast<NL3D::CMeshBaseInstance *>(entry.Instance.getObjectPtr());
		if (!mesh)
		{
			// a model without a material list (water) draws its own lines when the edges are alone; over the surfaces its
			// edges in its own colours would not show
			if (overSurfaces)
			{
				entry.Instance.hide();
				hidden.push_back(entry.Instance);
			}
			continue;
		}
		// alone, the edges of every face, those facing away included, as the modelling program shows them; over the surfaces,
		// those of the faces the surfaces draw
		updateWireMaterials(entry, mesh->Materials, !overSurfaces);
		mesh->Materials.swap(entry.Wire);
		swapped.push_back(std::make_pair(mesh, &entry));
	}
	// the landscape is not an instance: its own passes in line mode would draw its tiles' colours, so it is hidden here and
	// its tessellation drawn as lines of the wire colour after the scene (alone, it is refined for the camera first)
	const bool landscape = m_LandscapeModel && m_LandscapeVisible;
	m_LandscapeLines = 0;
	if (landscape && !overSurfaces)
		refineLandscapeAlone();
	if (landscape)
		m_LandscapeModel->hide();
	// over the surfaces, nearer by a part of the distance (s_WireDepthScale); the frame's frustum is set again after
	NL3D::UCamera camera = m_Scene->getCam();
	if (overSurfaces)
	{
		const float scale = 1.f / (1.f - s_WireDepthScale);
		NL3D::CFrustum nearer = m_Frustum;
		nearer.Left *= scale;
		nearer.Right *= scale;
		nearer.Bottom *= scale;
		nearer.Top *= scale;
		nearer.Near *= scale;
		nearer.Far *= scale;
		camera.setFrustum(nearer);
	}
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	driver->setPolygonMode(NL3D::IDriver::Line);
	renderScene(!overSurfaces && m_Options.Grid);
	driver->setPolygonMode(NL3D::IDriver::Filled);
	if (landscape)
	{
		// with the frustum of the edges: over the surfaces, the same part of the distance nearer as the meshes' edges
		m_LandscapeLines = drawLandscapeLines(colour);
		m_LandscapeModel->show();
	}
	if (overSurfaces)
		camera.setFrustum(m_Frustum);
	for (const std::pair<NL3D::CMeshBaseInstance *, SInstance *> &entry : swapped)
		entry.first->Materials.swap(entry.second->Wire);
	for (NL3D::UInstance &instance : hidden)
		instance.show();
}

uint CViewportCore::drawLandscapeLines(const NLMISC::CRGBA &colour)
{
	std::vector<const NL3D::CTessFace *> leaves;
	m_LandscapeModel->Landscape.getTessellationLeaves(leaves);
	if (leaves.empty())
		return 0;
	// the positions the landscape draws: with a vertex program the geomorph is done on the card, and the vertices are given
	// it here from the globals of the landscape's last drawing (CLandscape::getTesselatedPos does the same)
	const bool geomorphHere = NL3D::CLandscapeGlobals::VertexProgramEnabled;
	const uint lines = (uint)leaves.size() * 3;
	// made once (a change of the format would make the driver's buffer again), then sized to the lines of the frame
	if (m_LandscapeLineVertices.getVertexFormat() != NL3D::CVertexBuffer::PositionFlag)
	{
		m_LandscapeLineVertices.setVertexFormat(NL3D::CVertexBuffer::PositionFlag);
		m_LandscapeLineVertices.setName("CViewportCore::m_LandscapeLineVertices");
		m_LandscapeLineVertices.setBufferUsage(NL3D::CVertexBuffer::FullStream, false);
	}
	if (m_LandscapeLineVertices.getNumVertices() != lines * 2)
		m_LandscapeLineVertices.setNumVertices(lines * 2);
	{
		NL3D::CVertexBufferReadWrite vertices;
		m_LandscapeLineVertices.lock(vertices);
		uint v = 0;
		for (const NL3D::CTessFace *leaf : leaves)
		{
			NL3D::CTessVertex *corners[3] = { leaf->VBase, leaf->VLeft, leaf->VRight };
			for (NL3D::CTessVertex *corner : corners)
			{
				if (geomorphHere)
					corner->computeGeomPos();
			}
			for (uint e = 0; e < 3; ++e)
			{
				vertices.setVertexCoord(v++, corners[e]->Pos);
				vertices.setVertexCoord(v++, corners[(e + 1) % 3]->Pos);
			}
		}
	}
	// unlit, of the wire colour, against the depth of the surfaces drawn
	if (m_LandscapeLineMaterial.getColor() != colour || m_LandscapeLineMaterial.getZFunc() != NL3D::CMaterial::lessequal)
	{
		m_LandscapeLineMaterial.initUnlit();
		m_LandscapeLineMaterial.setColor(colour);
		m_LandscapeLineMaterial.setDoubleSided(true);
		m_LandscapeLineMaterial.setZWrite(true);
		m_LandscapeLineMaterial.setZFunc(NL3D::CMaterial::lessequal);
		m_LandscapeLineMaterial.setBlend(false);
	}
	NL3D::UCamera camera = m_Scene->getCam();
	m_Driver->setMatrixMode3D(camera);
	m_Driver->setModelMatrix(NLMISC::CMatrix::Identity);
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	driver->activeVertexBuffer(m_LandscapeLineVertices);
	// in parts: the Direct3D driver takes fewer primitives a call than its device's cap (ViewLinesPerDraw)
	for (const SLineDraw &part : viewLineDraws(0, lines))
		driver->renderRawLines(m_LandscapeLineMaterial, part.FirstVertex, part.Lines);
	return lines;
}

void CViewportCore::refineLandscapeAlone()
{
	// nothing to refine when no zone is in it
	if (m_LandscapeZones.empty() || std::none_of(m_LandscapeZones.begin(), m_LandscapeZones.end(), [](const std::pair<const uint16, SLandscapeZone> &zone) {
		    return zone.second.Visible;
	    }))
		return;
	std::vector<NL3D::UInstance> hidden;
	for (std::map<uint32, SInstance>::iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
	{
		if (it->second.Hidden || it->second.Instance.empty())
			continue;
		it->second.Instance.hide();
		hidden.push_back(it->second.Instance);
	}
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	driver->setColorMask(false, false, false, false);
	m_Scene->render();
	driver->setColorMask(true, true, true, true);
	for (NL3D::UInstance &instance : hidden)
		instance.show();
	m_Driver->clearZBuffer();
}

void CViewportCore::drawMaskQuad(NL3D::CMaterial &material, const float offsets[3][2])
{
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	// the same coordinates with every driver: the Direct3D one turns its projection over while it draws into a render
	// target, so the mask lies in the texture as with OpenGL (CDriverUser::endDefaultRenderTarget draws a target so too)
	const float width = (float)std::max<uint32>(m_Width, 1), height = (float)std::max<uint32>(m_Height, 1);
	if (m_QuadVertices.getNumVertices() != 4)
	{
		m_QuadVertices.setName("CViewportCore::m_QuadVertices");
		m_QuadVertices.setVertexFormat(NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::TexCoord0Flag | NL3D::CVertexBuffer::TexCoord1Flag
		    | NL3D::CVertexBuffer::TexCoord2Flag | NL3D::CVertexBuffer::TexCoord3Flag);
		m_QuadVertices.setBufferUsage(NL3D::CVertexBuffer::SmallStream, false);
		m_QuadVertices.setNumVertices(4);
	}
	{
		NL3D::CVertexBufferReadWrite vertices;
		m_QuadVertices.lock(vertices);
		const float corners[4][2] = { { 0.f, 0.f }, { 1.f, 0.f }, { 1.f, 1.f }, { 0.f, 1.f } };
		for (uint32 v = 0; v < 4; ++v)
		{
			const float x = corners[v][0], y = corners[v][1];
			// the 2D projection of CDRU: x to the right, z up, y the depth
			vertices.setVertexCoord(v, NLMISC::CVector(x, 0.f, y));
			for (uint8 stage = 0; stage < 4; ++stage)
			{
				// an offset in pixels, y up as the frame
				const float dx = stage < 3 ? offsets[stage][0] : 0.f, dy = stage < 3 ? offsets[stage][1] : 0.f;
				const float t = y + dy / height;
				vertices.setTexCoord(v, stage, x + dx / width, t);
			}
		}
	}
	NLMISC::CMatrix identity;
	identity.identity();
	driver->setupViewMatrix(identity);
	driver->setupModelMatrix(identity);
	driver->setFrustum(0.f, 1.f, 0.f, 1.f, -1.f, 1.f, false);
	driver->activeVertexBuffer(m_QuadVertices);
	driver->renderRawQuads(material, 0, 1);
}

void CViewportCore::setOverlay(TOverlay which, const uint8 *rgba, uint32 width, uint32 height, uint32 stride, sint32 left, sint32 top)
{
	if (!rgba || width == 0 || height == 0)
	{
		clearOverlay(which);
		return;
	}
	SOverlay &overlay = m_Overlays[which];
	// in a square texture of a power of two, which every driver takes; the rest of it stays transparent
	uint32 side = 1;
	while (side < width || side < height)
		side <<= 1;
	if (side != overlay.TextureSize)
	{
		overlay.TextureSize = side;
		overlay.Pixels.assign((size_t)side * side * 4, 0);
		// another size is another texture for the driver
		overlay.Texture = nullptr;
	}
	else if (width < overlay.Width || height < overlay.Height)
	{
		std::fill(overlay.Pixels.begin(), overlay.Pixels.end(), (uint8)0);
	}
	for (uint32 y = 0; y < height; ++y)
		memcpy(&overlay.Pixels[(size_t)y * side * 4], rgba + (size_t)y * stride, (size_t)width * 4);
	overlay.Width = width;
	overlay.Height = height;
	overlay.Left = left;
	overlay.Top = top;
	overlay.Changed = true;
}

void CViewportCore::clearOverlay(TOverlay which)
{
	m_Overlays[which].Width = 0;
	m_Overlays[which].Height = 0;
}

bool CViewportCore::hasOverlay() const
{
	for (uint i = 0; i < OverlayCount; ++i)
	{
		if (hasOverlay((TOverlay)i))
			return true;
	}
	return false;
}

void CViewportCore::drawOverlays()
{
	if (!m_Driver || !hasOverlay())
		return;
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	NLMISC::CMatrix identity;
	identity.identity();
	driver->setupViewport(NL3D::CViewport());
	driver->setupScissor(NL3D::CScissor());
	driver->setupViewMatrix(identity);
	driver->setupModelMatrix(identity);
	driver->setFrustum(0.f, (float)m_Width, 0.f, (float)m_Height, -1.f, 1.f, false);
	for (SOverlay &overlay : m_Overlays)
	{
		if (overlay.Width != 0 && overlay.Height != 0)
			drawOverlay(overlay);
	}
}

void CViewportCore::drawOverlay(SOverlay &overlay)
{
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	if (!overlay.Texture)
	{
		// the picture texel for pixel, as it is: no filtering, no mipmaps
		NL3D::CTextureMem *texture = new NL3D::CTextureMem(&overlay.Pixels[0], (uint32)overlay.Pixels.size(), false, false, overlay.TextureSize,
		    overlay.TextureSize, NLMISC::CBitmap::RGBA);
		texture->setFilterMode(NL3D::ITexture::Nearest, NL3D::ITexture::NearestMipMapOff);
		texture->setWrapS(NL3D::ITexture::Clamp);
		texture->setWrapT(NL3D::ITexture::Clamp);
		overlay.Texture = texture;
		overlay.Material = NL3D::CMaterial();
		overlay.Material.initUnlit();
		overlay.Material.setColor(NLMISC::CRGBA::White);
		overlay.Material.setTexture(0, texture);
		overlay.Material.texEnvOpRGB(0, NL3D::CMaterial::Replace);
		overlay.Material.texEnvArg0RGB(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcColor);
		overlay.Material.texEnvOpAlpha(0, NL3D::CMaterial::Replace);
		overlay.Material.texEnvArg0Alpha(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcAlpha);
		// premultiplied by its alpha
		overlay.Material.setBlend(true);
		overlay.Material.setSrcBlend(NL3D::CMaterial::one);
		overlay.Material.setDstBlend(NL3D::CMaterial::invsrcalpha);
		overlay.Material.setZWrite(false);
		overlay.Material.setZFunc(NL3D::CMaterial::always);
		overlay.Material.setDoubleSided(true);
		overlay.Changed = false;
	}
	else if (overlay.Changed)
	{
		overlay.Texture->touch();
		overlay.Changed = false;
	}
	if (overlay.Vertices.getNumVertices() != 4)
	{
		overlay.Vertices.setName("CViewportCore::m_Overlays");
		overlay.Vertices.setVertexFormat(NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::TexCoord0Flag);
		overlay.Vertices.setBufferUsage(NL3D::CVertexBuffer::SmallStream, false);
		overlay.Vertices.setNumVertices(4);
	}
	{
		// in pixels of the view, y up: the top row of the picture at its top
		const float x0 = (float)overlay.Left, x1 = x0 + (float)overlay.Width;
		const float y1 = (float)m_Height - (float)overlay.Top, y0 = y1 - (float)overlay.Height;
		const float u1 = (float)overlay.Width / (float)overlay.TextureSize, v1 = (float)overlay.Height / (float)overlay.TextureSize;
		NL3D::CVertexBufferReadWrite vertices;
		overlay.Vertices.lock(vertices);
		vertices.setVertexCoord(0, NLMISC::CVector(x0, 0.f, y0));
		vertices.setTexCoord(0, 0, 0.f, v1);
		vertices.setVertexCoord(1, NLMISC::CVector(x1, 0.f, y0));
		vertices.setTexCoord(1, 0, u1, v1);
		vertices.setVertexCoord(2, NLMISC::CVector(x1, 0.f, y1));
		vertices.setTexCoord(2, 0, u1, 0.f);
		vertices.setVertexCoord(3, NLMISC::CVector(x0, 0.f, y1));
		vertices.setTexCoord(3, 0, 0.f, 0.f);
	}
	driver->activeVertexBuffer(overlay.Vertices);
	driver->renderRawQuads(overlay.Material, 0, 1);
}

uint CViewportCore::drawOutline()
{
	// the outlined instances that are shown, and the hidden stand-ins of what the landscape draws
	std::set<uint32> outlined, standIns;
	for (uint32 id : m_Outlined)
	{
		std::map<uint32, SInstance>::const_iterator it = m_Instances.find(id);
		if (it != m_Instances.end() && !it->second.Hidden && !it->second.Instance.empty())
			outlined.insert(id);
	}
	for (uint32 id : m_OutlineStandIns)
	{
		std::map<uint32, SInstance>::const_iterator it = m_Instances.find(id);
		if (it != m_Instances.end() && !it->second.Instance.empty() && m_LandscapeModel && m_LandscapeVisible)
		{
			outlined.insert(id);
			standIns.insert(id);
		}
	}
	if (outlined.empty())
		return 0;
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	NL3D::CRenderTargetManager &targets = m_Driver->getRenderTargetManager();
	NL3D::CTextureUser *target = targets.getRenderTarget(m_Width, m_Height, true, NL3D::UTexture::RGBA8888);
	NL3D::ITexture *mask = target->getITexture();
	if (!driver->setRenderTarget(mask))
	{
		targets.recycleRenderTarget(target);
		if (m_OutlineProblem.empty())
		{
			m_OutlineProblem = NLMISC::toString("The %s driver cannot draw the selection outline of a view of %ux%u pixels: the selection is not "
			                                    "outlined. Choose another driver in View > Driver, or turn View > Selection Outline off.",
			    viewportDriverLabel(m_DriverType), m_Width, m_Height);
			nlwarning("Material editor: %s", m_OutlineProblem.c_str());
		}
		return 0;
	}
	m_OutlineProblem.clear();
	driver->setupViewport(NL3D::CViewport());
	driver->setupScissor(NL3D::CScissor());
	driver->stencilMask(0xff);
	driver->clear2D(NLMISC::CRGBA(0, 0, 0, 0));
	driver->clearZBuffer();
	driver->clearStencilBuffer(0);

	// 1. what the outlined instances cover, in the stencil of the target: the scene drawn once more with the others hidden,
	// no colour written, every fragment that is drawn (an alpha tested cut-out is not) marking its pixel; the materials that
	// blend by their alpha are alpha tested for it (swapped as for the wireframe). The landscape is not drawn (it is not an
	// instance: its zones are outlined through the meshes of their patches, shown for this drawing alone)
	std::vector<NL3D::UInstance> hidden, shownStandIns;
	struct SSwapped
	{
		NL3D::CMeshBaseInstance *Mesh;
		SInstance *Entry;
		bool Opaque;
		bool Transparent;
	};
	std::vector<SSwapped> swapped;
	for (std::map<uint32, SInstance>::iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
	{
		if (it->second.Instance.empty())
			continue;
		if (standIns.count(it->first) && it->second.Hidden)
		{
			it->second.Instance.show();
			shownStandIns.push_back(it->second.Instance);
		}
		else if (it->second.Hidden)
		{
			continue;
		}
		if (outlined.count(it->first))
		{
			if (NL3D::CMeshBaseInstance *mesh = dynamic_cast<NL3D::CMeshBaseInstance *>(it->second.Instance.getObjectPtr()))
			{
				updateCoverageMaterials(it->second, mesh->Materials);
				const SSwapped entry = { mesh, &it->second, mesh->isOpaque() != 0, mesh->isTransparent() != 0 };
				mesh->Materials.swap(it->second.Coverage);
				mesh->setOpacity(true);
				mesh->setTransparency(false);
				swapped.push_back(entry);
			}
			continue;
		}
		it->second.Instance.hide();
		hidden.push_back(it->second.Instance);
	}
	const bool landscapeShown = m_LandscapeModel && m_LandscapeVisible;
	if (landscapeShown)
		m_LandscapeModel->hide();
	driver->setColorMask(false, false, false, false);
	driver->enableStencilTest(true);
	driver->stencilFunc(NL3D::IDriver::always, 1, 0xff);
	driver->stencilOp(NL3D::IDriver::keep, NL3D::IDriver::replace, NL3D::IDriver::replace);
	m_Scene->render();
	for (const SSwapped &entry : swapped)
	{
		entry.Mesh->Materials.swap(entry.Entry->Coverage);
		entry.Mesh->setOpacity(entry.Opaque);
		entry.Mesh->setTransparency(entry.Transparent);
	}
	for (NL3D::UInstance &instance : hidden)
		instance.show();
	for (NL3D::UInstance &instance : shownStandIns)
		instance.hide();
	if (landscapeShown)
		m_LandscapeModel->show();
	driver->setColorMask(true, true, true, true);

	// 2. the mask: white where the stencil was marked, transparent black elsewhere
	driver->stencilFunc(NL3D::IDriver::equal, 1, 0xff);
	driver->stencilOp(NL3D::IDriver::keep, NL3D::IDriver::keep, NL3D::IDriver::keep);
	const float none[3][2] = { { 0.f, 0.f }, { 0.f, 0.f }, { 0.f, 0.f } };
	driver->setupViewport(NL3D::CViewport());
	drawMaskQuad(m_MaskMaterial, none);
	driver->enableStencilTest(false);

	// 3. over the frame, the ring: where the mask is set at one of the offsets around the pixel and not at the pixel itself
	driver->setRenderTarget(nullptr);
	driver->setupViewport(NL3D::CViewport());
	driver->setupScissor(NL3D::CScissor());
	if (m_RingMaterial.getTexture(0) != mask)
	{
		for (uint8 stage = 0; stage < 4; ++stage)
			m_RingMaterial.setTexture(stage, mask);
	}
	std::vector<NLMISC::CVector2f> ring;
	outlineOffsets(ring);
	const float thickness = outlineThickness();
	for (size_t first = 0; first < ring.size(); first += 3)
	{
		float offsets[3][2];
		for (size_t k = 0; k < 3; ++k)
		{
			const NLMISC::CVector2f &offset = ring[std::min(first + k, ring.size() - 1)];
			offsets[k][0] = offset.x * thickness;
			offsets[k][1] = offset.y * thickness;
		}
		drawMaskQuad(m_RingMaterial, offsets);
	}
	targets.recycleRenderTarget(target);
	return (uint)outlined.size();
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

bool CViewportCore::renderThumbnail(uint32 width, uint32 height, NLMISC::CBitmap &image, std::string &error)
{
	image.reset();
	if (!m_Driver || !m_Scene)
	{
		error = "the 3D view has no driver";
		return false;
	}
	if (width == 0 || height == 0)
	{
		error = "a picture of no pixels was asked for";
		return false;
	}
	m_Driver->activate();
	if (m_Driver->isLost())
	{
		error = "the device of the 3D view is lost";
		return false;
	}
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	// twice the size, filtered down; Direct3D reads the picture back through the window, which must hold it
	uint32 scale = 2;
	uint32 windowWidth = 0, windowHeight = 0;
	driver->getWindowSize(windowWidth, windowHeight);
	if (m_DriverType == ViewportDirect3d && (width * scale > windowWidth || height * scale > windowHeight))
		scale = 1;
	if (m_DriverType == ViewportDirect3d && (width > windowWidth || height > windowHeight))
	{
		error = NLMISC::toString("the 3D view is %ux%u pixels, smaller than the picture of %ux%u pixels, and the Direct3D driver reads it back through the view",
		    windowWidth, windowHeight, width, height);
		return false;
	}
	const uint32 w = width * scale, h = height * scale;
	NL3D::CRenderTargetManager &targets = m_Driver->getRenderTargetManager();
	NL3D::CTextureUser *target = targets.getRenderTarget(w, h, true, NL3D::UTexture::RGBA8888);
	NL3D::ITexture *texture = target->getITexture();
	if (!driver->setRenderTarget(texture))
	{
		targets.recycleRenderTarget(target);
		error = NLMISC::toString("the %s driver cannot draw into an offscreen target of %ux%u pixels", viewportDriverLabel(m_DriverType), w, h);
		return false;
	}
	driver->setupViewport(NL3D::CViewport());
	driver->setupScissor(NL3D::CScissor());

	// the camera of the view, the projection of the picture's shape; the scene at the time of the last frame
	NL3D::CFrustum frustum;
	frustumFor((float)width / (float)height, false, frustum);
	NL3D::UCamera camera = m_Scene->getCam();
	camera.setTransformMode(NL3D::UTransformable::DirectMatrix);
	camera.setMatrix(m_Navigation.getViewMatrix());
	camera.setFrustum(frustum);
	applyLights();
	applyLandscapeTextures();
	updateLandscapeLighting();
	for (uint group = 0; group < m_LightGroupColors.size(); ++group)
		m_Scene->setLightGroupColor(group, m_LightGroupColors[group]);
	m_Driver->clearBuffers(m_Options.Background);
	m_Scene->animate(m_SceneTime, m_AnimateFlags);
	if (m_Options.Surface == SurfaceWire)
	{
		drawWireframe(false);
	}
	else
	{
		renderScene(false);
		if (m_Options.Surface == SurfaceShadedWire)
			drawWireframe(true);
	}

	NLMISC::CBitmap drawn;
	NLMISC::CRect rect(0, 0, w, h);
	if (m_DriverType == ViewportDirect3d)
	{
		// (as the samples: the target drawn at the top left of the back buffer, read back, upside down)
		driver->setRenderTarget(nullptr);
		driver->setupViewport(NL3D::CViewport());
		NL3D::CDRU::drawBitmap(0.f, 1.f - (float)h / (float)windowHeight, (float)w / (float)windowWidth, (float)h / (float)windowHeight, *texture, *driver,
		    NL3D::CViewport(), false);
		driver->getBufferPart(drawn, rect);
		drawn.flipV();
	}
	else
	{
		driver->getBufferPart(drawn, rect);
		drawn.flipV();
		driver->setRenderTarget(nullptr);
	}
	targets.recycleRenderTarget(target);
	driver->setupViewport(NL3D::CViewport());
	driver->setupScissor(NL3D::CScissor());
	camera.setFrustum(m_Frustum);
	if (drawn.getWidth() != w || drawn.getHeight() != h || drawn.getPixelFormat() != NLMISC::CBitmap::RGBA)
	{
		error = NLMISC::toString("the %s driver read back %ux%u pixels of a picture of %ux%u", viewportDriverLabel(m_DriverType), drawn.getWidth(),
		    drawn.getHeight(), w, h);
		return false;
	}
	// each scale x scale block averaged, opaque
	image.resize(width, height, NLMISC::CBitmap::RGBA);
	const uint8 *src = &drawn.getPixels()[0];
	uint8 *dst = &image.getPixels()[0];
	const uint32 n = scale * scale;
	for (uint32 y = 0; y < height; ++y)
	{
		for (uint32 x = 0; x < width; ++x)
		{
			uint32 sum[3] = { 0, 0, 0 };
			for (uint32 dy = 0; dy < scale; ++dy)
				for (uint32 dx = 0; dx < scale; ++dx)
				{
					const uint8 *p = src + ((size_t)(y * scale + dy) * w + (x * scale + dx)) * 4;
					sum[0] += p[0];
					sum[1] += p[1];
					sum[2] += p[2];
				}
			uint8 *q = dst + ((size_t)y * width + x) * 4;
			q[0] = (uint8)((sum[0] + n / 2) / n);
			q[1] = (uint8)((sum[1] + n / 2) / n);
			q[2] = (uint8)((sum[2] + n / 2) / n);
			q[3] = 255;
		}
	}
	return true;
}

void CViewportCore::setLighting(const SLighting &lighting)
{
	if (lighting == m_Lighting)
		return;
	m_Lighting = lighting;
	// what the engine makes of the new lights is known after the next frame
	m_LightingReport.Valid = false;
	// the helpers on the light nodes follow the lights of the file
	updateHelpers();
}

void CViewportCore::setDocumentHelpers(const std::vector<SViewHelper> &helpers)
{
	m_DocumentHelpers = helpers;
	updateHelpers();
}

void CViewportCore::updateHelpers()
{
	std::vector<SViewHelper> helpers = m_DocumentHelpers;
	uint fileLight = 0;
	for (const SLight &light : m_Lighting.Lights)
	{
		if (light.Set != LightSetFile)
			continue;
		SViewHelper helper;
		helper.ViewNode = light.SceneNode != 0 ? HelperViewNodeBase + light.SceneNode : UnboundHelperViewNodeBase + fileLight;
		++fileLight;
		helper.Kind = HelperLight;
		switch (light.Kind)
		{
		case LightDirectional:
			helper.Light = HelperLightDirectional;
			break;
		case LightSpot:
			helper.Light = HelperLightSpot;
			break;
		case LightAmbient:
			helper.Light = HelperLightAmbient;
			break;
		default:
			helper.Light = HelperLightPoint;
			break;
		}
		// (an ambient light has its color in the ambient term)
		helper.Color = light.Kind == LightAmbient ? light.Ambient : light.Diffuse;
		// (its handles: of a light the view lights with, and of one an export of the file reads all the same)
		helper.Dim = !light.Decoded && !light.HandlesRead;
		helper.Position = light.Position;
		helper.Direction = light.Direction;
		helper.HasTarget = light.HasTarget;
		helper.Target = light.Target;
		helper.AttenuationBegin = light.AttenuationBegin;
		helper.AttenuationEnd = light.AttenuationEnd;
		helper.SpotAngleBegin = light.SpotAngleBegin;
		helper.SpotAngleEnd = light.SpotAngleEnd;
		helpers.push_back(helper);
	}
	m_Helpers.setHelpers(helpers);
}

bool CViewportCore::buildHelpers()
{
	if (m_Helpers.empty())
		return false;
	// an arrow of a light without a range and without a target: a part of the size of the scene, a metre at least
	m_Helpers.setArrowLength(std::max(1.f, 0.25f * m_SceneRadius));
	m_Helpers.build(m_Navigation.getViewMatrix(), m_Frustum, m_Width, m_Height, m_DisplayScale);
	return true;
}

quint32 CViewportCore::pickHelper(int x, int y)
{
	if (!isReady())
		return 0;
	updateFrustum();
	return buildHelpers() ? m_Helpers.pick(x, y) : 0;
}

void CViewportCore::drawHelpers()
{
	// a frame of codes is no picture of the view: what the last one drew of the helpers stays said
	if (!m_HelpersEnabled)
		return;
	m_HelpersDrawn = CHelperOverlay::SCounts();
	if (!buildHelpers())
		return;
	m_HelpersDrawn = m_Helpers.counts();
	if (m_HelpersDrawn.Helpers == 0)
		return;
	NL3D::UCamera camera = m_Scene->getCam();
	m_Driver->setMatrixMode3D(camera);
	m_Driver->setModelMatrix(NLMISC::CMatrix::Identity);
	m_Helpers.draw(static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver());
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
	frustumFor(aspect, m_Options.Grid, m_Frustum);
	m_Navigation.setFrustrum(m_Frustum);
}

void CViewportCore::frustumFor(float aspect, bool withGrid, NL3D::CFrustum &frustum) const
{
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
	if (withGrid)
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
	frustum.initPerspective(horizontalFov, aspect, nearPlane, farPlane);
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
	NLMISC::CMatrix camera;
	NLMISC::CVector centre;
	homeView(camera, centre);
	m_Navigation.setMatrix(camera);
	m_Navigation.setTarget(centre);
	m_ViewPlaced = true;
	updateFrustum();
}

void CViewportCore::homeView(NLMISC::CMatrix &camera, NLMISC::CVector &target) const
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
	camera.identity();
	camera.setRot(i, j, k, true);
	camera.setPos(position);
	target = centre;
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
	std::vector<uint32> ids;
	for (std::map<uint32, SInstance>::const_iterator it = m_Instances.begin(); it != m_Instances.end(); ++it)
		if (it->second.Framed)
			ids.push_back(it->first);
	bool any = instanceBounds(ids, box);
	// and the helpers it draws: the lights at their places (not their ranges, which may be far wider than the
	// model), the PACS primitives
	for (const SViewHelper &helper : m_Helpers.helpers())
	{
		NLMISC::CAABBox own;
		if (!m_Helpers.isDrawn(helper.ViewNode) || !m_Helpers.bounds(helper.ViewNode, own, false))
			continue;
		box = any ? NLMISC::CAABBox::computeAABBoxUnion(box, own) : own;
		any = true;
	}
	return any;
}

void CViewportCore::setInstanceLod(uint32 id, sint slot)
{
	std::map<uint32, SInstance>::iterator it = m_Instances.find(id);
	if (it == m_Instances.end())
		return;
	it->second.Lod = slot < 0 ? -1 : slot;
	if (!it->second.Instance.empty())
		it->second.Instance.setForcedLod(it->second.Lod);
}

sint CViewportCore::instanceLod(uint32 id) const
{
	std::map<uint32, SInstance>::const_iterator it = m_Instances.find(id);
	return it == m_Instances.end() ? 0 : it->second.Lod;
}

bool CViewportCore::instanceIsMultiLod(uint32 id) const
{
	std::map<uint32, SInstance>::const_iterator it = m_Instances.find(id);
	return it != m_Instances.end() && dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)it->second.Shape) != nullptr;
}

uint CViewportCore::instanceLodCount(uint32 id) const
{
	std::map<uint32, SInstance>::const_iterator it = m_Instances.find(id);
	NL3D::CMeshMultiLod *multiLod = it == m_Instances.end() ? nullptr : dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)it->second.Shape);
	return multiLod ? multiLod->getNumSlotMesh() : 0;
}

uint CViewportCore::instanceLodShown(uint32 id) const
{
	std::map<uint32, SInstance>::const_iterator it = m_Instances.find(id);
	if (it == m_Instances.end())
		return 0;
	NL3D::CMeshMultiLod *multiLod = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)it->second.Shape);
	if (!multiLod || multiLod->getNumSlotMesh() == 0)
		return 0;
	const uint last = multiLod->getNumSlotMesh() - 1;
	if (it->second.Lod >= 0)
		return std::min((uint)it->second.Lod, last);
	// what the last frame chose
	NL3D::CMeshMultiLodInstance *drawn = it->second.Instance.empty() ? nullptr : dynamic_cast<NL3D::CMeshMultiLodInstance *>(it->second.Instance.getObjectPtr());
	return drawn && drawn->getLod0() <= last ? drawn->getLod0() : 0;
}

void CViewportCore::setLodByDistance(bool byDistance)
{
	m_LodByDistance = byDistance;
	if (m_Scene)
		m_Scene->setPolygonBalancingMode(byDistance ? NL3D::UScene::PolygonBalancingOff : NL3D::UScene::PolygonBalancingOn);
}

void CViewportCore::setInstanceFramed(uint32 id, bool framed)
{
	std::map<uint32, SInstance>::iterator it = m_Instances.find(id);
	if (it != m_Instances.end())
		it->second.Framed = framed;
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
		// a multi LOD mesh is drawn at one level (see createInstance): its box, not the one of every level
		NL3D::CMeshMultiLod *multiLod = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)it->second.Shape);
		bool coarse = false;
		NL3D::IMeshGeom *first = multiLod && multiLod->getNumSlotMesh() > 0 ? multiLod->getSlotMesh(instanceLodShown(id), coarse) : nullptr;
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
		// the slot it draws, which the shape build set from the materials the shape was built with. The
		// materials of the view's instance are the edited ones, and those of a pick frame: the view draws
		// it in both passes, and the mesh draws each material in its own pass.
		entry.Instance.setBypassLODOpacityFlag(true);
		entry.Instance.setOpacity(true);
		entry.Instance.setTransparency(true);
		// The view draws the level it is told (setInstanceLod), the first alone at any distance by default: no polygon
		// budget gives that (beyond the distance where the last level asks for no triangles, a count is zero whatever the
		// budget). A level that is a coarse mesh is drawn as a mesh with the materials of its own node: the game draws it from
		// the coarse texture of the build, which the graphics folder does not have.
		entry.Instance.setCoarseMeshAsMesh(true);
		entry.Instance.setForcedLod(entry.Lod);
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
	m_TileStandIns.clear();
	m_TileStandInFiles.clear();
	m_LandscapeZones.clear();
	m_LandscapeBank.reset(bank ? new NL3D::CTileBank(*bank) : nullptr);
	createLandscape();
}

void CViewportCore::createLandscape()
{
	if (!m_Scene || !m_LandscapeBank || m_LandscapeModel)
		return;
	m_LandscapeLit = false;
	// the zones added below take the tile textures of the Textures switch as it is now (addLandscapeZone)
	m_LandscapeTextures = m_Options.Textures;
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
	if (m_LandscapeTextures != TexturesShown)
		makeTileStandIns(it->second.Patches);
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

void CViewportCore::applyLandscapeTextures()
{
	if (!m_LandscapeModel || m_Options.Textures == m_LandscapeTextures)
		return;
	// the landscape's textures of the tile files go first, then the stand-ins (the files' driver textures go with the
	// last of their textures), and the landscape is made again: its textures of the files find the stand-ins of the new
	// switch under their names, or none and read the files
	destroyLandscape();
	m_TileStandIns.clear();
	m_TileStandInFiles.clear();
	createLandscape();
}

void CViewportCore::makeTileStandIns(const std::vector<NL3D::CPatchInfo> &patches)
{
	if (!m_LandscapeBank || !m_Driver)
		return;
	const NL3D::CTileBank &bank = *m_LandscapeBank;
	// a zone may come between frames (a load, a zone shown again, the lighting of the zones): the context of this view
	m_Driver->activate();
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	const auto standIn = [&](const std::string &relative, bool additive) {
		if (relative.empty())
			return;
		// the name CLandscape::loadTile gives the texture of the file
		const std::string file = bank.getAbsPath() + relative;
		if (!m_TileStandInFiles.insert(file).second)
			return;
		NL3D::ITexture *texture = nullptr;
		if (additive)
		{
			// an additive tile adds nothing: the ground without the light of its textures
			texture = new CTileStandInTexture(CTileStandInTexture::Black, 1, 1, file);
		}
		else if (m_LandscapeTextures == TexturesOff)
		{
			texture = new CTileStandInTexture(CTileStandInTexture::White, 1, 1, file);
		}
		else
		{
			// the checker at the size of the tile's picture (its header alone); a file that cannot be read keeps its texture
			uint32 width = 0, height = 0;
			NLMISC::CIFile stream;
			if (!NLMISC::CFile::fileExists(file) || !stream.open(file))
				return;
			try
			{
				NLMISC::CBitmap::loadSize(stream, width, height);
			}
			catch (const NLMISC::Exception &)
			{
				return;
			}
			if (width == 0 || height == 0)
				return;
			texture = new CTileStandInTexture(CTileStandInTexture::Checker, width, height, file);
		}
		m_TileStandIns.push_back(texture);
		// in the driver before the landscape asks for the file
		driver->setupTexture(*texture);
	};
	for (const NL3D::CPatchInfo &patch : patches)
	{
		for (const NL3D::CTileElement &element : patch.Tiles)
		{
			for (uint layer = 0; layer < 3; ++layer)
			{
				const uint16 id = element.Tile[layer];
				if (id == NL_TILE_ELM_LAYER_EMPTY || (sint)id >= bank.getTileCount())
					continue;
				const NL3D::CTile *tile = bank.getTile(id);
				if (!tile)
					continue;
				standIn(tile->getRelativeFileName(NL3D::CTile::diffuse), false);
				standIn(tile->getRelativeFileName(NL3D::CTile::additive), true);
			}
		}
	}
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

void CViewportCore::reloadTexture(NL3D::ITexture &texture)
{
	if (!m_Driver)
		return;
	// a texture set up again with its touch and the request to make the shared texture again: the driver reads it from its file
	// into the texture every texture of its share name uses (without the request a texture of a share name the driver has is
	// only bound to it)
	m_Driver->activate();
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	texture.touch();
	bool uploaded = false;
	driver->setupTextureEx(texture, true, uploaded, true);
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
