/**
 * \file viewport_core.h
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

#ifndef NL_MATERIAL_EDITOR_VIEWPORT_CORE_H
#define NL_MATERIAL_EDITOR_VIEWPORT_CORE_H

#include "viewport/helper_overlay.h"
#include "viewport/lighting.h"
#include "viewport/viewport_options.h"

#include <nel/misc/types_nl.h>
#include <nel/misc/aabbox.h>
#include <nel/misc/common.h>
#include <nel/misc/matrix.h>
#include <nel/misc/smart_ptr.h>

#include <nel/misc/time_nl.h>

#include <nel/3d/frustum.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/material.h>
#include <nel/3d/nav_mouse_listener.h>
#include <nel/3d/texture.h>
#include <nel/3d/u_instance.h>
#include <nel/3d/u_material.h>
#include <nel/3d/u_point_light.h>
#include <nel/3d/u_scene.h>
#include <nel/3d/vertex_buffer.h>

#include <nel/3d/zone.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace NLMISC {
class CBitmap;
}

namespace NL3D {
class CLandscape;
class CLandscapeModel;
class CTileBank;
class IShape;
class UDriver;
class UScene;
}

/**
 * The scene API the later stages use (load a model: clear, add one instance per node, frameAll;
 * a material edit: instance(id) and its materials) works before the driver exists: instances added
 * then are created when init() succeeds. The driver is created by init() for a native window the
 * caller owns and keeps alive until release().
 *
 * Navigation is NL3D::CNavMouseListener with the Zone Painter's bindings; the caller feeds it
 * events (see CNavInput). Its scale (closest framing, closest approach) follows the size of the
 * scene, so a model of a few centimetres frames as well as a building.
 *
 * Lighting (lighting.h) is the scene's own: the lighting system is on, the global ambient black as
 * in the game, the sun and the point light models set from the lights before every frame
 * (realiseLighting with the camera of that frame, so the lights of the View set follow it). After
 * the frame lightingReport() tells which point lights the engine gave each model drawn.
 *
 * Every frame animates the scene with the real time; the kinds of animation it moves are named by
 * setAnimateFlags (a flare fades in in a still view, a particle system runs, what else moves by itself waits for Play).
 */
class CViewportCore
{
public:
	CViewportCore();
	~CViewportCore();

	/// Creates the driver for `window` (device pixels). False with the reason, the driver and the
	/// remedy in `error`; nothing is kept then.
	bool init(TViewportDriver driver, nlWindow window, uint32 width, uint32 height, std::string &error);
	/// The diagnostic options (NL3D::IDriver::TDiagnostic bits) that init() gives the driver before its display is
	/// set, for tests and timings; none by default. An option the driver does not have is said in the log.
	void setDriverDiagnostics(uint32 diagnostics) { m_DriverDiagnostics = diagnostics; }
	/// Deletes the scene and the driver; the instances are kept and come back with the next init().
	void release();
	bool isReady() const { return m_Scene != nullptr; }
	TViewportDriver driverType() const { return m_DriverType; }
	NL3D::UDriver *driver() const { return m_Driver; }
	NL3D::UScene *scene() const { return m_Scene; }

	/// The size of the native window in device pixels.
	void resize(uint32 width, uint32 height);
	uint32 width() const { return m_Width; }
	uint32 height() const { return m_Height; }

	/// Draws one frame. With swap false the frame stays in the back buffer for readBack(). False when
	/// nothing could be drawn (no driver, a window without area, a lost device). overlay false leaves the
	/// overlays out (setOverlay): a picture of the scene alone.
	bool render(bool swap = true, bool overlay = true);
	/// The back buffer, top row first: call after render(false).
	void readBack(NLMISC::CBitmap &bitmap);
	/// A picture of the scene for the thumbnail of a file, width x height pixels, top row first (RGBA): drawn off the
	/// screen (twice the size, each 2 x 2 pixels averaged), from the camera of the view with the frustum of the picture's
	/// shape, at the time of the last frame, as the view shows the surfaces, without the grid, the helpers, the selection
	/// outline or the overlay. Nothing of the view changes (camera, selection, what is shown, the time of the next frame).
	/// False with the reason when there is no driver, the device is lost, or the driver cannot draw into a target of
	/// that size.
	bool renderThumbnail(uint32 width, uint32 height, NLMISC::CBitmap &image, std::string &error);

