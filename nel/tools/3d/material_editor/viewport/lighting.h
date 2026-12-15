/**
 * \file lighting.h
 * \brief The lighting of the view as data: three sets of lights (view, scene, file), each light
 * switchable, a global ambient, the presets, and how the lights map onto the lighting of a NeL
 * scene.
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

#ifndef NL_MATERIAL_EDITOR_LIGHTING_H
#define NL_MATERIAL_EDITOR_LIGHTING_H

#include <nel/misc/types_nl.h>
#include <nel/misc/matrix.h>
#include <nel/misc/rgba.h>
#include <nel/misc/vector.h>

#include <string>
#include <vector>

/// The sets the lights of the view belong to.
enum TLightSet
{
	/// Attached to the camera: they keep their side of the model when the view turns.
	LightSetView = 0,
	/// Static in the world, placed around the model's bounding box (a three-point rig).
	LightSetScene,
	/// The lights stored in the open model.
	LightSetFile,
	LightSetCount
};

/// "view", "scene", "file" (settings, the control endpoint); false for another name.
const char *lightSetName(TLightSet set);
bool lightSetFromName(const std::string &name, TLightSet &set);
/// "View", "Scene", "File" (menus, the panel).
const char *lightSetLabel(TLightSet set);

enum TLightKind
{
	LightDirectional = 0,
	LightPoint,
	LightSpot,
	/// Ambient only: with attenuation radii a positioned light whose colour goes to the ambient term
	/// of what it reaches; without them a light of the whole scene.
	LightAmbient,
	LightKindCount
};

/// "directional", "point", "spot", "ambient".
const char *lightKindName(TLightKind kind);

/**
 * How a light reaches the NeL scene of the view (realiseLighting). A NeL scene lights a model with
 * one directional light, the sun, as driver light 0 (its ambient is the ambient of every model),
 * and with the point light models the lighting manager chooses for it: at most
 * UScene::getMaxLightContribution() of them per model (3 in the game), ordered by their influence
 * at the model's pivot; the light of the others is merged into the model's ambient (its ambient
 * term and a quarter of its diffuse one).
 */
enum TLightRole
{
	/// Switched off.
	RoleOff = 0,
	/// The scene's sun (UScene::setSunDiffuse and the others): the first directional light switched
	/// on, the Scene set first, then the File set, then the View set.
	RoleSun,
	/// A directional light switched on while another one is the sun: a point light model without
	/// attenuation, FarDistance scene radii away along its direction (its rays differ by at most
	/// 3 degrees across the model). It counts against the per-model limit like any point light.
	RoleFarPoint,
	/// A point light model.
	RolePoint,
	/// A spot light model.
	RoleSpot,
	/// An ambient-only point light model (CPointLight::AmbientLight).
	RoleAmbientPoint,
	/// An ambient light without position: its colour is added to the ambient of the sun.
	RoleAmbient,
	/// A light of the file that the game does not light dynamically (a .max light not exported as a
	/// realtime light, a directional light not marked as the sun): it takes part in lightmaps only.
	RoleLightmapOnly,
	/// A light of the file the lighting of the view does not read (SLight::Decoded false; SLight::Note says why): one
	/// whose parameters could not be read, and one checked for realtime and not for lightmaps, of which the handles of
	/// its helper alone are read (SLight::HandlesRead).
	RoleUndecoded
};

/// "off", "sun", "far_point", "point", "spot", "ambient_point", "ambient", "lightmap_only", "undecoded".
const char *lightRoleName(TLightRole role);

struct SLight;

/// What reaches a lightmapped surface in the engine, for the marker of the light that does
/// (SLight::InfluencesLightmaps): its lightmaps and at most one dynamic point light flagged to reach
/// lightmaps; the sun never does. Says how the view draws LightMap materials with the Lightmaps switch
/// off (their Normal stand-in) and on (their lightmaps and this light).
const char *lightmapLightRule();
/// For the marker of a light flagged to reach lightmaps that is no point light: that the game would let
/// it reach none as it is; empty for a point or spot light (the View camera light is a point light).
std::string lightmapLightNote(const SLight &light);
/// A few words for the panel: "sun", "far point", "point", ... ("" for off).
const char *lightRoleLabel(TLightRole role);

/// One light of the view.
struct SLight
{
	/// Stable: "view.key", "view.fill", "scene.sun", "scene.fill", "scene.back"; "file.<n>" for the
	/// lights of the file, in the order the file gives them.
	std::string Id;
	TLightSet Set = LightSetView;
	/// "Key", "Fill"...; the node name for a light of the file.
	std::string Name;
	TLightKind Kind = LightDirectional;
	bool Enabled = true;

