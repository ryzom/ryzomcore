/**
 * \file gltf_json_patch.h
 * \brief Surgical edits of the "extras" objects of the materials of a glTF file (.gltf or .glb): every
 * byte outside the replaced spans stays as it was, numbers the edit does not own are never written
 * again, and what is inserted follows the layout of the file (its indent unit, line ends and
 * separators; compact when the file is compact).
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The JSON is read by a tokenizer that records the byte offsets of the members it walks: the root
 * object, its "materials" array, each material object and its "extras" object. Its strings and
 * numbers follow the rules of CJsonValue::parse (parseJsonString, parseJsonNumber: no unescaped
 * control character, valid UTF-8, surrogates only in pairs, finite numbers). A text that starts with a UTF-8 byte
 * order mark is refused: the glTF importer of the shape process does not read such a file.
 *
 * A .glb is a 12-byte header (magic "glTF", version 2, total length) and chunks (length, type,
 * data); the first chunk is the JSON. Writing a .glb rewrites the JSON chunk with the edited text,
 * padded with spaces to a multiple of four bytes (the format's rule), fixes the chunk length and the
 * total length, and copies every byte after the JSON chunk (the binary chunk and any other) as it was.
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

#ifndef NL_GLTF_JSON_PATCH_H
#define NL_GLTF_JSON_PATCH_H

#include <nel/misc/types_nl.h>

#include <string>
#include <utility>
#include <vector>

namespace NLGLTF {

class CJsonValue;

/// Where the JSON text of a glTF file lies in its bytes.
struct SGltfContainer
{
	/// A .glb container (the bytes start with "glTF").
	bool Binary;
	/// The JSON text: all of a .gltf; the data of the first chunk of a .glb, its padding included.
	size_t JsonBegin;
	size_t JsonEnd;

	SGltfContainer()
	    : Binary(false)
	    , JsonBegin(0)
	    , JsonEnd(0)
	{
	}
};

/// Finds the JSON text of the bytes of a glTF file. A .glb must have version 2, a first chunk of type
/// JSON and lengths that agree with the bytes; a text file must not start with a UTF-8 byte order mark.
/// False, with the reason, otherwise.
bool splitGltfBytes(const std::string &bytes, SGltfContainer &container, std::string &error);

/// The JSON text of the bytes of a glTF file (splitGltfBytes).
bool gltfJsonText(const std::string &bytes, std::string &json, std::string &error);

/// Where the chunks after the JSON chunk of a .glb start (container from splitGltfBytes of the same bytes): right
/// after it, as the format pads every chunk to four bytes. A JSON chunk whose length does not count that padding was
/// written with the padding after it or with none: of the two places, the one from which the chunks run whole to the
/// end of the file. False, with the reason, when that is both or neither.
bool glbChunksBegin(const std::string &bytes, const SGltfContainer &container, size_t &begin, std::string &error);

/// The bytes of a glTF file with json in place of its JSON text (container from splitGltfBytes of the
/// same bytes): for a .gltf the text itself; for a .glb the header and the JSON chunk written again
/// (json padded with spaces to a multiple of four bytes, after its own trailing spaces are taken off),
/// and every chunk after it as it was, from where glbChunksBegin finds them (a padding the old chunk did not
/// count is not kept). False, with the reason, when glbChunksBegin cannot tell where they start.
bool joinGltfBytes(const std::string &bytes, const SGltfContainer &container, const std::string &json, std::string &out, std::string &error);

/// The chunks of a .glb as the format has them: after the header the JSON chunk, then at most one binary chunk
/// (the buffer of the file that has no "uri"), then chunks of other types, which a reader passes by.
struct SGlbChunks
{
	/// The data of the JSON chunk, its padding included.
	size_t JsonBegin;
	size_t JsonEnd;
	/// The file has a binary chunk.
	bool HasBin;
	/// Its data, the padding included.
	size_t BinBegin;
	size_t BinEnd;

	SGlbChunks()
	    : JsonBegin(0)
	    , JsonEnd(0)
	    , HasBin(false)
	    , BinBegin(0)
	    , BinEnd(0)
	{
	}
};

/// Whether the bytes start as a .glb does (the magic "glTF"): what splitGltfBytes takes for a container.
bool isGlbBytes(const std::string &bytes);

/// Reads the chunks of a .glb and holds the whole container to the format, where splitGltfBytes finds the JSON
/// text and looks no further: the magic, version 2, the length of the header that of the bytes, every chunk whole
/// inside the file and of a length that is a multiple of four (the format pads each chunk to four bytes), the JSON
/// chunk first and the only one, the binary chunk the second chunk when there is one, and the only one. False,
/// with what is wrong and where, otherwise. For a reader that takes the buffer of the file from its binary chunk
/// (the export of a glTF of the .max converter); joinGltfBytes writes a container that reads so again.
bool readGlbChunks(const std::string &bytes, SGlbChunks &chunks, std::string &error);

/// How the text of a file is laid out, for what an edit inserts.
struct SJsonStyle
{
	/// Object members and array elements on lines of their own.
	bool Pretty;
	/// "\n" or "\r\n".
	std::string LineEnd;
	/// One level of indentation (Pretty).
	std::string Indent;
	/// Between a key and its value (": " or ":").
	std::string KeySeparator;
	/// Between two members on one line (", " or ","; compact objects).
	std::string ItemSeparator;

	SJsonStyle()
	    : Pretty(false)
	    , LineEnd("\n")
	    , Indent("  ")
	    , KeySeparator(":")
	    , ItemSeparator(",")
	{
	}
};

/// The place of one object member in the JSON text.
struct SJsonMemberSpan
{
	/// The key as decoded (escapes resolved).
	std::string Key;
	/// The opening quote of the key.
	size_t KeyBegin;
	/// The value: its first character and the position after its last one.
	size_t ValueBegin;
	size_t ValueEnd;
	/// The first character of the value ('{', '[', '"', 't', 'f', 'n', or the first of a number).
	char ValueKind;

	SJsonMemberSpan()
	    : KeyBegin(0)
	    , ValueBegin(0)
	    , ValueEnd(0)
	    , ValueKind(0)
	{
	}
};

/// The place of an object in the JSON text: '{' at Begin, End after the '}'.
struct SJsonObjectSpan
{
	size_t Begin;
	size_t End;
	std::vector<SJsonMemberSpan> Members;

	SJsonObjectSpan()
	    : Begin(0)
	    , End(0)
	{
	}
	/// The index of the first member with the key, -1 without one.
	sint find(const std::string &key) const;
	/// How many members have the key.
	uint count(const std::string &key) const;
};

/// One material of the "materials" array as the tokenizer found it.
struct SGltfMaterialSpan
{
	/// The element is an object (its members are in Object).
	bool IsObject;
	/// The element's value: [Begin, End) in the JSON text (Object.Begin and End for an object).
	size_t Begin;
	size_t End;
	SJsonObjectSpan Object;
	/// The member "extras" of the object, -1 without one.
	sint Extras;
	/// The object has more than one "extras" member (it cannot be edited: which one counts is not
	/// defined).
	bool DuplicateExtras;
	/// The extras value is an object (its members are in ExtrasObject).
	bool ExtrasIsObject;
	SJsonObjectSpan ExtrasObject;

	SGltfMaterialSpan()
	    : IsObject(false)
	    , Begin(0)
	    , End(0)
	    , Extras(-1)
	    , DuplicateExtras(false)
	    , ExtrasIsObject(false)
	{
	}
};

/// One node of the "nodes" array as the tokenizer found it: the element and its "extras", as for a material.
typedef SGltfMaterialSpan SGltfNodeSpan;

/// One primitive of a mesh of the "meshes" array as the tokenizer found it.
struct SGltfPrimitiveSpan
{
	/// The element is an object (its members are in Object).
	bool IsObject;
	SJsonObjectSpan Object;
	/// The member "material" of the object, -1 without one; the object has it more than once.
	sint Material;
	bool DuplicateMaterial;

	SGltfPrimitiveSpan()
	    : IsObject(false)
	    , Material(-1)
	    , DuplicateMaterial(false)
	{
	}
};

/**
 * The edits of the material extras of one glTF file, of the materials of its mesh primitives and of the
 * extras of its nodes. init() reads the bytes; setExtras() and setNelKeys() record edits (one per material),
 * setPrimitiveMaterial() one per primitive, setNodeExtrasMembers() one per node; apply() gives the new bytes.
 * Offsets are in the JSON text (json()); for a .gltf they are the offsets in the file.
 */