	// --- navigation
	NL3D::CNavMouseListener &navigation() { return m_Navigation; }
	const NL3D::CFrustum &frustum() const { return m_Frustum; }
	/// The three-quarter view of the Zone Painter on the whole scene; clears nothing of the view history.
	void resetView();
	/// The camera and the target of that view, without placing them (the home view of the navigation cube).
	void homeView(NLMISC::CMatrix &camera, NLMISC::CVector &target) const;
	/// Frames the whole scene (Z), keeping the view direction; a view history step.
	void frameAll();
	/// Frames a box (a selection), keeping the view direction; a view history step.
	void frameBox(const NLMISC::CAABBox &box);
	/// The box of everything in the scene; false when the scene is empty.
	bool sceneBounds(NLMISC::CAABBox &box) const;
	/// The box of some instances (a multi-LOD shape by its first level); false when none of them is there.
	bool instanceBounds(const std::vector<uint32> &ids, NLMISC::CAABBox &box) const;
	/// Recomputes the projection from the window size and the scene; render() does it every frame.
	void updateFrustum();

	// --- scene
	/// Removes every instance, the test object included.
	void clear();
	/// Shows `shape` at `matrix`. The viewport takes the shape (it is reference counted) and keeps it
	/// in the driver's shape bank under a name of its own while an instance uses it. Returns the id.
	uint32 addInstance(NL3D::IShape *shape, const NLMISC::CMatrix &matrix);
	bool removeInstance(uint32 id);
	/// The instance of an id; empty before init() or for an unknown id.
	NL3D::UInstance instance(uint32 id) const;
	/// Hides or shows an instance; it stays so when the driver comes again (init).
	void setInstanceVisible(uint32 id, bool visible);
	/// Whether sceneBounds counts an instance (Frame All, the first view of a scene): by default it does, shown or
	/// hidden. What stands in for something drawn another way stays counted; what the view leaves out is not.
	void setInstanceFramed(uint32 id, bool framed);
	/// The slot of a multi-LOD instance the view draws: that slot alone, without a blend and at the detail it begins with, whatever
	/// the distance (a slot beyond the last is the last); -1: the engine's choice, the levels and blends of the distance of the camera
	/// (setLodByDistance). 0, the first level, is what an instance starts with. No effect on another kind of instance; kept when
	/// the driver comes again.
	void setInstanceLod(uint32 id, sint slot);
	/// The slot told by setInstanceLod; 0 for an unknown id.
	sint instanceLod(uint32 id) const;
	/// Whether the instance shows a multi-LOD shape.
	bool instanceIsMultiLod(uint32 id) const;
	/// How many slots the multi-LOD shape of the instance has; 0 for an instance that shows none.
	uint instanceLodCount(uint32 id) const;
	/// The slot the instance draws: the one it is told (at most the last of its shape), else the one the last frame chose; 0 before a
	/// frame and for an instance that is no multi-LOD shape.
	uint instanceLodShown(uint32 id) const;
	/// The scene's polygon balancing off, so that a multi-LOD instance that is not told a slot draws the levels the game chooses by
	/// the distance of the camera; on (the default), the budget of the view's load balancing group, which no model reaches.
	void setLodByDistance(bool byDistance);
	bool lodByDistance() const { return m_LodByDistance; }
	/// The shape of an id; null for an unknown id.
	NL3D::IShape *shape(uint32 id) const;
	std::vector<uint32> instanceIds() const;
	/// The sphere shown while nothing is loaded.
	void setTestObjectVisible(bool visible);
	bool testObjectVisible() const { return m_TestObjectId != 0; }

