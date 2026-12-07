/**
 * \file file_lights_assimp.cpp
 * \brief The lights of a model assimp reads (glTF punctual lights and the lights of the other
 * formats as assimp reports them), for the File set of the view's lighting.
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

#include "viewport/file_lights_assimp.h"

#include "doc/backend_assimp.h"
#include "doc/document.h"
#include "doc/model_file_access.h"

#include <nel/misc/common.h>
#include <nel/misc/matrix.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace {

/// The distance at which peak / (c + l d + q d^2) falls to level: 0 when it is at or below the level
/// at the light already, -1 when it never falls (no falloff).
float distanceAt(float c, float l, float q, float peak, float level)
{
	const float target = peak / level;
	if (c >= target)
		return 0.f;
	if (q > 0.f)
	{
		// q d^2 + l d + (c - target) = 0, the positive root
		const float discriminant = l * l - 4.f * q * (c - target);
		return (-l + sqrtf(std::max(0.f, discriminant))) / (2.f * q);
	}
	if (l > 0.f)
		return (target - c) / l;
	return -1.f;
}

NLMISC::CRGBA scaled(const float *colour, float factor)
{
	const float r = std::max(0.f, std::min(1.f, colour[0] * factor));
	const float g = std::max(0.f, std::min(1.f, colour[1] * factor));
	const float b = std::max(0.f, std::min(1.f, colour[2] * factor));
	return NLMISC::CRGBA((uint8)(r * 255.f + 0.5f), (uint8)(g * 255.f + 0.5f), (uint8)(b * 255.f + 0.5f));
}

float peakOf(const float *colour)
{
	return std::max(colour[0], std::max(colour[1], colour[2]));
}

bool endsWith(const std::string &text, const char *suffix)
{
	const std::string tail(suffix);
	return text.size() >= tail.size() && NLMISC::toLowerAscii(text.substr(text.size() - tail.size())) == tail;
}

} // namespace

CAssimpFileLights::CAssimpFileLights(NLMTLDOC::CDocument *document)
    : m_Document(document)
    , m_ForDocument(true)
{
	if (document)
		m_Path = NLMTLDOC::toUtf8(document->path());
}

CAssimpFileLights::CAssimpFileLights(const std::string &path)
    : m_Document(nullptr)
    , m_ForDocument(false)
    , m_Path(path)
{
}

std::string CAssimpFileLights::limits() const
{
	return "The lights of a model file: their falloff becomes NeL's linear falloff (full color until the brightness drops to 1, no light from where "
	       "it drops to an eighth, or beyond the glTF range); a brightness above 1 without falloff is clamped; spot cone angles are taken as half-angles; "
	       "these formats have no light groups, no realtime or lightmap switches and no shadow flags.";
}

bool CAssimpFileLights::readLights(std::vector<SLight> &lights, std::string &error)
{
	lights.clear();
	if (m_ForDocument)
	{
		// the lights of the import the document shows, which its load read
		const NLMTLDOC::CAssimpBackend *backend = m_Document ? dynamic_cast<const NLMTLDOC::CAssimpBackend *>(m_Document->backend()) : nullptr;
		if (!backend || !m_Document->isLoaded())
		{
			error = NLMISC::toString("the model '%s' is not loaded", m_Path.c_str());
			return false;
		}
		convert(backend->importLights(), m_Path, lights);
		// the nodes of the scene the lights are, by their names (a name several light nodes have: in their order)
		std::set<NLMTLDOC::TSceneNodeId> taken;
		for (SLight &light : lights)
		{
			for (NLMTLDOC::TSceneNodeId id : m_Document->sceneNodeIds())
			{
				const NLMTLDOC::SSceneNode *node = m_Document->sceneNode(id);
				if (!node || !node->FileLight || taken.count(id) || NLMTLDOC::toUtf8(node->Name) != light.Name)
					continue;
				light.SceneNode = id;
				taken.insert(id);
				break;
			}
		}
		return true;
	}
	std::vector<CMeshUtilsLight> source;
	std::string reason;
	// the files the model names itself: its folder only (NLMTLDOC::CModelFileAccess)
	const NLMTLDOC::CModelFileAccess access(QString::fromUtf8(m_Path.c_str()), QString());
	std::vector<std::string> refused;
	if (!readSceneLights(m_Path, &access, source, refused, reason))
	{
		const std::string why = refused.empty() ? std::string() : ". " + refused.front();
		error = NLMISC::toString("assimp cannot read the lights of '%s': %s%s", m_Path.c_str(), reason.c_str(), why.c_str());
		return false;
	}
	convert(source, m_Path, lights);
	return true;
}

void CAssimpFileLights::convert(const std::vector<CMeshUtilsLight> &source, const std::string &path, std::vector<SLight> &lights)
{
	lights.clear();
	const bool gltf = endsWith(path, ".gltf") || endsWith(path, ".glb");
	for (size_t i = 0; i < source.size(); ++i)
	{
		const CMeshUtilsLight &from = source[i];
		SLight light;
		light.Set = LightSetFile;
		light.Name = !from.Name.empty() ? from.Name : NLMISC::toString("Light %u", (uint)i + 1);
		light.Static = true;
		const NLMISC::CMatrix &world = from.NodeWorld;
		if (!from.HasNode)
			light.Note = "no node of the scene carries this light: placed at the origin of the scene";
		light.Position = world * from.Position;
		light.Direction = world.mulVector(from.Direction);
		if (light.Direction.norm() > 0.f)
			light.Direction.normalize();
		else
			light.Direction = NLMISC::CVector(0.f, 0.f, -1.f);

		switch (from.Type)
		{
		case CMeshUtilsLight::TypeDirectional:
			light.Kind = LightDirectional;
			break;
		case CMeshUtilsLight::TypePoint:
			light.Kind = LightPoint;
			break;
		case CMeshUtilsLight::TypeSpot:
			light.Kind = LightSpot;
			light.SpotAngleBegin = std::min(from.AngleInnerCone, from.AngleOuterCone);
			light.SpotAngleEnd = std::max(from.AngleInnerCone, from.AngleOuterCone);
			break;
		case CMeshUtilsLight::TypeAmbient:
			light.Kind = LightAmbient;
			break;
		case CMeshUtilsLight::TypeArea:
			light.Kind = LightPoint;
			light.Note = NLMISC::toString("an area light of %g by %g: NeL has none, it is lit as a point light at its centre", from.SizeX, from.SizeY);
			break;
		default:
			light.Kind = LightPoint;
			light.Decoded = false;
			light.Enabled = false;
			light.Note = NLMISC::toString("the file gives this light no type the editor knows (type %d): it is not lit", (int)from.AssimpType);
			lights.push_back(light);
			continue;
		}

		// the colour keeps its hue; its brightness above 1 goes into the radii
		const float *main = light.Kind == LightAmbient ? from.Ambient : from.Diffuse;
		const float peak = peakOf(main);
		const float c = std::max(0.f, from.AttenuationConstant);
		const float l = std::max(0.f, from.AttenuationLinear);
		const float q = std::max(0.f, from.AttenuationQuadratic);
		const bool positioned = light.Kind != LightDirectional && light.Kind != LightAmbient;
		const bool falls = positioned && (l > 0.f || q > 0.f);
		// the brightness at the light itself (unbounded when the falloff has no constant term)
		float brightness = peak;
		if (positioned && c > 0.f)
			brightness = peak / c;
		else if (falls)
			brightness = 1e30f;
		if (falls && peak > 0.f)
		{
			light.AttenuationBegin = distanceAt(c, l, q, peak, 1.f);
			light.AttenuationEnd = distanceAt(c, l, q, peak, EndFraction);
			if (from.HasRange && from.Range > 0.f && from.Range < light.AttenuationEnd)
				light.AttenuationEnd = from.Range;
			light.AttenuationBegin = std::min(light.AttenuationBegin, light.AttenuationEnd);
			// NeL takes begin 0 and end 0 as no attenuation: a light that is gone at once keeps a sliver
			light.AttenuationEnd = std::max(light.AttenuationEnd, 0.001f);
		}
		const float factor = peak > 0.f ? std::min(1.f, brightness) / peak : 0.f;
		if (light.Kind == LightAmbient)
		{
			light.Ambient = scaled(main, factor);
			light.Diffuse = NLMISC::CRGBA::Black;
			light.Specular = NLMISC::CRGBA::Black;
		}
		else
		{
			light.Diffuse = scaled(from.Diffuse, factor);
			light.Specular = scaled(from.Specular, factor);
			// glTF lights have no ambient term: assimp copies their colour there
			light.Ambient = gltf ? NLMISC::CRGBA::Black : scaled(from.Ambient, factor);
		}
		if (!falls && brightness > 1.f)
		{
			const std::string clamped = NLMISC::toString("its brightness of %.3g is clamped to 1 (NeL colors end at 1)", brightness);
			light.Note = light.Note.empty() ? clamped : light.Note + "; " + clamped;
		}
		lights.push_back(light);
	}
}
