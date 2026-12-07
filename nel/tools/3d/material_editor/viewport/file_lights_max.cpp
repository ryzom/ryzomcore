/**
 * \file file_lights_max.cpp
 * \brief The lights of a .max scene, for the File set of the view's lighting: decoded through what
 * the shape exporter's code compiled into the editor offers today.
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

#include "viewport/file_lights_max.h"

#include "doc/backend_max.h"
#include "doc/document.h"

#include <nel/misc/common.h>
#include <nel/3d/lightmap_scene.h>

CMaxFileLights::CMaxFileLights(NLMTLDOC::CDocument *document)
    : m_Document(document)
{
}

std::string CMaxFileLights::limits() const
{
	return "The lights of a .max file as the game uses them (the multiplier is not applied; a directional light lights in realtime only when "
	       "marked as the sun). The view lights nothing with a light checked for realtime but not for lightmaps, nor with a light with an animated "
	       "color: they are listed, and with Lights checked in the Show menu the view draws their icons, with the handles of its kind for a point "
	       "or spot light checked for realtime. The view does not show the static lighting the game computes for instance groups.";
}

bool CMaxFileLights::readLights(std::vector<SLight> &lights, std::string &error)
{
	lights.clear();
	NLMTLDOC::CMaxBackend *backend = m_Document ? dynamic_cast<NLMTLDOC::CMaxBackend *>(m_Document->backend()) : nullptr;
	if (!backend)
	{
		error = "the .max file is not loaded";
		return false;
	}
	// read by the load, in its thread: the scene itself is not read here (its XRefs resolve through the
	// cache of referenced scenes, which another thread may be filling)
	std::vector<NLMTLDOC::CMaxBackend::SFileLight> read;
	if (!backend->fileLights(read, error))
		return false;

	for (const NLMTLDOC::CMaxBackend::SFileLight &file : read)
	{
		SLight light;
		light.Set = LightSetFile;
		light.Name = file.Name;
		light.Static = true;
		// for the helper the view draws on the node, also when the light itself is not read
		light.SceneNode = file.Node;
		light.Position = file.Position;
		light.HasTarget = file.HasTarget;
		light.Target = file.Target;
		const bool realtime = file.Realtime;
		const bool lightmapped = file.Lightmapped;
		const bool sun = file.Sun;

		const NL3D::CLightmapLight &decoded = file.Light;
		if (!file.Decoded)
		{
			light.Kind = LightPoint;
			light.Decoded = false;
			light.Enabled = false;
			light.Realtime = realtime;
			if (lightmapped)
				light.Note = "the editor cannot read this light (an animated color, or a kind of light it does not know)";
			else if (realtime)
				// (the helper of the light has the handles the instance group export reads of it, a point or spot light whose
				// color is not animated; else its icon alone)
				light.Note = file.RealtimeDecoded
				    ? "checked for realtime but not for lightmaps: the lighting of the view reads only the lights checked for lightmaps, so the view "
				      "lights nothing with it; with Lights checked in the Show menu it draws its icon and the handles of its kind"
				    : "checked for realtime but not for lightmaps: the lighting of the view reads only the lights checked for lightmaps, so the view "
				      "lights nothing with it; with Lights checked in the Show menu it draws its icon alone, dimmed (it draws the handles of a "
				      "point or spot light whose color is not animated)";
			else
				light.Note = "checked neither for realtime nor for lightmaps: neither the game nor the lightmapper uses it";
			if (file.RealtimeDecoded)
			{
				// what the instance group export writes of it: the helper of the light has the handles of its kind
				const NL3D::CPointLightNamed &point = file.RealtimeLight;
				light.HandlesRead = true;
				light.Kind = point.getType() == NL3D::CPointLight::SpotLight ? LightSpot
				                                                             : (point.getType() == NL3D::CPointLight::AmbientLight ? LightAmbient : LightPoint);
				light.Position = point.getPosition();
				if (light.Kind == LightSpot)
					light.Direction = point.getSpotDirection();
				light.Ambient = point.getAmbient();
				light.Diffuse = point.getDiffuse();
				light.Specular = point.getSpecular();
				light.AttenuationBegin = point.getAttenuationBegin();
				light.AttenuationEnd = point.getAttenuationEnd();
				light.SpotAngleBegin = point.getSpotAngleBegin();
				light.SpotAngleEnd = point.getSpotAngleEnd();
			}
			lights.push_back(light);
			continue;
		}

		switch (decoded.Type)
		{
		case NL3D::CLightmapLight::LightDir:
			light.Kind = LightDirectional;
			break;
		case NL3D::CLightmapLight::LightSpot:
			light.Kind = LightSpot;
			break;
		case NL3D::CLightmapLight::LightAmbient:
			light.Kind = LightAmbient;
			break;
		default:
			light.Kind = LightPoint;
			break;
		}
		// an ambient-only light is an ambient light, except a directional one: the game's instance
		// groups take a directional light only as their sun, ambient only or not
		if (decoded.bAmbientOnly && light.Kind != LightDirectional)
			light.Kind = LightAmbient;
		light.Position = decoded.Position;
		light.Direction = decoded.Direction;
		// the realtime export takes the colour without the multiplier (the lightmapper applies it)
		light.Ambient = decoded.Ambient;
		light.Diffuse = decoded.Diffuse;
		light.Specular = decoded.Specular;
		light.Multiplier = decoded.rMult;
		light.AttenuationBegin = decoded.rRadiusMin;
		light.AttenuationEnd = decoded.rRadiusMax;
		light.SpotAngleBegin = decoded.rHotspot;
		light.SpotAngleEnd = decoded.rFallof;
		light.LightGroup = decoded.LightGroup;
		light.AnimatedLight = decoded.AnimatedLight;
		light.Sun = light.Kind == LightDirectional && sun;
		if (light.Kind == LightDirectional)
		{
			// the game's instance groups take a directional light only as their sun
			light.Realtime = light.Sun;
			light.Note = light.Sun ? "marked as the sun: the game lights with the continent's sun in its place; the view takes the color and the direction of "
			                         "the file"
			                       : "a directional light not marked as the sun: the game has no dynamic light for it";
		}
		else
		{
			light.Realtime = realtime;
			if (!realtime)
				light.Note = "not exported as a realtime light: the game lights nothing with it dynamically";
		}
		lights.push_back(light);
	}
	return true;
}