	// --- landscape
	/// The tile bank the landscape draws its zones with (copied); null removes the landscape and its zones. The
	/// landscape is NL3D::CLandscape as the Zone Painter draws it: every tile near (its own textures; no far
	/// bank is needed), the additive tiles and the tile noise on. It stays when the driver comes again (init);
	/// clear() removes it.
	void setLandscapeBank(const NL3D::CTileBank *bank);
	bool hasLandscape() const { return m_LandscapeBank != nullptr; }
	/// A zone of the landscape under a view id of its own (zone_view.h: buildViewZone); replaces the zone of
	/// that id. Nothing without a bank.
	void setLandscapeZone(uint16 id, const std::vector<NL3D::CPatchInfo> &patches, sint32 exportId);
	void removeLandscapeZone(uint16 id);
	/// The patches of a zone of the landscape (the lightmap preview's lumels in them); null for an unknown id.
	const std::vector<NL3D::CPatchInfo> *landscapeZonePatches(uint16 id) const;
	/// Draws a zone or not (it stays in the landscape's list).
	void setLandscapeZoneVisible(uint16 id, bool visible);
	/// The landscape drawn at all or not (a pick frame leaves it out).
	void setLandscapeVisible(bool visible);
	/// The landscape of the scene; null without a bank or a driver. It is made again at the frame after a change of the
	/// Textures switch (applyLandscapeTextures): a pointer to it is good until then.
	NL3D::CLandscape *landscape() const;
	/// How the landscape is lit before each frame from the sun of the lighting (the scene's directional light 0):
	/// dynamic, its lumels computed from the sun's direction (CLandscape's automatic lighting, which casts no
	/// shadow), or static, the lumels its zones hold (the zone lighter's, the lightmap preview); both through the
	/// static light of the sun's diffuse and ambient colours. The point light models of the scene light it
	/// dynamically either way (CLandscape::computeDynamicLighting).
	void setLandscapeStaticLighting(bool lumels);
	bool landscapeStaticLighting() const { return m_LandscapeStaticLighting; }
	/// The times the landscape's lighting was computed again (a change of the sun, of the mode; the tests).
	uint landscapeRelights() const { return m_LandscapeRelights; }
	/// The stand-ins of the tile textures the landscape draws in Checker and Textures Off (CTileStandInTexture), one per file
	/// of a tile its zones use; none with the textures shown.
	const std::vector<NLMISC::CSmartPtr<NL3D::ITexture>> &tileStandIns() const { return m_TileStandIns; }

