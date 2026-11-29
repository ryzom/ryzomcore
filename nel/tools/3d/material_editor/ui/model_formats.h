/**
 * \file model_formats.h
 * \brief Which files are models the editor opens.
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

#ifndef NL_MATERIAL_EDITOR_MODEL_FORMATS_H
#define NL_MATERIAL_EDITOR_MODEL_FORMATS_H

#include <QString>
#include <QStringList>

/**
 * The extensions (lower case, without the dot) of the files the Models panel lists: `max`, then the
 * interchange formats that the generic backend opens through assimp (doc/backend_assimp.h).
 *
 * A fixed list, not the importer's own: assimp reads more formats, among them extensions as
 * common as `.xml`, `.txt` or `.raw`, which would list files of the graphics folder that are no
 * models. A listed format the build's assimp does not read fails to open with assimp's reason.
 * Nothing else lists model extensions.
 */
QStringList modelFileExtensions();

/// The suffix of the NeL sidecar of an imported model (`tree.obj.nel.gltf`, `tree.nel.gltf` for
/// `tree.gltf`, NLGLTF::nelSidecarPathOf): such a file belongs to its model and is never a model.
QString nelSidecarSuffix();

/// Whether a file name is a model the editor opens: one of the extensions, any case, and not a
/// NeL sidecar.
bool isModelFileName(const QString &fileName);

#endif // NL_MATERIAL_EDITOR_MODEL_FORMATS_H