class CGltfExtrasPatch
{
public:
	/// One recorded replacement: the text [Begin, End) of the JSON text becomes Text.
	struct SEdit
	{
		size_t Begin;
		size_t End;
		std::string Text;
		/// The material it belongs to.
		uint Material;

		SEdit()
		    : Begin(0)
		    , End(0)
		    , Material(0)
		{
		}
	};

	CGltfExtrasPatch();

	/// Reads the bytes of a glTF file and finds its materials. False, with the reason (where in the
	/// text), for bytes that are not a glTF this can edit: not JSON, no root object, a "materials"
	/// member that is not an array or that the root has twice.
	bool init(const std::string &bytes, std::string &error);

	bool binary() const { return m_Container.Binary; }
	const std::string &json() const { return m_Json; }
	const SGltfContainer &container() const { return m_Container; }
	/// The layout of the file (from its root object).
	const SJsonStyle &style() const { return m_Style; }
	const SJsonObjectSpan &root() const { return m_Root; }
	/// The root has a "materials" array.
	bool hasMaterials() const { return m_HasMaterials; }
	/// The "materials" member of the root, -1 without one.
	sint materialsMember() const { return m_MaterialsMember; }
	uint numMaterials() const { return (uint)m_Materials.size(); }
	const SGltfMaterialSpan &material(uint index) const { return m_Materials[index]; }

