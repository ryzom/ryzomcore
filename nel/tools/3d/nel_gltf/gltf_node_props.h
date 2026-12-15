/**
 * \file gltf_node_props.h
 * \brief The NeL properties of a scene node in the NeL data of a glTF node (its extras, or the entry
 * of the node in a sidecar): the member "nel_props" holds one member per property the node stores,
 * named by the key of the property table (nel_scene_props), in the JSON form of its type. A
 * property without a member has the table's default, as a node of a .max file without the entry
 * has: the stored-or-default state of a node is the same in both kinds of file.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#ifndef NL_GLTF_NODE_PROPS_H
#define NL_GLTF_NODE_PROPS_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

#include "json_value.h"
#include "../nel_scene_props/scene_props.h"

namespace NLGLTF {

/// The layout of the NeL data of a glTF of the .max converter, which the converter writes into the asset of the
/// file as "nel_layout": what a reader asks to tell a file it cannot build from as it would build from a file of
/// its own time. 1 (a file without the member): the first. 2: the mesh of a LOD node names the materials of its
/// own node. 3: the properties the nodes store (NodePropsMember) are what a build reads, NodePropsConvertedMember
/// keeps them as they were converted, and a node its own switches keep out of the export has the data of a shape.
/// 4: the texture coordinates of a mesh carry the placement of the maps of its materials (the offset, the tiling and
/// the angles of each), wherever the material does not export its texture matrix, as the shape export bakes it; in
/// a file of before they are those of the map channel with the crop alone, whatever placement the maps have.
/// 5: the mesh of a LOD node is in the space of the node with the LOD list, as the level of the multi-LOD shape is
/// built (the exact data: nel_vertices, and the corner normals in the nel_normals of each primitive where they differ
/// from the viewing tier), and its viewing tier (POSITION, NORMAL) in the node's own space, where a viewer draws it;
/// the mesh of a LOD node of several nodes is in the space of the first of them that gives a shape (where none does,
/// of the first carried with its LOD list), and the nel_lod_not_carried of every other node carried with a LOD list
/// that places it otherwise names it; in a file of before, the mesh of a LOD node is in the node's own space
/// (LodLevelsPlacedLayout).
/// 6: a node the .max file hides says so (nel_hidden), and a particle system names the file its object holds
/// (nel_ps_file; a system without one carries none); a file of before says neither (NodeStateLayout). Nothing a build
/// writes reads them.
/// 7: a file converted from a .max file saved with the time slider at another time than tick 0 says that time, which
/// every value of the file was taken at (nel_time in asset.extras, in ticks, and nel_frame_rate, its frames a second),
/// and the track of a map's placement whose value at that time the material holds, which its keys do not give, says
/// so (atTime of the track in the material script); a reader of an earlier layout would take that value from the keys
/// at frame 0. A file converted from a .max file saved at tick 0 holds neither, and is written with the layout 6, as
/// before (FileTimeLayout).
const int NelDataLayout = 7;

/// The first layout that says the time a file was converted at, written only for a .max file saved at another time than
/// tick 0: a file of an earlier layout was taken at tick 0, from every converter (those of before took every value there)
const int FileTimeLayout = 7;

/// The first layout whose nodes say whether the .max file hides them and whose particle systems name their file: a reader
/// of a file of before cannot tell a node that is shown, or a system that names no file, from one the file does not say.
const int NodeStateLayout = 6;

/// The first layout whose meshes of LOD nodes are in the space of the node with the LOD list. A build from a file of
/// an earlier layout writes no multi-LOD shape with a level of a LOD node: such a level may stand elsewhere than in
/// the game, and the file cannot say whether one of its levels is placed otherwise than its node.
const int LodLevelsPlacedLayout = 5;

/// What a reader says of a file of the converter with an earlier layout than 4, whose texture coordinates are
/// without the placement of the maps: the file does not keep the placement of a material that does not export its
/// texture matrix, so no reader can tell whether a mesh of it is one whose coordinates would differ, and none puts
/// a placement into them. The text follows the name of the file ("The model 'a.gltf' " or "a.gltf: "); empty for
/// the layouts from 4.
std::string unplacedTexCoordsNote(int layout);

/// The member of the NeL data of a node that holds the properties it stores.
extern const char *const NodePropsMember;
/// The member that holds them as they were when the file was converted from its .max file: what the file
/// holds only as an output built then (an instance group, a collision mesh) is as these say, not as
/// NodePropsMember says once that was edited.
extern const char *const NodePropsConvertedMember;

/// The references by name of the nodes of a glTF whose name several nodes have (NLSCENEPROPS::nodeNameReferences),
/// each as its message (NLSCENEPROPS::ambiguousNodeReferenceText). A node is known by the name it has in the scene
/// (nel_name of its NeL data, where the file writes it under another name), and told from another of that name by
/// its parent, as a node of a .max file is. \a nodes: the array of the nodes of the file. \a refs, when given,
/// receives the references, with the indices of the array. The pivot of a radial normal group is none (the mesh the
/// converter carried has the normals of the nearest of the nodes of the name).
void ambiguousNodeReferences(const CJsonValue &nodes, std::vector<std::string> &messages, std::vector<NLSCENEPROPS::SNodeNameReference> *refs = NULL);

/// The member that holds the entries of the node that are no value of a row of the table, as the .max file
/// stores them: one member per entry, named by the number of the entry, with its bytes in hexadecimal. An entry no
/// row has (a later row may read it), and an entry of a row whose text is no value of the row's type or has no
/// terminator (the value in effect is the default, in both files; the text is kept here). Nothing reads the
/// member: it keeps what the node holds.
extern const char *const NodePropsRawMember;
/// Writes one such entry.
void writeRawNodeEntry(CJsonValue &nodeData, uint32 subId, const std::vector<uint8> &bytes);

/// A value in the JSON form of its type: a switch as true or false, an integer and the number of an
/// enumeration as an integer, a float as a number (an infinity or a NaN, which JSON has no number
/// for, as the string "inf", "-inf" or "nan"), a text as a string, a color as [r, g, b] (with a
/// fourth number when its alpha is not 255), a list of names as an array of strings.
void propValueToJson(const NLSCENEPROPS::CPropValue &value, CJsonValue &json);

/// The value of a property from its JSON form. False when the JSON is no value of the type of the
/// property's row (a text where a number is read): the default applies then, as for an entry of a
/// .max file that is no value of the type.
bool propValueFromJson(NLSCENEPROPS::TNodeProp prop, const CJsonValue &json, NLSCENEPROPS::CPropValue &value);

/// The properties a glTF node stores.
class CGltfNodeProps : public NLSCENEPROPS::INodePropSource
{
public:
	/// \a nodeData: the NeL data of the node (the extras of the glTF node, or the entry of the node
	/// in a sidecar). NULL, or data without the member: the node stores nothing.
	explicit CGltfNodeProps(const CJsonValue *nodeData);
	/// The same over another member of the node's data (NodePropsConvertedMember).
	CGltfNodeProps(const CJsonValue *nodeData, const char *member);

	virtual bool stored(NLSCENEPROPS::TNodeProp prop, NLSCENEPROPS::CPropValue &value) const;
	/// Whether the node has a member for the property, whatever it holds.
	bool hasEntry(NLSCENEPROPS::TNodeProp prop) const;

private:
	const CJsonValue *m_Props;
};

/// Writes every property \a source stores into the NeL data of a node, in the order of the table.
/// The member is not written for a node that stores nothing. Returns the number of properties
/// written.
uint writeNodeProps(const NLSCENEPROPS::INodePropSource &source, CJsonValue &nodeData);
uint writeNodeProps(const NLSCENEPROPS::INodePropSource &source, CJsonValue &nodeData, const char *member);

/// The same for a writer of edits, which keeps what it does not know: after the properties \a source stores, the
/// members of the properties the node had (\a before: its NeL data as it was; NULL: none) that are no value of a
/// row are written again, in their order: a key no row has, and a text that is no value of the type of its row while
/// the source stores nothing for that row (keptNodePropsMembers). They are written as values, a number at the
/// precision of a float (CJsonValue::write): a writer into a file keeps their text instead
/// (CGltfExtrasPatch::setNodeExtrasMembers with the members to keep). A member that was a value of a row and that
/// the source does not store is gone: the row was taken out. Returns the number of members written (0: no member).
uint writeEditedNodeProps(const NLSCENEPROPS::INodePropSource &source, const CJsonValue *before, CJsonValue &nodeData);

/// The keys of the members of the properties a node had (\a before: its NeL data as it was; NULL: none) that a
/// writer of edits keeps after the properties \a source stores, in their order: a key no row has, and a text that
/// is no value of the type of its row while the source stores nothing for that row.
void keptNodePropsMembers(const NLSCENEPROPS::INodePropSource &source, const CJsonValue *before, std::vector<std::string> &keys);

} /* namespace NLGLTF */

#endif /* #ifndef NL_GLTF_NODE_PROPS_H */

/* end of file */
