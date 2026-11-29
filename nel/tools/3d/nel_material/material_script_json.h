/**
 * \file material_script_json.h
 * \brief A NeL material's script-level parameters to and from a JSON object by catalogue name (the
 * nel_material_script object of a materials sidecar), and the best-effort reverse mapping from a
 * built NL3D::CMaterial for sidecars that carry only the built keys.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Object layout, in this key order: "version" (int), then every catalogue parameter in catalogue
 * order under its script name. Booleans as JSON booleans, integers and drop-downs as integers (the
 * stored 1-based values), floats in the %.9g forced-decimal convention of nel_gltf (percent
 * parameters as stored fractions), colours as "rrggbb" hex (8 bits per channel: a colour that is
 * not k/255 per channel loses precision and the writer reports it). A tTexture_N parameter is an
 * object with every texmap field (catalogue texmap field names, the kind as a keyword) and an
 * optional "tracks" object holding the animated coordinates. The material name is the sidecar
 * entry's name and is not part of the object; neither are the notes of a parameter set read from
 * a file.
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

#ifndef NLMTL_MATERIAL_SCRIPT_JSON_H
#define NLMTL_MATERIAL_SCRIPT_JSON_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

#include "material_params.h"

namespace NL3D {
class CMaterial;
}

namespace NLGLTF {
class CJsonValue;
}

namespace NLMTL {

/// Key of the script parameters object in a sidecar material's extras.
extern const char *ScriptJsonKey; // "nel_material_script"

/// Write the parameters of a NeL material into obj (made an empty object first). Warnings
/// receives one line per colour that does not fit 8 bits per channel.
void scriptParamsToJson(const CMaterialParams &params, NLGLTF::CJsonValue &obj, std::vector<std::string> *warnings = nullptr);

struct CScriptJsonReport
{
	/// Keys that are not catalogue names (texmap fields as "tTexture_N.field").
	std::vector<std::string> UnknownKeys;
	/// Catalogue names without a key; those take the catalogue default.
	std::vector<std::string> MissingKeys;
	/// Values that cannot be read (wrong type, malformed colour, unknown keyword or version, a key
	/// given twice, a number that does not fit the parameter's type).
	std::vector<std::string> Errors;
	/// Values read as they are written that lie outside the catalogue range or item list of their
	/// parameter (the script offers no control for them), one line each with the value and the range.
	std::vector<std::string> OutOfRange;
};

/// Read a parameter set (Kind MaterialNel, Name left empty). Returns false when Errors is not
/// empty; unknown and missing keys and values out of range alone do not fail the read.
bool scriptParamsFromJson(const NLGLTF::CJsonValue &obj, CMaterialParams &params, CScriptJsonReport &report);

/// The parameters a built material determines, for sidecars without a nel_material_script object
/// (written by the .max converter). Everything the build loses keeps the value of a new material
/// (newMaterialParams) and is listed in undetermined, one line per parameter or group with the
/// reason. The material is read only.
void importFromBuiltMaterial(const NL3D::CMaterial &material, const std::string &name, CMaterialParams &params,
    std::vector<std::string> &undetermined);

} /* namespace NLMTL */

#endif /* NLMTL_MATERIAL_SCRIPT_JSON_H */

/* end of file */
