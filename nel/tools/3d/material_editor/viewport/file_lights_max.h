/**
 * \file file_lights_max.h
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

#ifndef NL_MATERIAL_EDITOR_FILE_LIGHTS_MAX_H
#define NL_MATERIAL_EDITOR_FILE_LIGHTS_MAX_H

#include "viewport/file_lights.h"

#include <QPointer>

namespace NLMTLDOC {
class CDocument;
}

/**
 * The lights of the scene the .max backend loaded, every light node of the scene in storage order (as
 * the Zone Painter walks them, XRefs resolved), read by the load in its thread under the shared shape
 * build (CMaxBackend::fileLights): the thread of the window never reads the scene, whose XRefs resolve
 * through the process-wide cache of referenced scenes that a lightmap collection or a load in another
 * thread fills and drops. Their values come from
 * the lightmap decode of the shape exporter, LMSCENE::convertLightmapLight. The realtime decode the
 * game's instance groups are built with (LMSCENE::convertRealtimeLight) reads the same values
 * (colour, ambient only, position, direction, cone, attenuation radii, light group); the
 * realtime rules are applied here on top: the colour without the multiplier, an ambient-only light
 * as an ambient point light, a directional light realtime only when marked as the sun, every other
 * light by its realtime check.
 *
 * What the view does not light with (limits()): a light checked for realtime but not for lightmaps
 * (the lightmap decode refuses it; it is listed, and the helper the view draws on it has the handles
 * the realtime decode reads of it, SLight::HandlesRead); a light whose colour is animated (both
 * decodes skip it: listed, its helper an icon alone); the "realtime ambient adds the sun" flag and
 * the static light setups the game's instance lighter computes for instance groups (at most two
 * shadow-tested lights per instance): the view lights every model with dynamic lights. The
 * affect-diffuse and affect-specular switches of a light are not located in the file by either
 * decode: both are taken as on.
 */
class CMaxFileLights : public IFileLights
{
public:
	explicit CMaxFileLights(NLMTLDOC::CDocument *document);

	bool readLights(std::vector<SLight> &lights, std::string &error) override;
	std::string limits() const override;

private:
	QPointer<NLMTLDOC::CDocument> m_Document;
};

#endif // NL_MATERIAL_EDITOR_FILE_LIGHTS_MAX_H