	/// The extras of a material become extras (an object): the value of its "extras" member is
	/// replaced, or the member is added at the end of the material.
	bool setExtras(uint material, const CJsonValue &extras, std::string &error);
	/// In the extras of a material: every member whose key starts with "nel_" goes, the members of
	/// nelMembers (an object; keys that start with "nel_") are added after the other members, which
	/// stay byte for byte. An extras whose NeL members go and that keeps nothing else goes with them
	/// (the "extras" member is removed); one without NeL members and without new ones is not touched;
	/// a material without extras gets one with the new members.
	bool setNelKeys(uint material, const CJsonValue &nelMembers, std::string &error);

	/// The "meshes" member of the root, -1 without one; the primitives of each mesh (empty for a mesh that is
	/// not an object or has no "primitives" array). meshesProblem says why the meshes cannot be edited (the
	/// member or a mesh of another type than the glTF gives), empty when they can.
	sint meshesMember() const { return m_MeshesMember; }
	uint numMeshes() const { return (uint)m_Primitives.size(); }
	/// A mesh as the tokenizer found it (no members for a mesh that is not an object).
	const SJsonObjectSpan &mesh(uint mesh) const { return m_Meshes[mesh]; }
	uint numPrimitives(uint mesh) const { return mesh < m_Primitives.size() ? (uint)m_Primitives[mesh].size() : 0; }
	const SGltfPrimitiveSpan &primitive(uint mesh, uint index) const { return m_Primitives[mesh][index]; }
	const std::string &meshesProblem() const { return m_MeshesProblem; }
	/// The material index a primitive names (-1 for none); false, with the reason, when the value is not a
	/// material index.
	bool primitiveMaterial(uint mesh, uint index, sint &material, std::string &error) const;
	/// A primitive takes material (an index of the "materials" array): the value of its "material" member is
	/// replaced, or the member is added at the end of the primitive; -1 takes the member away (the primitive
	/// has no material then). Every other byte stays. False, with the reason, for a primitive this cannot edit
	/// (see meshesProblem, a "material" given twice or of another type) or one edited already in this patch.
	bool setPrimitiveMaterial(uint mesh, uint index, sint material, std::string &error);