	// --- view options
	void setOptions(const SViewportOptions &options) { m_Options = options; }
	const SViewportOptions &options() const { return m_Options; }
	/// The instances the selection outline goes around (SViewportOptions::Outline): their silhouette as the view draws them,
	/// all of them together, over everything else; a hidden instance has none. standIns are instances the view keeps hidden
	/// whose silhouette is that of what the scene draws in their place (the mesh of a landscape zone's patches): they are
	/// drawn into the outline's coverage alone.
	void setOutlinedInstances(const std::vector<uint32> &ids, const std::vector<uint32> &standIns = std::vector<uint32>())
	{
		m_Outlined = ids;
		m_OutlineStandIns = standIns;
	}
	const std::vector<uint32> &outlinedInstances() const { return m_Outlined; }
	const std::vector<uint32> &outlineStandIns() const { return m_OutlineStandIns; }
	/// The display scale of the view (device pixels per pixel): the outline keeps its thickness on the screen.
	void setDisplayScale(float scale) { m_DisplayScale = scale > 0.f ? scale : 1.f; }
	float displayScale() const { return m_DisplayScale; }
	/// The pictures drawn over the frame, last, by render with overlay, in this order: the box of the navigation cube and the
	/// axes in the corner of the view.
	enum TOverlay
	{
		OverlayCube = 0,
		OverlayAxes,
		OverlayCount
	};
	/// A picture drawn over the frame, last, by render with overlay: rows from the top of RGBA bytes premultiplied by their
	/// alpha (stride bytes a row), its top left corner at left, top in device pixels of the view, texel for pixel. It is kept
	/// when the driver comes again (init).
	void setOverlay(TOverlay overlay, const uint8 *rgba, uint32 width, uint32 height, uint32 stride, sint32 left, sint32 top);
	void clearOverlay(TOverlay overlay);
	bool hasOverlay(TOverlay overlay) const { return m_Overlays[overlay].Width != 0 && m_Overlays[overlay].Height != 0; }
	/// Whether a picture of any kind is drawn over the frame.
	bool hasOverlay() const;
	/// The helpers the view draws over the scene for the nodes that are no shapes (helper_overlay.h): those of the
	/// document (its PACS primitives; the scene binding gives them) and those of the lights of the file, which are
	/// made here from the lighting (setLighting). They are drawn after the scene and before the selection outline,
	/// are no instances of the scene, and are in every picture of the view but a pick frame (setHelpersEnabled). The
	/// kinds drawn, the hidden and the selected ones are set on helpers() (the scene binding does).
	void setDocumentHelpers(const std::vector<SViewHelper> &helpers);
	CHelperOverlay &helpers() { return m_Helpers; }
	const CHelperOverlay &helpers() const { return m_Helpers; }
	/// What the last frame of the view drew of them (a pick frame, which draws none, leaves it).
	const CHelperOverlay::SCounts &helpersDrawn() const { return m_HelpersDrawn; }
	/// The helper at a pixel of the view (top row 0), as the view would draw the helpers now: with the camera, the kinds
	/// shown and the hidden ones of now, not those of the last frame. 0 when none.
	quint32 pickHelper(int x, int y);
	/// Off for a frame that is no picture of the view (a pick frame draws codes).
	void setHelpersEnabled(bool enabled) { m_HelpersEnabled = enabled; }
	/// The colour of the selection outline (the colour of the flash of the selection) and its thickness in device pixels.
	static NLMISC::CRGBA outlineColour();
	float outlineThickness() const;
	/// The colour of the edges of the triangles: over the surfaces, or alone on a background (lighter than a dark one,
	/// darker than a light one).
	static NLMISC::CRGBA wireColour(const NLMISC::CRGBA &background, bool overSurfaces);
	/// What the last frame drew of the display options: the instances it outlined, and why it could not (empty when it could).
	uint outlinedInLastFrame() const { return m_OutlinedDrawn; }
	/// The lines of the landscape's tessellation the last wireframe drew (the tests).
	uint landscapeLinesInLastFrame() const { return m_LandscapeLines; }
	const std::string &outlineProblem() const { return m_OutlineProblem; }
	/// The grid of SViewportOptions::Grid, in the plane z = 0 and drawn after the opaque part of the scene (the
	/// scene hides it where it is in front): a power of ten as the step that gives 10 to 100 cells across the
	/// scene, a brighter line every ten steps and on the axes, around the scene's centre and one and a half scene
	/// radius beyond it on each side; lines lines each way. The lines fade into the background from the scene's
	/// radius to the end of the grid (gridFade).
	void gridLayout(float &step, NLMISC::CVector &centre, float &halfExtent, uint &lines) const;
	/// The colours of the lines on a background: lighter than a dark one, darker than a light one; a minor line,
	/// a line every ten steps, an axis.
	static void gridColours(const NLMISC::CRGBA &background, NLMISC::CRGBA &minor, NLMISC::CRGBA &major, NLMISC::CRGBA &axis);
	/// How much a point of the grid at a distance from its centre has faded into the background: 0 within the
	/// scene's radius, 1 at the end of the grid.
	float gridFade(float distance) const;
	/// The lights; they are set into the scene before each frame (nothing is rebuilt).
	void setLighting(const SLighting &lighting);
	const SLighting &lighting() const { return m_Lighting; }
	/// The lights as the last frame placed them (the camera and the scene of that frame).
	const SLightingFrame &lightingFrame() const { return m_LightingFrame; }
	/// What the engine made of them in the last frame drawn; not valid before a frame after a change.
	const SLightingReport &lightingReport() const { return m_LightingReport; }
	/// Where the lights are placed for the current camera and scene.
	SLightingSpace lightingSpace() const;
	/// The colours of the light groups of lightmapped instances (CScene::setLightGroupColor), set before
	/// every frame: the lightmap preview switches and tints its layers with them (a black one is not drawn).
	void setLightGroupColors(const std::vector<NLMISC::CRGBA> &colours);
	const std::vector<NLMISC::CRGBA> &lightGroupColors() const { return m_LightGroupColors; }
	/// The lightmaps a material of this view's driver draws at once: Direct3D 4 (its lightmap effects
	/// take 1 to 4), OpenGL and OpenGL 3 256 (NL3D_DRV_MAX_LIGHTMAP).
	uint lightmapsPerMaterial() const;
	/// Reads a texture again into the driver's texture it shares with every texture of its share name (its file changed on
	/// disk): those that use it show the new picture at the next frame, the instances and the samples drawn with this driver.
	/// Nothing without a driver.
	void reloadTexture(NL3D::ITexture &texture);
	/// Texture set (multi bitmap) 0..7 on every instance, and on the ones added later.
	void selectTextureSet(uint index);
	uint textureSet() const { return m_TextureSet; }
	/// The kinds of animation that move when nothing plays (NL3D::UScene::TAnimateFlag): those that answer what the
	/// view shows rather than move by themselves, a flare that fades in as it comes into view, a shadow as its caster
	/// comes near; and the particle systems, which run whenever the view draws them, played or not, so that the splash
	/// at the foot of a waterfall is seen with the material of the waterfall as it is edited.
	static constexpr uint32 StillKinds = NL3D::UScene::AnimateFlares | NL3D::UScene::AnimateShadowFades | NL3D::UScene::AnimateParticles;
	/// The kinds of animation the scene's time moves (NL3D::UScene::TAnimateFlag). Every frame animates the scene with
	/// the real time: the kinds left out stand still, and go on from there when they are named again. StillKinds by
	/// default; what plays sets them (CSceneBinding).
	void setAnimateFlags(uint32 flags) { m_AnimateFlags = flags; }
	uint32 animateFlags() const { return m_AnimateFlags; }
	/// The most a frame moves the scene's time, in seconds: after a while the view did not draw (hidden, minimized,
	/// behind a dialog) what moves goes on from where it stood, a particle system or a trail does not leap by all of
	/// that time at once.
	static constexpr double MaxFrameSeconds = 0.25;

private:
	/// What a material of the outline's coverage depends on: when a material of the instance changes any of it, its
	/// coverage material is made again.
	struct SCoverageKey
	{
		const NL3D::ITexture *Textures[NL3D::IDRV_MAT_MAXTEXTURES];
		uint32 Flags = 0;
		uint32 Shader = 0;
		uint32 SrcBlend = 0;
		uint32 DstBlend = 0;
		float Threshold = 0.f;
		uint8 ColorAlpha = 0;
		uint8 DiffuseAlpha = 0;
		SCoverageKey();
		explicit SCoverageKey(const NL3D::CMaterial &material);
		bool operator==(const SCoverageKey &other) const;
	};

