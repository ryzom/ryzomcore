/**
 * \file sidecar.h
 * \brief The materials of the NeL sidecar of an assimp model ('<model file name>.nel.gltf',
 * NLGLTF::nelSidecarPathOf): reading them the way the editor needs (the nel_material_script
 * authoring record, the built nel_* keys, every problem precisely), and writing them: a valid glTF,
 * deterministic, one key per line. The editor owns the "materials" array; everything else of the
 * file (its "nodes" with the node properties, asset.extras, the members of other tools) is kept.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Written layout: "asset" (version 2.0, generator), then "materials", one entry per material in the
 * model's order, then the entries of the file that match no material of the model, kept as they
 * were. An entry: "name"; the standard PBR view of the built material ("pbrMetallicRoughness" with
 * the base colour factor, metallic 0, roughness 1; "alphaMode" BLEND or MASK with "alphaCutoff";
 * "doubleSided" when true); "extras" with the built nel_* keys of NLGLTF::materialToExtras (what the
 * shape process's loader binds, flag-verified) followed by "nel_material_script" (the authoring
 * record of NLMTL::scriptParamsToJson, animation tracks inside the tTexture_N objects). Textures are
 * not part of the PBR view: an image URI would have to be relative to the sidecar, and the textures
 * are found by the project's path rules, not by a file layout a glTF viewer knows. Floats are written
 * as nel_gltf writes them (%.9g), LF line ends, UTF-8 without a byte order mark.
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

#ifndef NLMTLDOC_SIDECAR_H
#define NLMTLDOC_SIDECAR_H

#include <nel/misc/types_nl.h>
#include <nel/misc/smart_ptr.h>
#include <nel/3d/material.h>

#include <string>
#include <vector>

#include "../../nel_material/material_params.h"
#include "../../nel_material/material_script_json.h"

namespace NLGLTF {
class CJsonValue;
}

namespace NLMTLDOC {

/// The file name of the sidecar of a model (NLGLTF::nelSidecarPathOf: the model's path + ".nel.gltf",
/// a glTF model without its ".gltf").
std::string sidecarPathOf(const std::string &modelPath);
/// Whether a file name is a sidecar ("*.nel.gltf", ASCII case-insensitive): never a model.
bool isSidecarFileName(const std::string &path);

/// One entry of a sidecar as read.
struct SSidecarEntry
{
	/// Position in the materials array.
	uint Index;
	std::string Name;
	/// The entry has a nel_material_script object; ScriptParams is valid when ScriptReport has no
	/// errors.
	bool HasScript;
	NLMTL::CMaterialParams ScriptParams;
	NLMTL::CScriptJsonReport ScriptReport;
	/// The entry has built keys (extras.nel_flags); Built is the decoded material when BuiltError is
	/// empty.
	bool HasBuilt;
	/// Its extras hold some nel_* key (built keys, the script object, or keys of another NeL tool).
	bool HasNelKeys;
	NLMISC::CSmartPtr<NL3D::CMaterial> Built;
	std::string BuiltError;
	/// The entry as compact JSON (written back unchanged when no material of the model has its name).
	std::string Json;
	/// Problems of this entry (an unreadable script object, built keys that do not decode).
	std::vector<std::string> Errors;
	std::vector<std::string> Warnings;

	SSidecarEntry()
	    : Index(0)
	    , HasScript(false)
	    , HasBuilt(false)
	    , HasNelKeys(false)
	{
	}
};

/// A sidecar as read.
struct SSidecarContent
{
	bool Exists;
	std::vector<SSidecarEntry> Entries;
	/// The whole file as compact JSON when it parses as an object (empty otherwise): the writer
	/// carries what it does not own (other top-level members such as nodes or extensionsUsed, the
	/// members of asset and asset.extras other than version and generator) into the next save.
	std::string RootJson;
	/// Problems of the file as a whole: not JSON (a key twice in an object among it), no materials array, an
	/// entry that is not an object, two entries of one name or whose names differ only by letter case (the
	/// loader refuses them as ambiguous). Each names the file and the place.
	std::vector<std::string> Errors;
	/// Entries without a name (the loader ignores them; they are kept on save).
	std::vector<std::string> Warnings;

	SSidecarContent()
	    : Exists(false)
	{
	}
	/// The entry of a material name, exactly as written (as the loader binds), NULL when none.
	const SSidecarEntry *find(const std::string &name) const;
	/// No error in the file or in any entry.
	bool clean() const;
};

/// Reads a sidecar file; a file that does not exist gives Exists false and no error.
void readSidecarFile(const std::string &path, SSidecarContent &content);
/// Reads sidecar text (where names the file in the messages).
void parseSidecarText(const std::string &text, const std::string &where, SSidecarContent &content);

/// The NeL data a glTF model holds in its own materials (the root object of its JSON): one entry per
/// element of its "materials" array, Index its place, read like the entries of a sidecar. What differs
/// from a sidecar: two materials of one name are no error (the file binds its data by place), and an
/// extras that is not an object is data of another tool (no NeL data, no error). find() is not used on it.
void parseModelMaterials(const NLGLTF::CJsonValue &root, const std::string &where, SSidecarContent &content);

/// The nel_* members of the extras of an entry (SSidecarEntry::Json), in their order, as an object.
void nelMembersOf(const std::string &entryJson, NLGLTF::CJsonValue &members);
/// What an entry (SSidecarEntry::Json) holds besides its name and the NeL data of its extras: its other members, and the
/// keys of its extras of other tools ("extras.<key>"), in their order.
std::vector<std::string> foreignMembersOf(const std::string &entryJson);

/// Adds the NeL members the editor writes for a material to an object: the built keys of built
/// (NLGLTF::materialToExtras), then nel_material_script with params. False, with the reason, for a
/// material the codec refuses or a colour that is not a whole number of 255ths per channel.
bool addNelMembers(const NL3D::CMaterial &built, const NLMTL::CMaterialParams &params, NLGLTF::CJsonValue &object, std::string &error);

/// A sidecar entry for a material whose NeL data comes from elsewhere as it is (the model file's own
/// data moving into the sidecar): its name, the PBR view of built when given, and extras holding
/// nelMembers. Compact JSON, for SSidecarMaterial::Previous with Verbatim.
std::string entryJsonOf(const std::string &name, const NL3D::CMaterial *built, const NLGLTF::CJsonValue &nelMembers);

/// Whether sidecar text holds nothing but an empty shell: an "asset" with at most a version and a
/// generator, and no other member (a file a save may delete).
bool isEmptySidecarShell(const std::string &text);

/// One material the editor writes.
struct SSidecarMaterial
{
	std::string Name;
	/// The authoring record.
	NLMTL::CMaterialParams Params;
	/// The material built from Params with the exporters' bare texture names
	NL3D::CMaterial Built;
	/// The entry the material was read from (SSidecarEntry::Json), empty for a new entry: the members
	/// the writer does not own are kept from it.
	std::string Previous;
	/// Previous is written as it is, in the material's place (an entry nobody edited, or one whose
	/// parameters do not build); Params and Built are not used.
	bool Verbatim = false;
};

/**
 * The sidecar text for the materials, then the kept entries (compact JSON objects, as
 * SSidecarEntry::Json). False, with the reason, when a material cannot be written: a built
 * material the codec refuses, a colour that does not fit 8 bits per channel (the sidecar stores
 * rrggbb), or a name that is empty, repeated, or that differs from another (of a material or a kept entry)
 * only by letter case, which the loader refuses as ambiguous.
 *
 * What the writer owns and writes again: of the file, "materials", and "version" and "generator"
 * of "asset"; of a material entry, "name", "alphaMode", "alphaCutoff", "doubleSided", the factors of
 * "pbrMetallicRoughness" ("baseColorFactor", "metallicFactor", "roughnessFactor") and every key of
 * "extras" that starts with "nel_" (the built keys and nel_material_script). Everything else of
 * previousRoot (SSidecarContent::RootJson) and of each material's Previous entry is kept with its
 * value: the members of the file in their place, an entry laid out as its name, the members of
 * other tools in their order, the PBR view (the factors, then the other members), the alpha mode,
 * the sides, and the extras (the other keys, then the nel_* ones). Numbers go through the glTF JSON
 * writer (nine significant digits: every 32-bit float glTF holds is kept exactly). A second save of
 * what a save wrote gives the same bytes.
 */
