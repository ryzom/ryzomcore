/**
 * \file sidecar.cpp
 * \brief See sidecar.h.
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

#include "sidecar.h"

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/string_common.h>

#include <cstdio>
#include <map>

#ifdef NL_OS_WINDOWS
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include "../../nel_gltf/gltf_material.h"
#include "../../nel_gltf/json_value.h"
#include "../../nel_gltf/nel_sidecar_name.h"

using NLGLTF::CJsonValue;
using NLMISC::toString;

namespace NLMTLDOC {

namespace {

std::string entryWhere(const std::string &where, uint index, const std::string &name)
{
	if (name.empty())
		return toString("%s, material %u", where.c_str(), index);
	return toString("%s, material %u '%s'", where.c_str(), index, name.c_str());
}

void addPrefixed(std::vector<std::string> &dst, const std::string &prefix, const std::vector<std::string> &src)
{
	for (size_t i = 0; i < src.size(); ++i)
		dst.push_back(prefix + src[i]);
}

/// Copies the members of an object for which owned does not hold, in their order, into another.
void copyMembers(const CJsonValue &from, CJsonValue &to, bool (*owned)(const std::string &))
{
	if (!from.isObject())
		return;
	for (size_t i = 0; i < from.members().size(); ++i)
	{
		const std::pair<std::string, CJsonValue *> &member = from.members()[i];
		if (owned(member.first))
			continue;
		std::string value;
		member.second->write(value);
		to.set(member.first.c_str())->parse(value);
	}
}

/// The members of a material entry the writer writes (sidecar.h).
bool isOwnedEntryMember(const std::string &key)
{
	return key == "name" || key == "pbrMetallicRoughness" || key == "alphaMode" || key == "alphaCutoff" || key == "doubleSided" || key == "extras";
}

bool isOwnedPbrMember(const std::string &key)
{
	return key == "baseColorFactor" || key == "metallicFactor" || key == "roughnessFactor";
}

bool isMaterialsMember(const std::string &key)
{
	return key == "materials";
}

/// The built keys and nel_material_script.
bool isOwnedExtrasKey(const std::string &key)
{
	return key.compare(0, 4, "nel_") == 0;
}

/// The NeL data of an entry's extras (an object, or none): the script object and the built keys, each
/// problem with the place at; stops says what the shape process does with built keys that do not decode.
void readEntryExtras(const CJsonValue *extras, const std::string &at, const std::string &stops, SSidecarEntry &e)
{
	for (size_t k = 0; extras && k < extras->members().size() && !e.HasNelKeys; ++k)
		e.HasNelKeys = isOwnedExtrasKey(extras->members()[k].first);
	const CJsonValue *script = extras ? extras->get(NLMTL::ScriptJsonKey) : nullptr;
	if (script)
	{
		e.HasScript = true;
		if (!NLMTL::scriptParamsFromJson(*script, e.ScriptParams, e.ScriptReport))
			addPrefixed(e.Errors, at + ": " + NLMTL::ScriptJsonKey + ": ", e.ScriptReport.Errors);
		e.ScriptParams.Name = e.Name;
		for (size_t k = 0; k < e.ScriptReport.UnknownKeys.size(); ++k)
			e.Warnings.push_back(at + ": " + NLMTL::ScriptJsonKey + " has the key '" + e.ScriptReport.UnknownKeys[k]
			    + "', which is no parameter of the NeL Material: it is not read and not written back");
		if (!e.ScriptReport.MissingKeys.empty())
		{
			std::string list;
			for (size_t k = 0; k < e.ScriptReport.MissingKeys.size(); ++k)
				list += (k ? ", " : "") + e.ScriptReport.MissingKeys[k];
			e.Warnings.push_back(at + ": " + NLMTL::ScriptJsonKey + " has no value for " + list + ": the default is used");
		}
		for (size_t k = 0; k < e.ScriptReport.OutOfRange.size(); ++k)
			e.Warnings.push_back(at + ": " + NLMTL::ScriptJsonKey + ": " + e.ScriptReport.OutOfRange[k]
			    + ", which the NeL Material script does not offer: it is kept as it is until it is edited");
	}
	const CJsonValue *flags = extras ? extras->get("nel_flags") : nullptr;
	if (flags)
	{
		e.HasBuilt = true;
		if (!flags->isInt())
		{
			e.BuiltError = "nel_flags is not an integer, so the export cannot check the material";
			e.Errors.push_back(at + ": " + e.BuiltError + ": write the flags of the material as an integer");
		}
		else
		{
			e.Built = new NL3D::CMaterial();
			std::string builtErr;
			if (!NLGLTF::materialFromExtras(*extras, *e.Built, &builtErr))
			{
				e.BuiltError = builtErr;
				e.Built = nullptr;
				e.Errors.push_back(at + ": the nel_* keys do not decode (" + builtErr + "), and " + stops
				    + ": repair the keys, or remove them to keep only the " + NLMTL::ScriptJsonKey + " object");
			}
		}
	}
}

/// The standard PBR view of a built material, as the .max converter writes it (textures left out, see
/// sidecar.h), then what other tools put into the view of previous (an entry, or NULL): the factors of
/// "pbrMetallicRoughness", "alphaMode" and "alphaCutoff" when they apply, "doubleSided" when true.
void addPbrView(const NL3D::CMaterial &built, CJsonValue &entry, const CJsonValue *previous)
{
	NL3D::CMaterial &m = const_cast<NL3D::CMaterial &>(built);
	NLMISC::CRGBA base = m.isLighted() ? m.getDiffuse() : m.getColor();
	CJsonValue *pbr = entry.setObject("pbrMetallicRoughness");
	CJsonValue *factor = pbr->setArray("baseColorFactor");
	factor->pushDouble(base.R / 255.0f);
	factor->pushDouble(base.G / 255.0f);
	factor->pushDouble(base.B / 255.0f);
	factor->pushDouble(base.A / 255.0f);
	pbr->setDouble("metallicFactor", 0.0f);
	pbr->setDouble("roughnessFactor", 1.0f);
	if (const CJsonValue *previousPbr = previous ? previous->get("pbrMetallicRoughness") : nullptr)
		copyMembers(*previousPbr, *pbr, isOwnedPbrMember);
	if (m.getBlend())
	{
		entry.setString("alphaMode", "BLEND");
	}
	else if (m.getAlphaTest())
	{
		entry.setString("alphaMode", "MASK");
		entry.setDouble("alphaCutoff", m.getAlphaTestThreshold());
	}
	if (m.getDoubleSided())
		entry.setBool("doubleSided", true);
}

} // namespace

std::string sidecarPathOf(const std::string &modelPath)
{
	// the rule of every tool (the import of mesh_utils finds the file by it)
	return NLGLTF::nelSidecarPathOf(modelPath);
}

bool isSidecarFileName(const std::string &path)
{
	return NLGLTF::isNelSidecarFileName(path);
}

const SSidecarEntry *SSidecarContent::find(const std::string &name) const
{
	if (name.empty())
		return nullptr;
	// exactly as written, as the loader binds (material_sidecar.h)
	for (size_t i = 0; i < Entries.size(); ++i)
		if (Entries[i].Name == name)
			return &Entries[i];
	return nullptr;
}

bool SSidecarContent::clean() const
{
	if (!Errors.empty())
		return false;
	for (size_t i = 0; i < Entries.size(); ++i)
		if (!Entries[i].Errors.empty())
			return false;
	return true;
}

bool readFileBytes(const std::string &path, std::string &content)
{
	content.clear();
	FILE *f = NLMISC::nlfopen(path, "rb");
	if (!f)
		return false;
	char buffer[65536];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		content.append(buffer, n);
	bool ok = !ferror(f);
	fclose(f);
	return ok;
}

void readSidecarFile(const std::string &path, SSidecarContent &content)
{
	content = SSidecarContent();
	if (!NLMISC::CFile::fileExists(path))
		return;
	std::string text;
	if (!readFileBytes(path, text))
	{
		content.Exists = true;
		content.Errors.push_back("The sidecar '" + path + "' cannot be read: check that the file is not locked and can be read");
		return;
	}
	parseSidecarText(text, "the sidecar '" + path + "'", content);
}

void parseSidecarText(const std::string &text, const std::string &where, SSidecarContent &content)
{
	content = SSidecarContent();
	content.Exists = true;
	content.Text = text;
	if (text.size() >= 3 && (uint8)text[0] == 0xef && (uint8)text[1] == 0xbb && (uint8)text[2] == 0xbf)
	{
		content.Errors.push_back(where + " starts with a UTF-8 byte order mark, which the export does not read: save it as UTF-8 without one");
		return;
	}
	CJsonValue root;
	std::string err;
	if (!root.parse(text, &err))
	{
		content.Errors.push_back(where + " is not valid JSON (" + err + "): repair it, or move it away to start the materials again");
		return;
	}
	if (!root.isObject())
	{
		content.Errors.push_back(where + " is not a glTF object: repair it, or move it away to start the materials again");
		return;
	}
	root.write(content.RootJson);
	// The NeL sidecar of a model may hold only its nodes (the properties of another tool): no material
	// entry is no error
	const CJsonValue *mats = root.get("materials");
	if (!mats)
		return;
	if (!mats->isArray())
	{
		content.Errors.push_back(where + " has a \"materials\" member that is not an array: repair it, or move it away to start the materials again");
		return;
	}

	std::map<std::string, std::string> namesByLower;
	for (size_t i = 0; i < mats->size(); ++i)
	{
		const CJsonValue *m = mats->at(i);
		SSidecarEntry e;
		e.Index = (uint)i;
		if (!m->isObject())
		{
			content.Errors.push_back(toString("%s, material %u is not an object", where.c_str(), (uint)i));
			continue;
		}
		m->write(e.Json);
		const CJsonValue *name = m->get("name");
		if (name && name->isString())
			e.Name = name->asString();
		const std::string at = entryWhere(where, (uint)i, e.Name);
		if (e.Name.empty())
		{
			content.Warnings.push_back(at + " has no name, so the export ignores it (it finds an entry by its name); it is kept as it is");
			content.Entries.push_back(e);
			continue;
		}
		const std::string lower = NLMISC::toLowerAscii(e.Name);
		std::map<std::string, std::string>::const_iterator seen = namesByLower.find(lower);
		if (seen != namesByLower.end())
		{
			if (seen->second == e.Name)
				content.Errors.push_back(at + ": the name is used by an earlier entry, which the export refuses: remove one of them");
			else
				content.Errors.push_back(at + ": the name differs only by letter case from the earlier entry '" + seen->second
				    + "', which the export refuses as ambiguous: remove or rename one of them");
		}
		else
		{
			namesByLower[lower] = e.Name;
		}

		const CJsonValue *extras = m->get("extras");
		if (extras && !extras->isObject())
		{
			e.Errors.push_back(at + ": \"extras\" is not an object");
			content.Entries.push_back(e);
			continue;
		}
		readEntryExtras(extras, at, "the export stops on them", e);
		if (!e.HasScript && !e.HasBuilt)
			e.Warnings.push_back(at + " has no nel_* extras, so the export ignores it and converts the material from the model");
		content.Entries.push_back(e);
	}
}

void parseModelMaterials(const CJsonValue &root, const std::string &where, SSidecarContent &content)
{
	content = SSidecarContent();
	content.Exists = true;
	const CJsonValue *mats = root.isObject() ? root.get("materials") : nullptr;
	if (!mats)
		return;
	if (!mats->isArray())
	{
		content.Errors.push_back(where + " has a \"materials\" member that is not an array: repair the file");
		return;
	}
	for (size_t i = 0; i < mats->size(); ++i)
	{
		const CJsonValue *m = mats->at(i);
		SSidecarEntry e;
		e.Index = (uint)i;
		if (!m->isObject())
		{
			content.Errors.push_back(toString("%s, material %u is not an object: repair the file", where.c_str(), (uint)i));
			content.Entries.push_back(e);
			continue;
		}
		m->write(e.Json);
		const CJsonValue *name = m->get("name");
		if (name && name->isString())
			e.Name = name->asString();
		// extras of another type than an object are another tool's: no NeL data
		const CJsonValue *extras = m->get("extras");
		if (extras && extras->isObject())
			readEntryExtras(extras, entryWhere(where, (uint)i, e.Name), "the export stops on them", e);
		content.Entries.push_back(e);
	}
}

void nelMembersOf(const std::string &entryJson, CJsonValue &members)
{
	members.parse("{}");
	CJsonValue entry;
	if (!entry.parse(entryJson))
		return;
	const CJsonValue *extras = entry.get("extras");
	if (!extras || !extras->isObject())
		return;
	for (size_t i = 0; i < extras->members().size(); ++i)
	{
		const std::pair<std::string, CJsonValue *> &member = extras->members()[i];
		if (!isOwnedExtrasKey(member.first))
			continue;
		std::string value;
		member.second->write(value);
		members.set(member.first.c_str())->parse(value);
	}
}

std::vector<std::string> foreignMembersOf(const std::string &entryJson)
{
	std::vector<std::string> foreign;
	CJsonValue entry;
	if (!entry.parse(entryJson) || !entry.isObject())
		return foreign;
	for (size_t i = 0; i < entry.members().size(); ++i)
	{
		const std::pair<std::string, CJsonValue *> &member = entry.members()[i];
		if (member.first == "extras" && member.second->isObject())
		{
			for (size_t k = 0; k < member.second->members().size(); ++k)
			{
				if (!isOwnedExtrasKey(member.second->members()[k].first))
					foreign.push_back("extras." + member.second->members()[k].first);
			}
		}
		else if (member.first != "name")
		{
			foreign.push_back(member.first);
		}
	}
	return foreign;
}

bool addNelMembers(const NL3D::CMaterial &built, const NLMTL::CMaterialParams &params, CJsonValue &object, std::string &error)
{
	std::string err;
	if (!NLGLTF::materialToExtras(built, object, &err))
	{
		error = "it cannot be written as nel_* keys: " + err;
		return false;
	}
	std::vector<std::string> warnings;
	NLMTL::scriptParamsToJson(params, *object.setObject(NLMTL::ScriptJsonKey), &warnings);
	if (!warnings.empty())
	{
		error = warnings[0];
		return false;
	}
	return true;
}

std::string entryJsonOf(const std::string &name, const NL3D::CMaterial *built, const CJsonValue &nelMembers)
{
	CJsonValue entry(CJsonValue::Object);
	entry.setString("name", name);
	if (built)
		addPbrView(*built, entry, nullptr);
	CJsonValue *extras = entry.setObject("extras");
	for (size_t i = 0; i < nelMembers.members().size(); ++i)
	{
		std::string value;
		nelMembers.members()[i].second->write(value);
		extras->set(nelMembers.members()[i].first.c_str())->parse(value);
	}
	std::string text;
	entry.write(text);
	return text;
}

bool isEmptySidecarShell(const std::string &text)
{
	CJsonValue root;
	if (!root.parse(text) || !root.isObject())
		return false;
	for (size_t i = 0; i < root.members().size(); ++i)
	{
		const std::pair<std::string, CJsonValue *> &member = root.members()[i];
		if (member.first != "asset" || !member.second->isObject())
			return false;
		for (size_t k = 0; k < member.second->members().size(); ++k)
			if (member.second->members()[k].first != "version" && member.second->members()[k].first != "generator")
				return false;
	}
	return true;
}

bool writeSidecarText(const std::vector<SSidecarMaterial> &materials, const std::vector<std::string> &keptEntries, std::string &text,
    std::string &error, const std::string &previousRoot)
{
	text.clear();
	// What the file held besides the materials stays: other top-level members, the other members of
	// asset (its extras among them)
	CJsonValue root(CJsonValue::Object);
	if (!previousRoot.empty())
	{
		std::string err;
		if (!root.parse(previousRoot, &err) || !root.isObject())
		{
			error = "The sidecar read before does not parse again (" + err + ")";
			return false;
		}
	}
	CJsonValue *asset = root.ensureObject("asset");
	asset->setString("version", "2.0");
	asset->setString("generator", "NeL Material Editor");
	CJsonValue *array = root.setArray("materials");

	std::map<std::string, std::string> names;
	for (size_t i = 0; i < materials.size(); ++i)
	{
		const SSidecarMaterial &material = materials[i];
		if (material.Name.empty())
		{
			error = toString("Material %u has no name, and the sidecar finds a material by its name: name the material", (uint)i);
			return false;
		}
		const std::string lower = NLMISC::toLowerAscii(material.Name);
		if (names.find(lower) != names.end())
		{
			error = names[lower] == material.Name
			    ? "Two materials are named '" + material.Name + "', and the sidecar finds a material by its name: rename one of them"
			    : "The materials '" + names[lower] + "' and '" + material.Name
			        + "' have names that differ only by letter case, which the export refuses in a sidecar as ambiguous: rename one of them";
			return false;
		}
		names[lower] = material.Name;

		if (material.Verbatim)
		{
			std::string err;
			if (!array->push()->parse(material.Previous, &err))
			{
				error = "The sidecar entry of '" + material.Name + "' read before does not parse again (" + err + ")";
				return false;
			}
			continue;
		}

		// The entry it was read from: what the writer does not own is kept
		CJsonValue previous(CJsonValue::Object);
		if (!material.Previous.empty())
		{
			std::string err;
			if (!previous.parse(material.Previous, &err) || !previous.isObject())
			{
				error = "The sidecar entry of '" + material.Name + "' read before does not parse again (" + err + ")";
				return false;
			}
		}

		// One layout, so that what a save wrote is written again byte for byte: the name, the members
		// of other tools in their order, the PBR view, the alpha mode, the sides, the extras
		CJsonValue *entry = array->push();
		entry->setString("name", material.Name);
		copyMembers(previous, *entry, isOwnedEntryMember);

		// The standard PBR view, as the .max converter writes it (textures left out, see sidecar.h),
		// then what other tools put into it
		addPbrView(material.Built, *entry, &previous);

		// the extras keys of other tools, then the editor's own
		CJsonValue *extras = entry->setObject("extras");
		if (const CJsonValue *previousExtras = previous.get("extras"))
			copyMembers(*previousExtras, *extras, isOwnedExtrasKey);
		std::string err;
		if (!NLGLTF::materialToExtras(material.Built, *extras, &err))
		{
			error = "The material '" + material.Name + "' cannot be written as nel_* keys: " + err;
			return false;
		}
		std::vector<std::string> warnings;
		NLMTL::scriptParamsToJson(material.Params, *extras->setObject(NLMTL::ScriptJsonKey), &warnings);
		if (!warnings.empty())
		{
			error = "The material '" + material.Name + "': " + warnings[0]
			    + ". The sidecar stores colors with 8 bits per channel: pick the color again in the color selector";
			return false;
		}
	}
	for (size_t i = 0; i < keptEntries.size(); ++i)
	{
		std::string err;
		CJsonValue *kept = array->push();
		if (!kept->parse(keptEntries[i], &err))
		{
			error = toString("A kept sidecar entry does not parse again (%s)", err.c_str());
			return false;
		}
		// an entry the editor keeps as it was, beside the materials it writes: one name, or two that differ only by
		// letter case, would make the file one the loader refuses as ambiguous
		const CJsonValue *name = kept->get("name");
		if (!name || !name->isString() || name->asString().empty())
			continue;
		const std::string lower = NLMISC::toLowerAscii(name->asString());
		std::map<std::string, std::string>::const_iterator other = names.find(lower);
		if (other != names.end())
		{
			error = "The sidecar entry '" + name->asString() + "', which matches no material of the model and is kept as it is, and the material '"
			    + other->second + "' have names that " + (other->second == name->asString() ? "are the same" : "differ only by letter case")
			    + ", which the export refuses in a sidecar as ambiguous: remove or rename the entry in the sidecar";
			return false;
		}
		names[lower] = name->asString();
	}
	// a sidecar whose materials all went elsewhere has no materials array
	if (materials.empty() && keptEntries.empty())
	{
		CJsonValue without(CJsonValue::Object);
		copyMembers(root, without, isMaterialsMember);
		without.writePretty(text, "  ");
	}
	else
	{
		root.writePretty(text, "  ");
	}
	text += "\n";
	return true;
}

namespace {

/// A value of an entry in a message: a number as it reads, anything else as its JSON.
std::string shownValue(const CJsonValue &value)
{
	if (value.isNumber() && !value.isInt())
		return NLGLTF::formatJsonDouble(value.asDouble());
	std::string text;
	value.write(text);
	return text;
}

bool isHexText(const std::string &text)
{
	if (text.size() != 6 && text.size() != 8)
		return false;
	return text.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
}

void addReplaced(std::vector<SSidecarReplaced> &out, SSidecarReplaced::TGroup group, const std::string &member, const CJsonValue *inFile,
    const CJsonValue *written)
{
	SSidecarReplaced r;
	r.Group = group;
	r.Member = member;
	if (inFile)
		r.InFile = shownValue(*inFile);
	if (written)
		r.Written = shownValue(*written);
	out.push_back(r);
}

/// Where a value of the file and the value a save writes in its place differ, by what they say (sidecarReplacedValues):
/// numbers as 32-bit floats (two whole numbers as integers), an array of the same length element by element, colors as
/// hex text whatever the case of their letters, anything else by its JSON.
void addWhereReplaced(std::vector<SSidecarReplaced> &out, SSidecarReplaced::TGroup group, const std::string &member, const CJsonValue &inFile,
    const CJsonValue &written)
{
	if (inFile.isNumber() && written.isNumber())
	{
		const bool same = inFile.isInt() && written.isInt() ? inFile.asInt() == written.asInt() : (float)inFile.asDouble() == (float)written.asDouble();
		if (!same)
			addReplaced(out, group, member, &inFile, &written);
		return;
	}
	if (inFile.isArray() && written.isArray() && inFile.size() == written.size())
	{
		for (size_t i = 0; i < inFile.size(); ++i)
			addWhereReplaced(out, group, member + toString("[%u]", (uint)i), *inFile.at(i), *written.at(i));
		return;
	}
	if (inFile.isString() && written.isString() && isHexText(inFile.asString()) && isHexText(written.asString())
	    && NLMISC::toLowerAscii(inFile.asString()) == NLMISC::toLowerAscii(written.asString()))
		return;
	std::string a, b;
	inFile.write(a);
	written.write(b);
	if (a != b)
		addReplaced(out, group, member, &inFile, &written);
}

} // namespace

bool sidecarReplacedValues(const SSidecarMaterial &material, std::vector<SSidecarReplaced> &replaced, bool &withoutBuiltKeys, std::string &error,
    const CJsonValue *inFile)
{
	replaced.clear();
	withoutBuiltKeys = false;
	// (a new entry replaces nothing)
	if (material.Previous.empty())
		return true;
	CJsonValue parsed;
	std::string err;
	if (!inFile && (!parsed.parse(material.Previous, &err) || !parsed.isObject()))
	{
		error = "The sidecar entry of '" + material.Name + "' read before does not parse again (" + err + ")";
		return false;
	}
	if (inFile && !inFile->isObject())
	{
		error = "The sidecar entry of '" + material.Name + "' is no object in the file";
		return false;
	}
	const CJsonValue &previous = inFile ? *inFile : parsed;
	std::string text;
	if (!writeSidecarText(std::vector<SSidecarMaterial>(1, material), std::vector<std::string>(), text, error))
		return false;
	CJsonValue root;
	const CJsonValue *materials = root.parse(text, &err) ? root.get("materials") : nullptr;
	const CJsonValue *written = materials && materials->isArray() && materials->size() == 1 ? materials->at(0) : nullptr;
	if (!written || !written->isObject())
	{
		error = "The entry written for '" + material.Name + "' does not read back (" + err + ")";
		return false;
	}

	// The standard glTF view: the members the file has. One the save does not write goes, which changes what the entry
	// says unless the file gives it the value glTF takes without it
	static const struct
	{
		const char *Key;
		const char *Default;
	} s_Alone[] = { { "alphaMode", "\"OPAQUE\"" }, { "alphaCutoff", "0.5" }, { "doubleSided", "false" } };
	for (size_t i = 0; i < sizeof(s_Alone) / sizeof(s_Alone[0]); ++i)
	{
		const CJsonValue *was = previous.get(s_Alone[i].Key);
		if (!was)
			continue;
		if (const CJsonValue *now = written->get(s_Alone[i].Key))
		{
			addWhereReplaced(replaced, SSidecarReplaced::GroupView, s_Alone[i].Key, *was, *now);
			continue;
		}
		CJsonValue without;
		without.parse(s_Alone[i].Default);
		std::vector<SSidecarReplaced> fromDefault;
		addWhereReplaced(fromDefault, SSidecarReplaced::GroupView, s_Alone[i].Key, *was, without);
		if (!fromDefault.empty())
			addReplaced(replaced, SSidecarReplaced::GroupView, s_Alone[i].Key, was, nullptr);
	}
	if (const CJsonValue *view = previous.get("pbrMetallicRoughness"))
	{
		const CJsonValue *now = written->get("pbrMetallicRoughness");
		static const char *const s_Factors[] = { "baseColorFactor", "metallicFactor", "roughnessFactor" };
		if (!view->isObject())
		{
			// (the writer takes what is no object for nothing, and writes its own)
			addReplaced(replaced, SSidecarReplaced::GroupView, "pbrMetallicRoughness", view, now);
		}
		else
		{
			for (size_t i = 0; now && i < sizeof(s_Factors) / sizeof(s_Factors[0]); ++i)
			{
				const CJsonValue *was = view->get(s_Factors[i]), *factor = now->get(s_Factors[i]);
				if (was && factor)
					addWhereReplaced(replaced, SSidecarReplaced::GroupView, std::string("pbrMetallicRoughness.") + s_Factors[i], *was, *factor);
			}
		}
	}

	// The built keys: by the material they build
	const CJsonValue *extras = previous.get("extras"), *nowExtras = written->get("extras");
	if (!nowExtras || !nowExtras->isObject())
	{
		error = "The entry written for '" + material.Name + "' has no extras";
		return false;
	}
	withoutBuiltKeys = !extras || !extras->isObject() || !extras->get("nel_flags");
	bool sameMaterial = false;
	if (!withoutBuiltKeys)
	{
		NL3D::CMaterial builtInFile;
		std::string builtErr;
		if (!NLGLTF::materialFromExtras(*extras, builtInFile, &builtErr))
		{
			error = "The nel_* keys of the sidecar entry of '" + material.Name + "' do not decode (" + builtErr + ")";
			return false;
		}
		sameMaterial = materialBytes(builtInFile) == materialBytes(material.Built) && builtInFile.getStainedGlassWindow() == material.Built.getStainedGlassWindow();
	}
	// Key by key: where the keys build another material, each key that differs; where they build the same one, or the
	// export passes the entry by, the keys the export does not read and the save takes out or writes otherwise
	const std::string script = NLMTL::ScriptJsonKey;
	const SSidecarReplaced::TGroup group = withoutBuiltKeys || sameMaterial ? SSidecarReplaced::GroupUnread : SSidecarReplaced::GroupBuilt;
	for (size_t i = 0; extras && extras->isObject() && i < extras->members().size(); ++i)
	{
		const std::string &key = extras->members()[i].first;
		if (!isOwnedExtrasKey(key) || key == script)
			continue;
		const CJsonValue *now = nowExtras->get(key.c_str());
		if (!now)
			addReplaced(replaced, group, "extras." + key, extras->members()[i].second, nullptr);
		else if (!sameMaterial)
			addWhereReplaced(replaced, group, "extras." + key, *extras->members()[i].second, *now);
	}
	for (size_t i = 0; !withoutBuiltKeys && !sameMaterial && i < nowExtras->members().size(); ++i)
	{
		const std::string &key = nowExtras->members()[i].first;
		if (isOwnedExtrasKey(key) && key != script && !extras->get(key.c_str()))
			addReplaced(replaced, SSidecarReplaced::GroupBuilt, "extras." + key, nullptr, nowExtras->members()[i].second);
	}
	return true;
}

CTempBeside::~CTempBeside()
{
	discard();
}

void CTempBeside::discard()
{
	if (!m_Temp.empty() && NLMISC::CFile::fileExists(m_Temp))
		NLMISC::CFile::deleteFile(m_Temp);
	m_Temp.clear();
}

bool CTempBeside::write(const std::string &path, const std::string &content, std::string &error)
{
	discard();
	m_Path = path;
	const std::string dir = NLMISC::CFile::getPath(path);
	if (!dir.empty() && !NLMISC::CFile::isDirectory(dir))
	{
		error = "The folder '" + dir + "' does not exist";
		return false;
	}
	std::string temp;
	for (uint i = 0; i < 1000 && temp.empty(); ++i)
	{
		std::string candidate = path + toString(".saving%u", i);
		if (!NLMISC::CFile::fileExists(candidate))
			temp = candidate;
	}
	if (temp.empty())
	{
		error = "Cannot find a free temporary name beside '" + path + "' ('" + path + ".saving0' to 999 exist): remove those files";
		return false;
	}
	FILE *f = NLMISC::nlfopen(temp, "wb");
	if (!f)
	{
		error = "Cannot create '" + temp + "' to write '" + path + "': check that the folder can be written";
		return false;
	}
	m_Temp = temp;
	bool ok = content.empty() || fwrite(content.data(), 1, content.size(), f) == content.size();
	ok = fflush(f) == 0 && ok;
	// on the disk before the replace that names it
#ifdef NL_OS_WINDOWS
	ok = ok && _commit(_fileno(f)) == 0;
#else
	ok = ok && fsync(fileno(f)) == 0;
#endif
	ok = fclose(f) == 0 && ok;
	if (!ok)
	{
		discard();
		error = "Writing '" + temp + "' failed (disk full?): '" + path + "' is as before";
		return false;
	}
	return true;
}

bool CTempBeside::replace(std::string &error)
{
	if (m_Temp.empty())
	{
		error = "Nothing was written to replace '" + m_Path + "' with: it is as before";
		return false;
	}
	if (!NLMISC::CFile::replaceFile(m_Path, m_Temp))
	{
		discard();
		error = "Cannot replace '" + m_Path + "' (another program has it open, or it is read-only): it is as before";
		return false;
	}
	m_Temp.clear();
#ifndef NL_OS_WINDOWS
	// the rename reaches the disk with the folder's flush
	std::string dir = NLMISC::CFile::getPath(m_Path);
	if (dir.empty())
		dir = ".";
	const int fd = open(dir.c_str(), O_RDONLY);
	if (fd >= 0)
	{
		fsync(fd);
		close(fd);
	}
#endif
	return true;
}

bool writeFileReplacing(const std::string &path, const std::string &content, std::string &error)
{
	CTempBeside temp;
	return temp.write(path, content, error) && temp.replace(error);
}

std::vector<std::string> leftSaveFiles(const std::string &path)
{
	std::vector<std::string> left;
	// the names as the file system compares them
	const auto fold = [](const std::string &name) {
#ifdef NL_OS_WINDOWS
		return NLMISC::toLowerAscii(name);
#else
		return name;
#endif
	};
	const std::string dir = NLMISC::CFile::getPath(path);
	const std::string name = fold(NLMISC::CFile::getFilename(path));
	if (name.empty())
		return left;
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir.empty() ? std::string(".") : dir, false, false, true, files);
	for (size_t i = 0; i < files.size(); ++i)
	{
		const std::string file = fold(NLMISC::CFile::getFilename(files[i]));
		if (file.size() <= name.size() || file.compare(0, name.size(), name) != 0)
			continue;
		const std::string rest = file.substr(name.size());
		std::string::size_type digits = 0;
		if (rest.compare(0, 7, ".saving") == 0)
			digits = 7;
		else if (rest.compare(0, 4, ".tmp") == 0)
			digits = 4;
		else
			continue;
		if (rest.size() == digits || rest.find_first_not_of("0123456789", digits) != std::string::npos)
			continue;
		left.push_back(files[i]);
	}
	return left;
}

std::string materialBytes(const NL3D::CMaterial &material)
{
	NL3D::CMaterial copy = material;
	NLMISC::CMemStream s(false);
	copy.serial(s);
	return std::string((const char *)s.buffer(), (size_t)s.length());
}

} /* namespace NLMTLDOC */

/* end of file */