	struct SInstance
	{
		NLMISC::CSmartPtr<NL3D::IShape> Shape;
		NLMISC::CMatrix Matrix;
		std::string BankName;
		NL3D::UInstance Instance;
		bool Hidden = false;
		bool Framed = true;
		/// The slot of a multi-LOD shape it draws (setInstanceLod), -1: the engine's choice.
		sint Lod = 0;
		/// The materials of the wireframe, one per material of the instance (drawWireframe), and the texture they were made with.
		std::vector<NL3D::CMaterial> Wire;
		NL3D::ITexture *WireTexture = nullptr;
		/// The materials of the outline's coverage (drawOutline): the instance's own, alpha tested where they blend by their
		/// alpha, and what each was made from.
		std::vector<NL3D::CMaterial> Coverage;
		std::vector<SCoverageKey> CoverageKeys;
	};

	bool createInstance(SInstance &entry);
	void destroyInstance(SInstance &entry);
	/// The name of a shape in the scene's shape bank: one per shape object, whatever its instances.
	std::string bankName(NL3D::IShape *shape);
	/// The shapes no instance shows any more leave the bank once it holds their last reference (the
	/// bank caches a shape only when its instance goes with that reference, and the view keeps its own
	/// while it deletes the instance: without this they would stay in the bank with their textures).
	void releaseRetiredShapes();
	void updateScale();
	void applyLights();
	void releaseLights();
	void updateLightingReport();
	/// Tells the driver the size of a window it did not create.
	void notifyDriverSize();
	void drawGrid();
	/// The scene once, with the grid after its opaque part when asked.
	void renderScene(bool grid);
	/// The projection of the view for a picture of that aspect (width over height), around the scene seen from the camera
	/// (and the grid, when it is drawn: withGrid).
	void frustumFor(float aspect, bool withGrid, NL3D::CFrustum &frustum) const;
	/// The edges of the triangles of the scene as the shapes draw them: the scene again with the driver's line mode, every mesh
	/// instance shown with a flat material of the wire colour in place of each of its materials (swapped for the drawing, so
	/// that the values its animations write stay in its own); alone from both sides of every face, over the surfaces from the
	/// sides the surfaces draw and nearer by a part of their distance to the eye (the view's perspective frustum made larger
	/// by it), so that the edges of a triangle win over the triangle.
	void drawWireframe(bool overSurfaces);
	/// The landscape's tessellation as it is drawn now (its leaves, CLandscape::getTessellationLeaves), as lines of a colour
	/// with the camera of the scene as it is set (the wireframe's frustum); the number of lines.
	uint drawLandscapeLines(const NLMISC::CRGBA &colour);
	/// The landscape drawn alone without its colours, so that its tessellation follows the camera (a refine) for a frame that
	/// does not draw its surfaces (the wireframe alone); the depth it wrote is cleared.
	void refineLandscapeAlone();
	void updateWireMaterials(SInstance &entry, const std::vector<NL3D::CMaterial> &own, bool bothSides);
	/// The materials of the outline's coverage of an instance from its own (SInstance::Coverage): made again when one of them
	/// changes what the coverage depends on (makeCoverageMaterials), the texture matrix of the first stage taken every frame.
	static void updateCoverageMaterials(SInstance &entry, const std::vector<NL3D::CMaterial> &own);
	static void makeCoverageMaterials(SInstance &entry, const std::vector<NL3D::CMaterial> &own);
	/// The selection outline: the coverage of the outlined instances in the stencil of a render target of the view's size (the
	/// others hidden for that drawing, the colours not written), made a mask there, and the ring around the mask drawn over
	/// the frame. The number of instances outlined.
	uint drawOutline();
	/// A quad over the whole target with four sets of texture coordinates: the mask's at the pixel offsets of stages 0 to 2,
	/// and at the pixel itself on stage 3.
	void drawMaskQuad(NL3D::CMaterial &material, const float offsets[3][2]);
	struct SOverlay;
	/// The overlays over the frame (setOverlay), in their order, each blended by its alpha.
	void drawOverlays();
	void drawOverlay(SOverlay &overlay);
	/// The helpers of the document and of the lights of the file, given to m_Helpers.
	void updateHelpers();
	/// Builds the lines and the icons of the helpers for the camera as it is; false when there is no helper.
	bool buildHelpers();
	/// Builds the helpers for the camera of the frame and draws them.
	void drawHelpers();
	/// The landscape model in the scene, made with the scene or the bank, its visible zones added.
	void createLandscape();
	void destroyLandscape();
	void addLandscapeZone(uint16 id);
	/// The sun of the frame into the landscape, its lighting computed again when it changed.
	void updateLandscapeLighting();
	/// The landscape made again with the tile textures of the Textures switch, when the switch changed since it was made.
	void applyLandscapeTextures();
	/// The stand-ins of the tile textures of patches, for the Textures switch the landscape is made with, set up in the driver
	/// before the landscape takes the textures of those files.
	void makeTileStandIns(const std::vector<NL3D::CPatchInfo> &patches);

