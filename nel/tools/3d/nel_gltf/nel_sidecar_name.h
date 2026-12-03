/**
 * \file nel_sidecar_name.h
 * \brief The name of the NeL metadata sidecar of a model file: the one rule every tool uses (the
 * import of mesh_utils, the material editor); the shape process's Python has a copy of it.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef NL_GLTF_NEL_SIDECAR_NAME_H
#define NL_GLTF_NEL_SIDECAR_NAME_H

#include <nel/misc/types_nl.h>

#include <string>

namespace NLGLTF {

/// The NeL sidecar of a model: '<model file name>.nel.gltf' beside it ('tree.obj.nel.gltf',
/// 'tree.glb.nel.gltf'), except that a glTF model drops its '.gltf' first ('tree.gltf' has
/// 'tree.nel.gltf'; the extension is matched ASCII case-insensitively).
std::string nelSidecarPathOf(const std::string &modelPath);

/// A file whose name ends with '.nel.gltf' (ASCII case-insensitive) is a sidecar, never a model.
bool isNelSidecarFileName(const std::string &path);

} /* namespace NLGLTF */

#endif /* NL_GLTF_NEL_SIDECAR_NAME_H */

/* end of file */