	/// The "nodes" member of the root, -1 without one, and its elements. nodesProblem says why the nodes cannot be
	/// edited (the member given twice, or of another type than an array), empty when they can.
	sint nodesMember() const { return m_NodesMember; }
	uint numNodes() const { return (uint)m_Nodes.size(); }
	const SGltfNodeSpan &node(uint index) const { return m_Nodes[index]; }
	const std::string &nodesProblem() const { return m_NodesProblem; }
	/// Why setNodeExtrasMembers cannot edit a node (it is not an object, its "extras" is given twice or is not an
	/// object, there is no such node); empty when it can.
	std::string nodeProblem(uint node) const;
	/// Members of the extras of a node, each by its key: its value, or NULL for a member that goes. The value of a
	/// member the extras have is replaced; one they have not is added after their other members, in the order
	/// given (a node without extras gets one); a member that goes is taken out, and an extras that keeps nothing
	/// goes with it. Every other byte stays, and a node that has none of the members that go is not touched. False,
	/// with the reason, for a node this cannot edit (nodeProblem), a key given twice or that the extras have
	/// twice, or a node edited already in this patch.
	bool setNodeExtrasMembers(uint node, const std::vector<std::pair<std::string, const CJsonValue *> > &members, std::string &error);
	/// The same, where the new value of the member keepIn, an object in the place of the object the extras have under
	/// that key, is followed by members of the object it replaces, each by its text in the file (its key and its value
	/// as they are written, every byte kept), in their order there: those whose keys keep names. For a writer that
	/// keeps what it does not own of an object it writes again (keptNodePropsMembers of gltf_node_props.h). False, with
	/// the reason, as above, and for a member of keep that the object replaced does not have once or that the new value
	/// has too, and for a keepIn that is not an object the extras have and members give an object for.
	bool setNodeExtrasMembers(uint node, const std::vector<std::pair<std::string, const CJsonValue *> > &members, const std::string &keepIn,
	    const std::vector<std::string> &keep, std::string &error);
	/// The members of the object whose '{' is at pos in the JSON text (a member of the extras of a node, say), as init
	/// records those of the extras; false, with the reason, when there is no object there.
	bool objectSpan(size_t pos, SJsonObjectSpan &object, std::string &error) const;

	const std::vector<SEdit> &edits() const { return m_Edits; }
	void clearEdits();

	/// The JSON text with the edits, and the file bytes (a .glb with its JSON chunk written again).
	bool applyText(std::string &text, std::string &error) const;
	bool apply(std::string &bytes, std::string &error) const;

	/// The text of a value in the layout of the file: compact, or pretty with indent as the indentation
	/// of the line the value starts on (its members one level deeper). Arrays of numbers, strings,
	/// booleans and nulls stay on one line.
	std::string formatValue(const CJsonValue &value, bool pretty, const std::string &indent) const;

private:
	/// The text of an object in the layout of the file (formatValue), its members followed by the members of raw, each
	/// a text "key": value as it is to be written.
	std::string formatObject(const CJsonValue &value, const std::vector<std::string> &raw, bool pretty, const std::string &indent) const;
	bool editable(uint material, std::string &error) const;
	/// Whether the members of an object are on lines of their own, and the indentation of its members.
	bool objectIsPretty(const SJsonObjectSpan &object, std::string &memberIndent) const;
	/// The whitespace that starts the line holding pos.
	std::string lineIndentAt(size_t pos) const;
	/// The separator between two members of a compact object (from the object, or the file's).
	std::string itemSeparatorOf(const SJsonObjectSpan &object) const;
	/// The text of one member "key": value, written for the object.
	std::string memberText(const std::string &key, const CJsonValue &value, bool pretty, const std::string &memberIndent) const;
	/// Edits that remove the members of an object that remove holds, and insert text after its last
	/// kept member; at least one member is kept.
	void removeAndAppend(const SJsonObjectSpan &object, const std::vector<bool> &remove, const std::string &append, uint material,
	    std::vector<SEdit> &edits) const;
	void addEdits(std::vector<SEdit> &edits);

	std::string m_Bytes;
	std::string m_Json;
	SGltfContainer m_Container;
	SJsonStyle m_Style;
	SJsonObjectSpan m_Root;
	bool m_HasMaterials;
	sint m_MaterialsMember;
	std::vector<SGltfMaterialSpan> m_Materials;
	std::vector<SEdit> m_Edits;
	std::vector<bool> m_Edited;
	sint m_MeshesMember;
	std::vector<SJsonObjectSpan> m_Meshes;
	std::vector<std::vector<SGltfPrimitiveSpan> > m_Primitives;
	std::vector<std::vector<bool> > m_PrimitiveEdited;
	std::string m_MeshesProblem;
	sint m_NodesMember;
	std::vector<SGltfNodeSpan> m_Nodes;
	std::vector<bool> m_NodeEdited;
	std::string m_NodesProblem;
};

} /* namespace NLGLTF */

#endif /* NL_GLTF_JSON_PATCH_H */

/* end of file */
