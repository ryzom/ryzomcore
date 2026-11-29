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

#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/builtin/node_impl.h"
#include "../../pipeline_max_export_common/appdata_util.h"
#include "../../pipeline_max_export_common/export_ids.h"
#include "../../pipeline_max_export_shape/lm_scene_build.h"
#include "../../pipeline_max_export_shape/scene_lib.h"

#include <map>

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

/// The superclass of lights.
const TSClassId s_LightSuperClass = 0x30;
/// The class of an XRef whose referenced file is missing (the resolver warned about it).
const uint32 s_UnresolvedXRef = 0x92aab38c;

} // namespace

CMaxFileLights::CMaxFileLights(NLMTLDOC::CDocument *document)
    : m_Document(document)
{
}

std::string CMaxFileLights::limits() const
{
	return "Read with the lightmap light decode of the shape exporter (the realtime decode of the instance group exporter is not callable from the editor), "
	       "with the realtime rules applied: a light checked for realtime but not for lightmaps is listed but not decoded, a light with an "
	       "animated colour is skipped by both decodes, the multiplier is not applied (as in the game), a directional light lights in realtime "
	       "only when marked as the sun, and the static light setups the game computes for instance groups are not used.";
}

bool CMaxFileLights::readLights(std::vector<SLight> &lights, std::string &error)
{
	lights.clear();
	NLMTLDOC::CMaxBackend *backend = m_Document ? dynamic_cast<NLMTLDOC::CMaxBackend *>(m_Document->backend()) : nullptr;
	if (!backend || !backend->scene().Scene)
	{
		error = "the .max scene of the model is not loaded";
		return false;
	}
	CSceneClassContainer *container = backend->scene().Scene->container();

	// the decode resolves the exclusion lists of the lightmapper by node handles
	std::map<uint32, std::string> nodeByHandle;
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		uint32 handle = 0;
		if (node && LMSCENE::nodeHandle(node, handle))
			nodeByHandle[handle] = SCENELIB::nodeName(*node);
	}

	SCENELIB::SNodeTMCache tmCache;
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node)
			continue;
		// an XRef wrapper reports another superclass: resolve first, then look for lights
		CSceneClass *object = SCENELIB::baseObjectOf(*node, nullptr, nullptr);
		if (!object || object->classDesc()->classId().a() == s_UnresolvedXRef || object->classDesc()->superClassId() != s_LightSuperClass)
			continue;

		SLight light;
		light.Set = LightSetFile;
		light.Name = SCENELIB::nodeName(*node);
		light.Static = true;
		const bool realtime = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_EXPORT_REALTIME_LIGHT, 1) == 1;
		const bool lightmapped = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_EXPORT_LIGHTMAP_LIGHT, 1) == 1;
		const bool sun = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_EXPORT_AS_SUN_LIGHT, 0) == 1;

		NL3D::CLightmapLight decoded;
		if (!LMSCENE::convertLightmapLight(decoded, *node, tmCache, nodeByHandle))
		{
			light.Kind = LightPoint;
			light.Decoded = false;
			light.Enabled = false;
			light.Realtime = realtime;
			if (lightmapped)
				light.Note = "the light decode cannot read this light (an animated colour, or a light class it does not know)";
			else if (realtime)
				light.Note = "checked for realtime but not for lightmaps: the editor reads .max lights through the lightmap decode, which skips it";
			else
				light.Note = "checked neither for realtime nor for lightmaps: neither the game nor the lightmapper uses it";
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
			light.Note = light.Sun ? "marked as the sun: the game lights with the continent's sun in its place; the view takes the colour and the direction of "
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