	NL3D::UDriver *m_Driver;
	NL3D::UScene *m_Scene;
	nlWindow m_Window;
	TViewportDriver m_DriverType;
	/// The diagnostic options the driver is given (setDriverDiagnostics).
	uint32 m_DriverDiagnostics = 0;
	uint32 m_Width;
	uint32 m_Height;

	NL3D::CNavMouseListener m_Navigation;
	NL3D::CFrustum m_Frustum;
	NLMISC::CVector m_SceneCentre;
	float m_SceneRadius;
	bool m_ViewPlaced;

	std::map<uint32, SInstance> m_Instances;
	bool m_LodByDistance = false;
	/// The bank name of each shape object in the bank, and the names whose shape no instance shows.
	std::map<NL3D::IShape *, std::string> m_BankNames;
	std::vector<std::string> m_Retired;
	uint32 m_NextBankName = 1;
	uint32 m_NextId;
	uint32 m_TestObjectId;

	struct SLandscapeZone
	{
		std::vector<NL3D::CPatchInfo> Patches;
		sint32 ExportId = 0;
		bool Visible = true;
	};
	std::unique_ptr<NL3D::CTileBank> m_LandscapeBank;
	std::map<uint16, SLandscapeZone> m_LandscapeZones;
	NL3D::CLandscapeModel *m_LandscapeModel = nullptr;
	bool m_LandscapeVisible = true;
	bool m_LandscapeStaticLighting = false;
	/// The lighting the landscape was computed with.
	bool m_LandscapeLit = false;
	bool m_LandscapeLitStatic = false;
	NLMISC::CVector m_LandscapeLitDirection;
	NLMISC::CRGBA m_LandscapeLitDiffuse;
	NLMISC::CRGBA m_LandscapeLitAmbient;
	uint m_LandscapeRelights = 0;
	/// The Textures switch the landscape was made with, and the stand-ins of its tile textures then.
	TTextureMode m_LandscapeTextures = TexturesShown;
	std::vector<NLMISC::CSmartPtr<NL3D::ITexture>> m_TileStandIns;
	std::set<std::string> m_TileStandInFiles;