	/// The colours of a NeL light. The ambient of a light without attenuation (a directional light,
	/// the lights of the View and Scene sets) is added to the ambient of the sun, which NeL gives every
	/// model; a light with attenuation keeps its ambient on its point light model.
	NLMISC::CRGBA Ambient = NLMISC::CRGBA::Black;
	NLMISC::CRGBA Diffuse = NLMISC::CRGBA::White;
	NLMISC::CRGBA Specular = NLMISC::CRGBA::White;

	/// The lights of the View and Scene sets: where the light comes from, in degrees. View set:
	/// from behind the camera turned toward its left by the azimuth, raised above the view direction
	/// by the elevation. Scene set: azimuth from +X toward +Y, elevation above the horizontal plane.
	float Azimuth = 0.f;
	float Elevation = 0.f;
	/// Their point lights: the distance from the centre, in radii of the scene's bounding sphere
	/// (View set: from the target the camera orbits; Scene set: from the centre of the scene's box).
	float Distance = 3.f;

	/// The lights of the file: position and direction in the space of the view (the direction a
	/// directional or spot light shines toward), as the file gives them. The position is that of the
	/// node also for a light the decode could not read (Decoded false).
	NLMISC::CVector Position = NLMISC::CVector::Null;
	NLMISC::CVector Direction = NLMISC::CVector(0.f, 0.f, -1.f);
	/// The lights of the file: the node of the scene the light is (NLMTLDOC::TSceneNodeId; 0 when the
	/// decode names none), and the node it looks at when it has a target, for the helpers the view draws
	/// on the light nodes (the Lights category of the view filter).
	uint32 SceneNode = 0;
	bool HasTarget = false;
	NLMISC::CVector Target = NLMISC::CVector::Null;

	/// Full light up to Begin, none beyond End, linear between (metres); both 0: no attenuation.
	float AttenuationBegin = 0.f;
	float AttenuationEnd = 0.f;
	/// Spot lights: half-angles in radians, full light inside Begin, none outside End.
	float SpotAngleBegin = 0.f;
	float SpotAngleEnd = 0.f;

	/// The game lights with it dynamically: always for the lights of the View and Scene sets and of
	/// a generic model; for a .max light its realtime export check.
	bool Realtime = true;
	/// A .max directional light marked as the sun of its instance group.
	bool Sun = false;
	/// The decode of the file gave the light's parameters; false for a light the file has but the
	/// decode cannot read (Note says why): it is listed, switched off, and lights nothing.
	bool Decoded = true;
	/// A light of the file the decode did not read whose kind, position, direction, radii and angles are known all the
	/// same, as an export of the file reads them (a .max light checked for realtime and not for lightmaps, which the
	/// instance group export writes): for the handles of the helper the view draws on it. The view lights nothing with
	/// it.
	bool HandlesRead = false;

	/// For the lightmap preview: the light group and the animated light name of its lightmap layer,
	/// the multiplier the lightmapper applies, whether the light can be baked (static in the world:
	/// the Scene and File sets), and whether it is the one dynamic light the engine lets reach
	/// lightmapped surfaces (the View camera light; point_light_model.h, setInfluenceLightMap), which
	/// the view gives the flag.
	uint32 LightGroup = 0;
	std::string AnimatedLight;
	float Multiplier = 1.f;
	bool Static = false;
	bool InfluencesLightmaps = false;
	/// A light of the View set placed at the camera itself (the head light of the View set): it has no
	/// azimuth, elevation or distance, and its attenuation radii are the user's.
	bool AtCamera = false;

	/// What the decode of the file could not give or what it assumed, one line; empty when nothing.
	std::string Note;

	bool builtin() const { return Set != LightSetFile; }
	bool operator==(const SLight &other) const;
	bool operator!=(const SLight &other) const { return !(*this == other); }
};

/// The state of a set as its check box shows it.
enum TLightSetState
{
	SetEmpty = 0,
	SetOff,
	SetPartial,
	SetOn
};

/// The settings the lightmap preview calculates with (SLighting::LightmapSettings).
enum TLightmapSettings
{
	/// As the project builds them: the lightmap options the shape process gives the lightmapper for the workspace project
	/// that exports the file (ShapeExportOpt* of its process.py), so that the view shows the lightmaps its export writes.
	LightmapSettingsProject = 0,
	/// The lightmapper's defaults (shape_lightmapper without options): quicker where the project oversamples or softens
	/// the shadows of the directional lights.
	LightmapSettingsFast,
	LightmapSettingsCount
};

