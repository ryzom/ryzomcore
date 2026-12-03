/**
 * \file file_lights_assimp.h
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

#ifndef NL_MATERIAL_EDITOR_FILE_LIGHTS_ASSIMP_H
#define NL_MATERIAL_EDITOR_FILE_LIGHTS_ASSIMP_H

#include "viewport/file_lights.h"

#include <QPointer>

#include <string>

struct CMeshUtilsLight;

namespace NLMTLDOC {
class CDocument;
}

/**
 * The lights of an open model are those of the import its document shows (CAssimpBackend::importLights):
 * the file is read once, by the load, and a file changed on disk since gives the lights it had then,
 * until the model is loaded again. Without a document, the lights are read from a file with assimp
 * (mesh_utils' readSceneLights). They are placed by the transforms of their nodes as the shapes are
 * (mesh_utils: the node's transform times those of its parents, no change of axes).
 *
 * NeL lights fall off linearly between two radii and carry colours of 0 to 1; assimp gives
 * 1 / (constant + linear d + quadratic d^2) and colours that may exceed 1 (a glTF light's colour
 * times its intensity). The light keeps its hue; it is at full colour up to the distance where its
 * brightness falls to 1 and gone where it falls to an eighth (EndFraction), or at the glTF range
 * when that comes first. A light without falloff has no attenuation. A brightness above 1 that
 * does not fall off (a directional light) is clamped. glTF lights have no ambient term (assimp
 * copies their colour there): their ambient is black.
 */
class CAssimpFileLights : public IFileLights
{
public:
	/// The brightness at which a light that falls off with distance ends.
	static constexpr float EndFraction = 0.125f;

	/// The lights of the import of an assimp document.
	explicit CAssimpFileLights(NLMTLDOC::CDocument *document);
	/// The lights of a model file, read from it.
	explicit CAssimpFileLights(const std::string &path);

	bool readLights(std::vector<SLight> &lights, std::string &error) override;
	std::string limits() const override;

	/// The lights of the File set for the lights of an import (path: the model, whose kind decides the
	/// ambient term).
	static void convert(const std::vector<CMeshUtilsLight> &source, const std::string &path, std::vector<SLight> &lights);

private:
	QPointer<NLMTLDOC::CDocument> m_Document;
	/// The lights are the document's: they are never read from the file instead.
	bool m_ForDocument;
	std::string m_Path;
};

#endif // NL_MATERIAL_EDITOR_FILE_LIGHTS_ASSIMP_H