	SViewportOptions m_Options;
	SLighting m_Lighting;
	SLightingFrame m_LightingFrame;
	SLightingReport m_LightingReport;
	/// The point light models of the scene, by light id.
	std::map<std::string, NL3D::UPointLight> m_PointLights;
	std::vector<NLMISC::CRGBA> m_LightGroupColors;
	uint m_TextureSet;
	uint32 m_AnimateFlags = StillKinds;
	/// The time the scene is animated with, in seconds, and the real time of the frame before
	double m_SceneTime = 0.0;
	NLMISC::TTicks m_LastFrameTicks = 0;
	/// The material of the grid's lines (with the driver)
	NL3D::UMaterial m_GridMaterial;
	/// The lines of the grid, a segment per step with the colours of their fade, made again when the layout or the
	/// background changes (one draw for the whole grid).
	NL3D::CVertexBuffer m_GridVertices;
	NL3D::CIndexBuffer m_GridIndices;
	uint32 m_GridSegments = 0;
	float m_GridStep = 0.f;
	float m_GridHalf = 0.f;
	float m_GridRadius = 0.f;
	NLMISC::CVector m_GridCentre;
	NLMISC::CRGBA m_GridBackground;
	void buildGrid();

	/// The display options: the outlined instances, the display scale, the wire colour's texel, the materials and the quad of
	/// the outline passes, what the last frame outlined.
	std::vector<uint32> m_Outlined;
	std::vector<uint32> m_OutlineStandIns;
	float m_DisplayScale = 1.f;
	NLMISC::CSmartPtr<NL3D::ITexture> m_WireTexture;
	NLMISC::CRGBA m_WireTextureColour;
	NL3D::CMaterial m_MaskMaterial;
	NL3D::CMaterial m_RingMaterial;
	NL3D::CVertexBuffer m_QuadVertices;
	/// The lines of the landscape's tessellation in the wireframe.
	NL3D::CVertexBuffer m_LandscapeLineVertices;
	NL3D::CMaterial m_LandscapeLineMaterial;
	uint m_LandscapeLines = 0;
	uint m_OutlinedDrawn = 0;
	std::string m_OutlineProblem;

	/// An overlay: its picture in a texture of a power of two on each side (the picture at its top left), its size and place,
	/// the texture made from it (with the driver; it reads the pixels where they are) and whether the picture changed since
	/// it was taken.
	struct SOverlay
	{
		std::vector<uint8> Pixels;
		uint32 Width = 0;
		uint32 Height = 0;
		uint32 TextureSize = 0;
		sint32 Left = 0;
		sint32 Top = 0;
		NLMISC::CSmartPtr<NL3D::ITexture> Texture;
		bool Changed = false;
		NL3D::CMaterial Material;
		NL3D::CVertexBuffer Vertices;
	};
	SOverlay m_Overlays[OverlayCount];

	/// The helpers: what draws them, those the document gave, whether a frame draws them and what the last drew.
	CHelperOverlay m_Helpers;
	std::vector<SViewHelper> m_DocumentHelpers;
	bool m_HelpersEnabled = true;
	CHelperOverlay::SCounts m_HelpersDrawn;
};

#endif // NL_MATERIAL_EDITOR_VIEWPORT_CORE_H