/// "project", "fast"; false for another name.
const char *lightmapSettingsName(TLightmapSettings settings);
bool lightmapSettingsFromName(const std::string &name, TLightmapSettings &settings);
/// "As the project builds them", "Fast".
const char *lightmapSettingsLabel(TLightmapSettings settings);
/// What the settings show and cost, for the tooltips of the Lighting panel's list and of View > Lighting > Lightmap Settings.
const char *lightmapSettingsTip(TLightmapSettings settings);

/// The lighting of the view: the built-in lights (View and Scene sets), the lights of the open
/// model (File set), the global ambient and the engine's per-model limit.
struct SLighting
{
	/// The engine's default of MaxLightContribution, which the game keeps.
	static constexpr uint GameLightsPerModel = 3;
	/// The engine's most (NL3D_MAX_LIGHT_CONTRIBUTION).
	static constexpr uint MostLightsPerModel = 6;

	std::vector<SLight> Lights;
	/// The ambient of the scene, added to the ambient of the sun (the game's continents keep their
	/// ambient on the sun; this one stays when every light is off).
	NLMISC::CRGBA Ambient = NLMISC::CRGBA::Black;
	/// UScene::setMaxLightContribution: point lights a model takes before the rest is merged into
	/// its ambient.
	uint LightsPerModel = GameLightsPerModel;
	/// The Lightmaps switch: LightMap materials are drawn with lightmaps calculated in the background
	/// (lightmap_preview.h) instead of their Normal stand-in. Not a light: the presets and Reset keep it.
	bool Lightmaps = false;
	/// The settings of that calculation: the project's or the fast ones. Not a light either: the presets and Reset keep it.
	TLightmapSettings LightmapSettings = LightmapSettingsProject;

	/// The defaults: the built-in lights in their places with the Neutral Studio preset, no lights
	/// of a file.
	SLighting();

	SLight *find(const std::string &id);
	const SLight *find(const std::string &id) const;
	int indexOf(const std::string &id) const;
	TLightSetState setState(TLightSet set) const;
	/// Every light of a set on or off.
	void setSetEnabled(TLightSet set, bool enabled);
	/// The lights of a set, in order.
	std::vector<const SLight *> lightsOf(TLightSet set) const;
	/// Replaces the lights of the File set (their ids are made here: "file.<n>").
	void setFileLights(const std::vector<SLight> &lights);

	bool operator==(const SLighting &other) const;
	bool operator!=(const SLighting &other) const { return !(*this == other); }
};

/// The built-in lights at their defaults, in panel order: view.key, view.fill, view.camera,
/// scene.sun, scene.fill, scene.back.
std::vector<SLight> builtinLights();
/// The default of one built-in light; false for another id.
bool builtinLight(const std::string &id, SLight &light);

// ---------------------------------------------------------------------------------------------
// Presets: each sets the switches and the colours of every built-in light and the global ambient
// together; the places of the lights and the lights of the file stay as they are.

enum TLightingPreset
{
	/// The view's key and fill lights, a neutral ambient: the light follows the camera.
	PresetNeutralStudio = 0,
	/// The sun of the Scene set with the day balance of the game's continents (the Matis forest:
	/// a grey ambient, white diffuse and specular).
	PresetDay,
	/// The sun with the dusk balance of the continents (orange diffuse, warm specular).
	PresetDusk,
	/// The sun with the night balance of the continents (blue ambient and diffuse, faint specular).
	PresetNight,
	/// No light: the ambient alone, white, for judging unlit and self-illuminated materials.
	PresetFlat,
	LightingPresetCount
};

/// "neutral", "day", "dusk", "night", "flat"; false for another name.
const char *lightingPresetName(TLightingPreset preset);
bool lightingPresetFromName(const std::string &name, TLightingPreset &preset);
/// "Neutral Studio", "Day", "Dusk", "Night", "Flat".
const char *lightingPresetLabel(TLightingPreset preset);
/// The switches and colours of the built-in lights and the ambient of a preset. The View camera light is left as it
/// is: it is a working light (the one that reaches lightmapped surfaces), not a part of a look.
void applyLightingPreset(SLighting &lighting, TLightingPreset preset);
/// The preset whose switches and colours the lighting has, whatever the camera light; -1 when none.
int matchingLightingPreset(const SLighting &lighting);
/// Reset Lighting: the defaults, the camera light off among them; the lights of the file stay, switched on.
void resetLighting(SLighting &lighting);

// ---------------------------------------------------------------------------------------------
// Realisation: the lights as a NeL scene takes them, for one frame.

/// Where the lights of a frame are placed.
struct SLightingSpace
{
	/// The camera (I right, J forward, K up) and the target it orbits.
	NLMISC::CMatrix Camera;
	NLMISC::CVector Target = NLMISC::CVector::Null;
	/// The scene's bounding sphere.
	NLMISC::CVector SceneCentre = NLMISC::CVector::Null;
	float SceneRadius = 1.f;
};

