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

#include <nel/misc/common.h>
#include <nel/misc/matrix.h>

#include <assimp/Importer.hpp>
#include <assimp/light.h>
#include <assimp/metadata.h>
#include <assimp/scene.h>

#include <algorithm>
#include <cmath>

namespace {

/// The transform of a node in the scene, as mesh_utils places the shapes: its own times those of
/// its parents up to the root.
NLMISC::CMatrix worldMatrix(const aiNode *node)
{
	aiMatrix4x4 world = node->mTransformation;
	for (const aiNode *parent = node->mParent; parent; parent = parent->mParent)
		world = parent->mTransformation * world;
	// aiMatrix4x4 is row major with the translation in the fourth column; CMatrix takes column major
	const float columns[16] = { world.a1, world.b1, world.c1, world.d1, world.a2, world.b2, world.c2, world.d2, world.a3, world.b3, world.c3,
		world.d3, world.a4, world.b4, world.c4, world.d4 };
	NLMISC::CMatrix matrix;
	matrix.set(columns);
	return matrix;
}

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

NLMISC::CRGBA scaled(const aiColor3D &colour, float factor)
{
	const float r = std::max(0.f, std::min(1.f, colour.r * factor));
	const float g = std::max(0.f, std::min(1.f, colour.g * factor));
	const float b = std::max(0.f, std::min(1.f, colour.b * factor));
	return NLMISC::CRGBA((uint8)(r * 255.f + 0.5f), (uint8)(g * 255.f + 0.5f), (uint8)(b * 255.f + 0.5f));
}

float peakOf(const aiColor3D &colour)
{
	return std::max(colour.r, std::max(colour.g, colour.b));
}

/// The glTF range of a light, which assimp keeps in the metadata of its node; false without one.
bool lightRange(const aiNode *node, float &range)
{
	if (!node || !node->mMetaData)
		return false;
	float single = 0.f;
	if (node->mMetaData->Get("PBR_LightRange", single))
	{
		range = single;
		return range > 0.f;
	}
	double twice = 0.0;
	if (node->mMetaData->Get("PBR_LightRange", twice))
	{
		range = (float)twice;
		return range > 0.f;
	}
	return false;
}

bool endsWith(const std::string &text, const char *suffix)
{
	const std::string tail(suffix);
	return text.size() >= tail.size() && NLMISC::toLowerAscii(text.substr(text.size() - tail.size())) == tail;
}

} // namespace

CAssimpFileLights::CAssimpFileLights(const std::string &path)
    : m_Path(path)
{
}

std::string CAssimpFileLights::limits() const
{
	return "Read with assimp from the model file. Light falloff becomes NeL's linear falloff (full colour until the light's brightness drops to 1, "
	       "nothing beyond an eighth or the glTF range); brightness above 1 without falloff is clamped; spot cone angles are taken as half-angles; "
	       "the formats give no light groups, no realtime or lightmap switches and no shadow flags.";
}

bool CAssimpFileLights::readLights(std::vector<SLight> &lights, std::string &error)
{
	lights.clear();
	Assimp::Importer importer;
	// the lights need no processing of the meshes
	const aiScene *scene = importer.ReadFile(m_Path, 0);
	if (!scene)
	{
		const char *reason = importer.GetErrorString();
		error = NLMISC::toString("assimp cannot read the lights of '%s': %s", m_Path.c_str(), reason && reason[0] ? reason : "it gives no reason");
		return false;
	}
	const bool gltf = endsWith(m_Path, ".gltf") || endsWith(m_Path, ".glb");
	for (uint i = 0; i < scene->mNumLights; ++i)
	{
		const aiLight *source = scene->mLights[i];
		SLight light;
		light.Set = LightSetFile;
		light.Name = source->mName.length ? source->mName.C_Str() : NLMISC::toString("Light %u", i + 1);
		light.Static = true;
		const aiNode *node = source->mName.length && scene->mRootNode ? scene->mRootNode->FindNode(source->mName) : nullptr;
		NLMISC::CMatrix world;
		world.identity();
		if (node)
			world = worldMatrix(node);
		else
			light.Note = "no node of the scene carries this light: placed at the origin of the scene";
		light.Position = world * NLMISC::CVector(source->mPosition.x, source->mPosition.y, source->mPosition.z);
		light.Direction = world.mulVector(NLMISC::CVector(source->mDirection.x, source->mDirection.y, source->mDirection.z));
		if (light.Direction.norm() > 0.f)
			light.Direction.normalize();
		else
			light.Direction = NLMISC::CVector(0.f, 0.f, -1.f);

		switch (source->mType)
		{
		case aiLightSource_DIRECTIONAL:
			light.Kind = LightDirectional;
			break;
		case aiLightSource_POINT:
			light.Kind = LightPoint;
			break;
		case aiLightSource_SPOT:
			light.Kind = LightSpot;
			light.SpotAngleBegin = std::min(source->mAngleInnerCone, source->mAngleOuterCone);
			light.SpotAngleEnd = std::max(source->mAngleInnerCone, source->mAngleOuterCone);
			break;
		case aiLightSource_AMBIENT:
			light.Kind = LightAmbient;
			break;
		case aiLightSource_AREA:
			light.Kind = LightPoint;
			light.Note = NLMISC::toString("an area light of %g by %g: NeL has none, it is lit as a point light at its centre", source->mSize.x, source->mSize.y);
			break;
		default:
			light.Kind = LightPoint;
			light.Decoded = false;
			light.Enabled = false;
			light.Note = NLMISC::toString("assimp gives this light no type (%d): it is not lit", (int)source->mType);
			lights.push_back(light);
			continue;
		}

		// the colour keeps its hue; its brightness above 1 goes into the radii
		const aiColor3D &main = light.Kind == LightAmbient ? source->mColorAmbient : source->mColorDiffuse;
		const float peak = peakOf(main);
		const float c = std::max(0.f, source->mAttenuationConstant);
		const float l = std::max(0.f, source->mAttenuationLinear);
		const float q = std::max(0.f, source->mAttenuationQuadratic);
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
			float range = 0.f;
			if (lightRange(node, range) && range < light.AttenuationEnd)
				light.AttenuationEnd = range;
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
			light.Diffuse = scaled(source->mColorDiffuse, factor);
			light.Specular = scaled(source->mColorSpecular, factor);
			// glTF lights have no ambient term: assimp copies their colour there
			light.Ambient = gltf ? NLMISC::CRGBA::Black : scaled(source->mColorAmbient, factor);
		}
		if (!falls && brightness > 1.f)
		{
			const std::string clamped = NLMISC::toString("its brightness of %.3g is clamped to 1 (NeL colours end at 1)", brightness);
			light.Note = light.Note.empty() ? clamped : light.Note + "; " + clamped;
		}
		lights.push_back(light);
	}
	return true;
}
