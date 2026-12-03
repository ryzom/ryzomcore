/**
 * \file file_lights.h
 * \brief The lights stored in an open model (the File set of the view's lighting): the interface a
 * document provides, and the provider of a document of the window.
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

#ifndef NL_MATERIAL_EDITOR_FILE_LIGHTS_H
#define NL_MATERIAL_EDITOR_FILE_LIGHTS_H

#include "viewport/lighting.h"

#include <memory>
#include <string>
#include <vector>

class IEditorDocument;

/**
 * The lights of an open model with their real parameters and names, in the space the view shows
 * the model's shapes in. Each kind of file has its own decode (file_lights_max.h, file_lights_assimp.h);
 * a decode that cannot read a light lists it with SLight::Decoded false and the reason in
 * SLight::Note rather than leaving it out.
 */
class IFileLights
{
public:
	virtual ~IFileLights() { }

	/// The lights, SLight::Set LightSetFile, in the order of the file (their ids are given by
	/// SLighting::setFileLights). An empty list for a file without lights. False with the reason
	/// when the file's lights cannot be read at all.
	virtual bool readLights(std::vector<SLight> &lights, std::string &error) = 0;
	/// What this decode does not see or assumes, for the panel; empty when nothing.
	virtual std::string limits() const = 0;
};

/// The provider of a document of the window (CDocumentBindingDocument): .max scenes and the
/// models assimp reads. Null for another document (the documents in memory of the tests), and
/// for a kind of file this build has no decode for.
std::unique_ptr<IFileLights> createFileLights(IEditorDocument *document);

#endif // NL_MATERIAL_EDITOR_FILE_LIGHTS_H