/// One light as NeL gets it.
struct SRealisedLight
{
	std::string Id;
	TLightRole Role = RoleOff;
	/// Point light models (RoleFarPoint, RolePoint, RoleSpot, RoleAmbientPoint): their parameters in
	/// the world. Direction: the spot's.
	NLMISC::CVector Position = NLMISC::CVector::Null;
	NLMISC::CVector Direction = NLMISC::CVector(0.f, 0.f, -1.f);
	NLMISC::CRGBA Ambient = NLMISC::CRGBA::Black;
	NLMISC::CRGBA Diffuse = NLMISC::CRGBA::Black;
	NLMISC::CRGBA Specular = NLMISC::CRGBA::Black;
	float AttenuationBegin = 0.f;
	float AttenuationEnd = 0.f;
	float SpotAngleBegin = 0.f;
	float SpotAngleEnd = 0.f;
	/// The point light model is the one the engine lets reach lightmapped surfaces
	/// (UPointLight::setInfluenceLightMap).
	bool InfluencesLightmaps = false;

	bool isPointLightModel() const { return Role == RoleFarPoint || Role == RolePoint || Role == RoleSpot || Role == RoleAmbientPoint; }
};

/// The lighting of a NeL scene for one frame.
struct SLightingFrame
{
	/// The id of the light that is the sun; empty when none is (the sun is then black: no diffuse,
	/// no specular, its ambient stays).
	std::string SunId;
	NLMISC::CVector SunDirection = NLMISC::CVector(0.f, 0.f, -1.f);
	NLMISC::CRGBA SunAmbient = NLMISC::CRGBA::Black;
	NLMISC::CRGBA SunDiffuse = NLMISC::CRGBA::Black;
	NLMISC::CRGBA SunSpecular = NLMISC::CRGBA::Black;
	/// One per light of SLighting::Lights, in the same order.
	std::vector<SRealisedLight> Lights;
	/// UScene::setMaxLightContribution.
	uint LightsPerModel = SLighting::GameLightsPerModel;
	/// The radius the lighting manager gives lights without attenuation (1000 m in the engine), raised
	/// when the far point lights of a large scene would be farther from it.
	float NoAttenuationRadius = 1000.f;
	/// The number of point light models.
	uint pointLightModels() const;
};

/// The distance of a far point light from the centre of the scene, in scene radii.
const float FarDistance = 20.f;
/// The range of SLight::Distance.
const float MinLightDistance = 0.5f;
const float MaxLightDistance = 10.f;
/// The range of the attenuation radii of the View camera light, in metres.
const float MaxCameraLightRadius = 1000.f;

/// The direction toward a light of the View set, for a camera (unit length).
NLMISC::CVector viewLightToward(const NLMISC::CMatrix &camera, float azimuth, float elevation);
/// The direction toward a light of the Scene set (unit length).
NLMISC::CVector sceneLightToward(float azimuth, float elevation);

/// The roles of the lights (one per light, in order), without placing them.
std::vector<TLightRole> lightRoles(const SLighting &lighting);
/// The lights placed for a frame.
void realiseLighting(const SLighting &lighting, const SLightingSpace &space, SLightingFrame &frame);
/// The direction of the sun that stands in the world, for what is lit once rather than every frame (the landscape's
/// lighting, its lightmap preview): the scene's sun of a realised frame when it is a light of the Scene or the File set,
/// else the Sun of the Scene set, switched on or not; a light that turns with the camera never.
NLMISC::CVector worldSunDirection(const SLighting &lighting, const SLightingFrame &frame);

// ---------------------------------------------------------------------------------------------

/// What the engine made of the lights in the last frame drawn (CViewportCore::lightingReport).
struct SLightingReport
{
	/// A frame was drawn since the lighting changed.
	bool Valid = false;
	/// The models drawn that take dynamic light (lightable, in view).
	uint Models = 0;
	/// Of those, the models whose lights were too many: some light was merged into their ambient.
	uint ModelsMerging = 0;
	/// The per-model limit of the frame.
	uint LightsPerModel = SLighting::GameLightsPerModel;
	/// Per light of the lighting, in order: the number of models it lit (it was among the lights the
	/// engine chose for them, with a factor above zero).
	std::vector<uint> Reached;
	/// Per light, the number of models within its reach: whose pivot lies inside its attenuation end
	/// (inside the lighting manager's radius for a light without attenuation), which is where the
	/// engine looks for the lights of a model, and where its influence is above zero (a spot whose
	/// cone misses the pivot has none). In reach and not lit: merged into the model's ambient.
	std::vector<uint> InReach;
};

#endif // NL_MATERIAL_EDITOR_LIGHTING_H