bool writeSidecarText(const std::vector<SSidecarMaterial> &materials, const std::vector<std::string> &keptEntries, std::string &text,
    std::string &error, const std::string &previousRoot = std::string());

/// A temporary file in the directory of a file it is to replace ('<path>.savingN', a name no file has), its content
/// flushed to the disk before it is closed, so that the replace never reaches the disk before the data. The file is
/// removed when the object goes, unless replace() put it in place: a save that stops at any step leaves nothing behind.
class CTempBeside
{
public:
	CTempBeside() { }
	~CTempBeside();
	/// Writes content; false with the reason when it cannot be written (nothing is left behind).
	bool write(const std::string &path, const std::string &content, std::string &error);
	/// Replaces the file with the temporary one (NLMISC::CFile::replaceFile); false with the reason when that fails,
	/// the temporary file removed and the file as before.
	bool replace(std::string &error);
	/// Removes the temporary file now.
	void discard();
	/// Its name; empty when nothing is written.
	const std::string &name() const { return m_Temp; }

private:
	CTempBeside(const CTempBeside &);
	CTempBeside &operator=(const CTempBeside &);
	std::string m_Path;
	std::string m_Temp;
};
/// Both steps.
bool writeFileReplacing(const std::string &path, const std::string &content, std::string &error);
/// The files a save of path that did not end left beside it: '<path>.savingN' (a save of the editor) and
/// '<path>.tmpN' (NLMISC::CFile::getTemporaryOutputFilename, the save of a .max file), absolute.
std::vector<std::string> leftSaveFiles(const std::string &path);
/// The bytes of a file; false when it cannot be read.
bool readFileBytes(const std::string &path, std::string &content);

/// The bytes of NL3D::CMaterial::serial of a material (the comparison of built materials). The stained
/// glass flag is not in them (the serial leaves it out): compare it on its own.
std::string materialBytes(const NL3D::CMaterial &material);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_SIDECAR_H */

/* end of file */
