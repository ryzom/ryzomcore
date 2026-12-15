/**
 * \file lighting.cpp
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

#include "viewport/lighting.h"

#include <nel/misc/common.h>

#include <algorithm>
#include <cmath>

namespace {

const float s_DegreesToRadians = (float)(NLMISC::Pi / 180.0);

/// The ambient of the Neutral Studio preset.
const NLMISC::CRGBA s_NeutralAmbient(64, 66, 72);

/// What a preset sets on one built-in light.
struct SPresetLight
{
	const char *Id;
	bool Enabled;
	NLMISC::CRGBA Ambient;
	NLMISC::CRGBA Diffuse;
	NLMISC::CRGBA Specular;
};

/// Colours of the game's continents (the Matis forest, lesfalaises.continent, LightEntityDay, Dusk
/// and Night; the dusk ambient has no blue there, which the sheet's format reads as 0).
const NLMISC::CRGBA s_DayAmbient(100, 100, 100);
const NLMISC::CRGBA s_DayDiffuse(255, 255, 255);
const NLMISC::CRGBA s_DaySpecular(255, 255, 255);
const NLMISC::CRGBA s_DuskAmbient(79, 46, 0);
const NLMISC::CRGBA s_DuskDiffuse(171, 106, 42);
const NLMISC::CRGBA s_DuskSpecular(243, 160, 78);
const NLMISC::CRGBA s_NightAmbient(40, 83, 107);
const NLMISC::CRGBA s_NightDiffuse(60, 100, 120);
const NLMISC::CRGBA s_NightSpecular(31, 87, 120);

NLMISC::CRGBA addClamped(const NLMISC::CRGBA &a, const NLMISC::CRGBA &b)
{
	return NLMISC::CRGBA((uint8)std::min(255, (int)a.R + (int)b.R), (uint8)std::min(255, (int)a.G + (int)b.G),
	    (uint8)std::min(255, (int)a.B + (int)b.B), 255);
}

bool sameRgb(const NLMISC::CRGBA &a, const NLMISC::CRGBA &b)
{
	return a.R == b.R && a.G == b.G && a.B == b.B;
}

/// The order in which directional lights compete for the sun: the world's first, as the game's sun
/// is the world's.
int sunPriority(TLightSet set)
{
	switch (set)
	{
	case LightSetScene:
		return 0;
	case LightSetFile:
		return 1;
	default:
		return 2;
	}
}

bool hasAttenuation(const SLight &light)
{
	return light.AttenuationEnd > 0.f;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Names

const char *lightSetName(TLightSet set)
{
	switch (set)
	{
	case LightSetScene:
		return "scene";
	case LightSetFile:
		return "file";
	default:
		return "view";
	}
}

bool lightSetFromName(const std::string &name, TLightSet &set)
{
	for (int i = 0; i < LightSetCount; ++i)
	{
		if (name == lightSetName((TLightSet)i))
		{
			set = (TLightSet)i;
			return true;
		}
	}
	return false;
}

const char *lightSetLabel(TLightSet set)
{
	switch (set)
	{
	case LightSetScene:
		return "Scene";
	case LightSetFile:
		return "File";
	default:
		return "View";
	}
}

const char *lightKindName(TLightKind kind)
{
	switch (kind)
	{
	case LightPoint:
		return "point";
	case LightSpot:
		return "spot";
	case LightAmbient:
		return "ambient";
	default:
		return "directional";
	}
}

const char *lightRoleName(TLightRole role)
{
	switch (role)
	{
	case RoleSun:
		return "sun";
	case RoleFarPoint:
		return "far_point";
	case RolePoint:
		return "point";
	case RoleSpot:
		return "spot";
	case RoleAmbientPoint:
		return "ambient_point";
	case RoleAmbient:
		return "ambient";
	case RoleLightmapOnly:
		return "lightmap_only";
	case RoleUndecoded:
		return "undecoded";
	default:
		return "off";
	}
}

const char *lightmapLightRule()
{
	return "The one light that reaches lightmapped surfaces: in the game a surface with a LightMap material takes its lightmaps and at most one "
	       "dynamic point light, the one flagged to reach lightmaps (the player's own light); the sun never reaches it, nor any other light. With "
	       "Lightmaps on the view does the same; with Lightmaps off it draws LightMap materials as Normal materials lit by the lights here.";
}

std::string lightmapLightNote(const SLight &light)
{
	if (!light.InfluencesLightmaps || light.Kind == LightPoint || light.Kind == LightSpot)
		return std::string();
	return light.Name + " is flagged to reach lightmaps, but it is " + (light.Kind == LightDirectional ? "a directional light" : "an ambient light")
	    + " here: in the game only a point light reaches lightmapped surfaces, so it reaches none.";
}

const char *lightRoleLabel(TLightRole role)
{
	switch (role)
	{
	case RoleSun:
		return "sun";
	case RoleFarPoint:
		return "far point";
	case RolePoint:
		return "point";
	case RoleSpot:
		return "spot";
	case RoleAmbientPoint:
	case RoleAmbient:
		return "ambient";
	case RoleLightmapOnly:
		return "lightmap only";
	case RoleUndecoded:
		return "not read";
	default:
		return "";
	}
}

// ---------------------------------------------------------------------------------------------
// SLight, SLighting

bool SLight::operator==(const SLight &other) const
{
	return Id == other.Id && Set == other.Set && Name == other.Name && Kind == other.Kind && Enabled == other.Enabled && sameRgb(Ambient, other.Ambient)
	    && sameRgb(Diffuse, other.Diffuse) && sameRgb(Specular, other.Specular) && Azimuth == other.Azimuth && Elevation == other.Elevation
	    && Distance == other.Distance && Position == other.Position && Direction == other.Direction && AttenuationBegin == other.AttenuationBegin
	    && AttenuationEnd == other.AttenuationEnd && SpotAngleBegin == other.SpotAngleBegin && SpotAngleEnd == other.SpotAngleEnd
	    && Realtime == other.Realtime && Sun == other.Sun && Decoded == other.Decoded && HandlesRead == other.HandlesRead && LightGroup == other.LightGroup
	    && AnimatedLight == other.AnimatedLight && Multiplier == other.Multiplier && Static == other.Static
	    && InfluencesLightmaps == other.InfluencesLightmaps && AtCamera == other.AtCamera && Note == other.Note && SceneNode == other.SceneNode
	    && HasTarget == other.HasTarget && Target == other.Target;
}

SLighting::SLighting()
    : Lights(builtinLights())
    , Ambient(s_NeutralAmbient)
{
}

SLight *SLighting::find(const std::string &id)
{
	const int index = indexOf(id);
	return index < 0 ? nullptr : &Lights[index];
}

const SLight *SLighting::find(const std::string &id) const
{
	const int index = indexOf(id);
	return index < 0 ? nullptr : &Lights[index];
}

int SLighting::indexOf(const std::string &id) const
{
	for (size_t i = 0; i < Lights.size(); ++i)
	{
		if (Lights[i].Id == id)
			return (int)i;
	}
	return -1;
}

TLightSetState SLighting::setState(TLightSet set) const
{
	uint count = 0, enabled = 0;
	for (const SLight &light : Lights)
	{
		if (light.Set != set || !light.Decoded)
			continue;
		++count;
		if (light.Enabled)
			++enabled;
	}
	if (count == 0)
		return SetEmpty;
	if (enabled == 0)
		return SetOff;
	return enabled == count ? SetOn : SetPartial;
}

void SLighting::setSetEnabled(TLightSet set, bool enabled)
{
	for (SLight &light : Lights)
	{
		// a light the decode could not read stays off: it has nothing to light with
		if (light.Set == set && light.Decoded)
			light.Enabled = enabled;
	}
}

std::vector<const SLight *> SLighting::lightsOf(TLightSet set) const
{
	std::vector<const SLight *> result;
	for (const SLight &light : Lights)
	{
		if (light.Set == set)
			result.push_back(&light);
	}
	return result;
}

void SLighting::setFileLights(const std::vector<SLight> &lights)
{
	std::vector<SLight> kept;
	for (const SLight &light : Lights)
	{
		if (light.Set != LightSetFile)
			kept.push_back(light);
	}
	for (size_t i = 0; i < lights.size(); ++i)
	{
		SLight light = lights[i];
		light.Set = LightSetFile;
		light.Id = NLMISC::toString("file.%u", (uint)i);
		if (!light.Decoded)
			light.Enabled = false;
		kept.push_back(light);
	}
	Lights.swap(kept);
}

bool SLighting::operator==(const SLighting &other) const
{
	return Lights == other.Lights && sameRgb(Ambient, other.Ambient) && LightsPerModel == other.LightsPerModel && Lightmaps == other.Lightmaps
	    && LightmapSettings == other.LightmapSettings;
}

const char *lightmapSettingsName(TLightmapSettings settings)
{
	return settings == LightmapSettingsFast ? "fast" : "project";
}

bool lightmapSettingsFromName(const std::string &name, TLightmapSettings &settings)
{
	for (int i = 0; i < LightmapSettingsCount; ++i)
	{
		if (name == lightmapSettingsName((TLightmapSettings)i))
		{
			settings = (TLightmapSettings)i;
			return true;
		}
	}
	return false;
}

const char *lightmapSettingsLabel(TLightmapSettings settings)
{
	return settings == LightmapSettingsFast ? "Fast" : "As the project builds them";
}

const char *lightmapSettingsTip(TLightmapSettings settings)
{
	if (settings == LightmapSettingsFast)
		return "Fast: the lightmapper's defaults (shadows, lumels of 0.25 m, no oversampling, lighting limit 0): hard shadows with unsmoothed edges, "
		       "quicker, for a first look at the lighting.";
	return "As the project builds them: the lightmap settings the build gives the project that exports this file (shadows, lumel size, oversampling, "
	       "lighting limit from its process.py), so that the view shows the lightmaps the export writes. Oversampling (8 calculates each lumel 64 "
	       "times) and the soft shadows of the directional lights (lighting limit 1: 8 rays where a hard shadow takes 1) can make an outdoor scene "
	       "take ten times as long or more; an interior lit by its lamps takes about as long as with Fast.";
}

std::vector<SLight> builtinLights()
{
	std::vector<SLight> lights;
	SLight key;
	key.Id = "view.key";
	key.Set = LightSetView;
	key.Name = "Key";
	key.Kind = LightDirectional;
	key.Enabled = true;
	key.Diffuse = NLMISC::CRGBA(255, 250, 240);
	key.Specular = NLMISC::CRGBA(255, 250, 240);
	key.Azimuth = 40.f;
	key.Elevation = 35.f;
	lights.push_back(key);

	SLight viewFill;
	viewFill.Id = "view.fill";
	viewFill.Set = LightSetView;
	viewFill.Name = "Fill";
	viewFill.Kind = LightPoint;
	viewFill.Enabled = true;
	viewFill.Diffuse = NLMISC::CRGBA(88, 96, 112);
	viewFill.Specular = NLMISC::CRGBA::Black;
	viewFill.Azimuth = -55.f;
	viewFill.Elevation = 10.f;
	viewFill.Distance = 3.f;
	lights.push_back(viewFill);

	// The head light: a point light at the camera, the one dynamic light that reaches lightmapped
	// surfaces, as the player's light in the game (which attenuates from 12 to 20 m)
	SLight camera;
	camera.Id = "view.camera";
	camera.Set = LightSetView;
	camera.Name = "Camera";
	camera.Kind = LightPoint;
	camera.Enabled = false;
	camera.Diffuse = NLMISC::CRGBA(255, 244, 228);
	camera.Specular = NLMISC::CRGBA::Black;
	camera.AttenuationBegin = 12.f;
	camera.AttenuationEnd = 20.f;
	camera.AtCamera = true;
	camera.InfluencesLightmaps = true;
	lights.push_back(camera);

	// The Scene set, for the three-quarter view the editor opens a model with (from -X, -Y, above):
	// the sun from the front left and above, the fill from the front right, the back light from
	// behind
	SLight sun;
	sun.Id = "scene.sun";
	sun.Set = LightSetScene;
	sun.Name = "Sun";
	sun.Kind = LightDirectional;
	sun.Enabled = false;
	sun.Diffuse = NLMISC::CRGBA(255, 246, 230);
	sun.Specular = NLMISC::CRGBA(255, 246, 230);
	sun.Azimuth = 190.f;
	sun.Elevation = 50.f;
	sun.Static = true;
	lights.push_back(sun);

	SLight sceneFill;
	sceneFill.Id = "scene.fill";
	sceneFill.Set = LightSetScene;
	sceneFill.Name = "Fill";
	sceneFill.Kind = LightPoint;
	sceneFill.Enabled = false;
	sceneFill.Diffuse = NLMISC::CRGBA(72, 82, 104);
	sceneFill.Specular = NLMISC::CRGBA::Black;
	sceneFill.Azimuth = 300.f;
	sceneFill.Elevation = 20.f;
	sceneFill.Distance = 3.f;
	sceneFill.Static = true;
	lights.push_back(sceneFill);

	SLight back;
	back.Id = "scene.back";
	back.Set = LightSetScene;
	back.Name = "Back";
	back.Kind = LightPoint;
	back.Enabled = false;
	back.Diffuse = NLMISC::CRGBA(190, 195, 210);
	back.Specular = NLMISC::CRGBA(190, 195, 210);
	back.Azimuth = 50.f;
	back.Elevation = 40.f;
	back.Distance = 3.f;
	back.Static = true;
	lights.push_back(back);
	return lights;
}

bool builtinLight(const std::string &id, SLight &light)
{
	const std::vector<SLight> lights = builtinLights();
	for (const SLight &candidate : lights)
	{
		if (candidate.Id == id)
		{
			light = candidate;
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------------------------------------
// Presets

const char *lightingPresetName(TLightingPreset preset)
{
	switch (preset)
	{
	case PresetDay:
		return "day";
	case PresetDusk:
		return "dusk";
	case PresetNight:
		return "night";
	case PresetFlat:
		return "flat";
	default:
		return "neutral";
	}
}

bool lightingPresetFromName(const std::string &name, TLightingPreset &preset)
{
	for (int i = 0; i < LightingPresetCount; ++i)
	{
		if (name == lightingPresetName((TLightingPreset)i))
		{
			preset = (TLightingPreset)i;
			return true;
		}
	}
	return false;
}

const char *lightingPresetLabel(TLightingPreset preset)
{
	switch (preset)
	{
	case PresetDay:
		return "Day";
	case PresetDusk:
		return "Dusk";
	case PresetNight:
		return "Night";
	case PresetFlat:
		return "Flat";
	default:
		return "Neutral Studio";
	}
}

void applyLightingPreset(SLighting &lighting, TLightingPreset preset)
{
	// every built-in light at its default colours and off, then what the preset turns on; the camera light is a
	// working light (the one that reaches lightmaps), not a part of a look: a preset leaves it as it is
	const std::vector<SLight> defaults = builtinLights();
	for (const SLight &base : defaults)
	{
		if (base.AtCamera)
			continue;
		SLight *light = lighting.find(base.Id);
		if (!light)
		{
			lighting.Lights.push_back(base);
			light = &lighting.Lights.back();
		}
		light->Enabled = false;
		light->Ambient = base.Ambient;
		light->Diffuse = base.Diffuse;
		light->Specular = base.Specular;
	}
	SLight *sun = lighting.find("scene.sun");
	switch (preset)
	{
	case PresetNeutralStudio:
		lighting.find("view.key")->Enabled = true;
		lighting.find("view.fill")->Enabled = true;
		lighting.Ambient = s_NeutralAmbient;
		break;
	case PresetDay:
		sun->Enabled = true;
		sun->Ambient = s_DayAmbient;
		sun->Diffuse = s_DayDiffuse;
		sun->Specular = s_DaySpecular;
		lighting.Ambient = NLMISC::CRGBA::Black;
		break;
	case PresetDusk:
		sun->Enabled = true;
		sun->Ambient = s_DuskAmbient;
		sun->Diffuse = s_DuskDiffuse;
		sun->Specular = s_DuskSpecular;
		lighting.Ambient = NLMISC::CRGBA::Black;
		break;
	case PresetNight:
		sun->Enabled = true;
		sun->Ambient = s_NightAmbient;
		sun->Diffuse = s_NightDiffuse;
		sun->Specular = s_NightSpecular;
		lighting.Ambient = NLMISC::CRGBA::Black;
		break;
	case PresetFlat:
		lighting.Ambient = NLMISC::CRGBA::White;
		break;
	default:
		break;
	}
}

int matchingLightingPreset(const SLighting &lighting)
{
	for (int i = 0; i < LightingPresetCount; ++i)
	{
		SLighting applied = lighting;
		applyLightingPreset(applied, (TLightingPreset)i);
		if (applied == lighting)
			return i;
	}
	return -1;
}

void resetLighting(SLighting &lighting)
{
	std::vector<SLight> files;
	for (const SLight &light : lighting.Lights)
	{
		if (light.Set == LightSetFile)
		{
			files.push_back(light);
			files.back().Enabled = light.Decoded;
		}
	}
	const bool lightmaps = lighting.Lightmaps;
	const TLightmapSettings settings = lighting.LightmapSettings;
	lighting = SLighting();
	lighting.Lightmaps = lightmaps;
	lighting.LightmapSettings = settings;
	lighting.Lights.insert(lighting.Lights.end(), files.begin(), files.end());
}

// ---------------------------------------------------------------------------------------------
// Realisation

uint SLightingFrame::pointLightModels() const
{
	uint count = 0;
	for (const SRealisedLight &light : Lights)
		count += light.isPointLightModel() ? 1 : 0;
	return count;
}

NLMISC::CVector viewLightToward(const NLMISC::CMatrix &camera, float azimuth, float elevation)
{
	const float a = azimuth * s_DegreesToRadians;
	const float e = elevation * s_DegreesToRadians;
	// in the axes of the camera (I right, J forward, K up): from behind the camera, turned to its left
	// by the azimuth, raised by the elevation
	NLMISC::CVector toward = camera.getI() * (-sinf(a) * cosf(e)) + camera.getJ() * (-cosf(a) * cosf(e)) + camera.getK() * sinf(e);
	toward.normalize();
	return toward;
}

NLMISC::CVector worldSunDirection(const SLighting &lighting, const SLightingFrame &frame)
{
	if (!frame.SunId.empty() && frame.SunId.compare(0, 5, "view.") != 0)
		return frame.SunDirection.normed();
	if (const SLight *scene = lighting.find("scene.sun"))
		return -sceneLightToward(scene->Azimuth, scene->Elevation).normed();
	return NLMISC::CVector(0.f, 0.f, -1.f);
}

NLMISC::CVector sceneLightToward(float azimuth, float elevation)
{
	const float a = azimuth * s_DegreesToRadians;
	const float e = elevation * s_DegreesToRadians;
	NLMISC::CVector toward(cosf(e) * cosf(a), cosf(e) * sinf(a), sinf(e));
	toward.normalize();
	return toward;
}

std::vector<TLightRole> lightRoles(const SLighting &lighting)
{
	std::vector<TLightRole> roles(lighting.Lights.size(), RoleOff);
	int sun = -1;
	for (size_t i = 0; i < lighting.Lights.size(); ++i)
	{
		const SLight &light = lighting.Lights[i];
		if (!light.Decoded)
		{
			roles[i] = RoleUndecoded;
			continue;
		}
		if (!light.Enabled)
			continue;
		if (!light.Realtime)
		{
			roles[i] = RoleLightmapOnly;
			continue;
		}
		switch (light.Kind)
		{
		case LightDirectional:
			roles[i] = RoleFarPoint;
			if (sun < 0 || sunPriority(light.Set) < sunPriority(lighting.Lights[sun].Set))
				sun = (int)i;
			break;
		case LightPoint:
			roles[i] = RolePoint;
			break;
		case LightSpot:
			roles[i] = RoleSpot;
			break;
		case LightAmbient:
			roles[i] = hasAttenuation(light) ? RoleAmbientPoint : RoleAmbient;
			break;
		default:
			break;
		}
	}
	if (sun >= 0)
		roles[sun] = RoleSun;
	return roles;
}

void realiseLighting(const SLighting &lighting, const SLightingSpace &space, SLightingFrame &frame)
{
	frame = SLightingFrame();
	const std::vector<TLightRole> roles = lightRoles(lighting);
	const float radius = std::max(space.SceneRadius, 0.001f);
	NLMISC::CRGBA ambient = lighting.Ambient;
	float farthest = 0.f;
	frame.Lights.resize(lighting.Lights.size());
	for (size_t i = 0; i < lighting.Lights.size(); ++i)
	{
		const SLight &light = lighting.Lights[i];
		SRealisedLight &out = frame.Lights[i];
		out.Id = light.Id;
		out.Role = roles[i];
		if (out.Role == RoleOff || out.Role == RoleLightmapOnly || out.Role == RoleUndecoded)
			continue;

		// where it comes from
		NLMISC::CVector toward;
		NLMISC::CVector position = light.Position;
		switch (light.Set)
		{
		case LightSetView:
			toward = viewLightToward(space.Camera, light.Azimuth, light.Elevation);
			position = light.AtCamera ? space.Camera.getPos() : space.Target + toward * (light.Distance * radius);
			break;
		case LightSetScene:
			toward = sceneLightToward(light.Azimuth, light.Elevation);
			position = space.SceneCentre + toward * (light.Distance * radius);
			break;
		default:
			toward = -light.Direction.normed();
			break;
		}

		switch (out.Role)
		{
		case RoleSun:
			frame.SunId = light.Id;
			frame.SunDirection = -toward;
			frame.SunDiffuse = light.Diffuse;
			frame.SunSpecular = light.Specular;
			ambient = addClamped(ambient, light.Ambient);
			break;
		case RoleFarPoint:
			out.Position = space.SceneCentre + toward * (FarDistance * radius);
			out.Direction = -toward;
			out.Diffuse = light.Diffuse;
			out.Specular = light.Specular;
			// the ambient of a directional light is the same everywhere: the scene's
			ambient = addClamped(ambient, light.Ambient);
			break;
		case RoleAmbient:
			ambient = addClamped(ambient, light.Ambient);
			break;
		case RolePoint:
		case RoleSpot:
		case RoleAmbientPoint:
			out.Position = position;
			out.Direction = light.Set == LightSetFile ? light.Direction.normed() : (light.AtCamera ? space.Camera.getJ() : -toward);
			out.InfluencesLightmaps = light.InfluencesLightmaps;
			out.Diffuse = light.Diffuse;
			out.Specular = light.Specular;
			out.AttenuationBegin = light.AttenuationBegin;
			out.AttenuationEnd = light.AttenuationEnd;
			out.SpotAngleBegin = light.SpotAngleBegin;
			out.SpotAngleEnd = light.SpotAngleEnd;
			if (hasAttenuation(light))
				out.Ambient = light.Ambient;
			else
				ambient = addClamped(ambient, light.Ambient);
			break;
		default:
			break;
		}
		// lights without attenuation reach as far as the lighting manager's radius for them
		if (out.isPointLightModel() && out.AttenuationEnd <= 0.f)
			farthest = std::max(farthest, (out.Position - space.SceneCentre).norm() + radius);
	}
	frame.SunAmbient = ambient;
	frame.LightsPerModel = std::max(1u, std::min(lighting.LightsPerModel, SLighting::MostLightsPerModel));
	// with room for models whose pivot lies off their geometry (the manager measures from the pivot)
	frame.NoAttenuationRadius = std::max(1000.f, farthest * 2.f);
}
