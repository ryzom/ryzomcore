/**
 * \file material_sidecar.h
 * \brief Materials sidecar loader for the assimp import route: a materials-only .gltf (valid
 * glTF, no nodes needed) carrying the same nel_* material extras the whole-file route uses,
 * resolved by material NAME against whatever model file the artist provided. Named scene
 * materials with a sidecar entry get the exact reconstructed CMaterial (flag-dword verified by
 * the codec); names without an entry warn and fall back to assimp_material conversion — never
 * positional binding. Multiple sidecars stack (shared library first, per-asset second; later
 * files override earlier ones by name). See wiki drafts/max2gltf_plan.md (decision 2026-07-14).
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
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

#ifndef NL_MESH_UTILS_MATERIAL_SIDECAR_H
#define NL_MESH_UTILS_MATERIAL_SIDECAR_H

#include <nel/misc/types_nl.h>

#include <map>
#include <string>
#include <vector>

#include <nel/misc/smart_ptr.h>
#include <nel/3d/material.h>

namespace NLPIPELINE {
	class CToolLogger;
}

namespace NLGLTF {
class CJsonValue;
}

/** NeL materials by the name of a scene material. Names bind exactly as written, as glTF names are
 *	case-sensitive: an entry "Wood" binds to the material "Wood" only, and scene materials "Wood" and
 *	"wood" are two materials. Two entries whose names differ only by letter case ("Wood" and "wood")
 *	are refused as ambiguous, in one sidecar and across the materials libraries of one import (they
 *	stack into one map), as two entries of one name in one sidecar are. The JSON reader refuses an
 *	object with a key twice (NLGLTF::CJsonValue::parse), so no entry has two values of one key.
 */
typedef std::map<std::string, NLMISC::CSmartPtr<NL3D::CMaterial> > TMaterialMap;

/// Load material sidecar .gltf files into `out` (name -> reconstructed CMaterial). Later files
/// override earlier ones by the same name (info-logged). Entries without a name or without nel_*
/// extras are warned and skipped; a codec reconstruction failure (missing keys, flag verification) is a
/// hard error — the sidecar is corrupt or outdated — and so are names that repeat or differ only by
/// letter case (TMaterialMap). Returns false on hard error.
bool loadMaterialSidecars(const std::vector<std::string> &paths, TMaterialMap &out,
                          NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath);

/// The same for one sidecar read already (json), its entries over those in out; what it tells goes in
/// messages too when given. Without required, a sidecar without materials (no "materials" member, or
/// an empty one) adds nothing and is fine: the NeL sidecar of a model may hold only nodes.
bool addSidecarMaterials(const NLGLTF::CJsonValue &json, const std::string &path, TMaterialMap &out,
    NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath, bool required,
    std::vector<std::string> *messages = NULL);

#endif /* NL_MESH_UTILS_MATERIAL_SIDECAR_H */

/* end of file */
