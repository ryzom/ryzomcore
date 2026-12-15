/**
 * \file nel_sidecar.h
 * \brief The NeL metadata sidecar of a model file the assimp route reads: '<model file name>.nel.gltf'
 * beside the model, a glTF that holds what the model file cannot carry for NeL. Its "materials" are
 * bound to the scene materials by name (as a materials sidecar given with --materials), its "nodes"
 * are dummy nodes bound to the scene nodes by exact name, each with per-node nel_* extras of the same
 * vocabulary the .max converter writes. Its asset.extras may hold properties of the scene; the assimp
 * route reads none yet. A glTF model may carry the same keys in its own nodes (model_extras.h): the
 * sidecar's keys win over them.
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

#ifndef NL_MESH_UTILS_NEL_SIDECAR_H
#define NL_MESH_UTILS_NEL_SIDECAR_H

#include <nel/misc/types_nl.h>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace NLPIPELINE {
class CToolLogger;
}

namespace NLGLTF {
class CJsonValue;
}

#include "../nel_gltf/nel_sidecar_name.h"
#include "../nel_gltf/gltf_node_props.h"

// The name of the sidecar: NLGLTF::nelSidecarPathOf, NLGLTF::isNelSidecarFileName

/// What one place (the entry of a node in a sidecar, or the node's own extras in a glTF model) gives a node of
/// the rows of the NeL property table: the member nel_props, and, in a place that is no file of a converter, the
/// older keys of the vocabulary as the rows they are (NLSCENEPROPS::SNodePropDesc::SidecarKey: nel_shape,
/// nel_instance_name, nel_skeleton_root, nel_unheritScale, nel_lodDisableDistance) where nel_props has no entry of
/// the row. A write goes to nel_props.
class CPlaceNodeProps : public NLSCENEPROPS::INodePropSource
{
public:
	/// \a extras: the NeL data of the node in the place (NULL: none). \a olderKeys: the older keys count (false
	/// for a file of a converter, where nel_shape is the converter's mark and no property).
	CPlaceNodeProps(const NLGLTF::CJsonValue *extras, bool olderKeys);

	virtual bool stored(NLSCENEPROPS::TNodeProp prop, NLSCENEPROPS::CPropValue &value) const;
	/// Whether the place has an entry for the row (in nel_props, or under its older key), whatever it holds.
	bool hasEntry(NLSCENEPROPS::TNodeProp prop) const;
	/// Whether the place holds the row under its older key alone.
	bool underOlderKey(NLSCENEPROPS::TNodeProp prop) const;

private:
	const NLGLTF::CJsonValue *m_Extras;
	NLGLTF::CGltfNodeProps m_Props;
	bool m_OlderKeys;
};

/// Whether the import of a model that is no file of a converter reads a row of the table from the NeL data of a
/// node: the switches that keep a node with meshes from giving a shape (NLSCENEPROPS::nodePropSelectsShape), the
/// instance name (a node with one is placed as an instance and gives no shape of its own), and for the skeleton
/// its root, the scale rule and the LOD distance of a bone. That route builds shapes and a skeleton, and nothing
/// of the other rows.
bool importReadsNodeProp(NLSCENEPROPS::TNodeProp prop);

/// The properties a sidecar entry, or the node's own extras in a glTF model, gives one node (the
/// defaults are those of a node without any). Each Has flag says that the place gave the key.
struct CNodeProperties
{
	/// nel_shape: the meshes of the node build a shape (default true). The NeL properties the node stores
	/// (nel_props, by the property table) decide over it: a node flagged not to export, a collision mesh, a
	/// portal or a cluster gives no shape, as the shape process leaves such a node of a .max file out.
	bool HasShape;
	bool Shape;
	/// Why Shape is false.
	enum TNotExported
	{
		ExportedNode = 0,
		FlaggedOff,
		CollisionMesh,
		CollisionMeshExterior,
		Accelerator
	};
	uint8 NotExported;
	/// nel_instance_name: the node is an instance placed by its name, not a shape of its own.
	bool HasInstanceName;
	std::string InstanceName;
	/// nel_skeleton_root: the skeleton is this node and every node under it (without one, the node
	/// named Bip01, any case).
	bool HasSkeletonRoot;
	bool SkeletonRoot;
	/// nel_unheritScale, nel_lodDisableDistance of a bone.
	bool HasUnheritScale;
	bool UnheritScale;
	bool HasLodDisableDistance;
	float LodDisableDistance;
	/// nel_class, nel_class_name, nel_xref: what the object of the node was in the file a converter made this
	/// one from (SCENELIB::nodeObjectKind: "light", "helper", "bone", "pacs_box", ...; the name of its class; an
	/// object of another file). Empty and false: the file does not say. For what a node is shown as: no build
	/// reads them.
	std::string ObjectKind;
	std::string ObjectClassName;
	bool XRef;
	/// nel_hidden, nel_ps_file: the file a converter made this one from hides the node; the file the particle system of
	/// the node names (NLGLTF::NodeStateLayout). False and empty: the file does not say. For what a node is shown as: no
	/// build reads them.
	bool Hidden;
	std::string ParticleFile;
	/// nel_name: the name the node has in the scene a converter made the file from, where the file writes the node
	/// under another name (a node before it has that name). Empty: the name of the file is its name. For what a
	/// node is shown as: the import knows a node by the name of the file.
	std::string SceneName;

	CNodeProperties()
	    : HasShape(false)
	    , Shape(true)
	    , NotExported(ExportedNode)
	    , HasInstanceName(false)
	    , HasSkeletonRoot(false)
	    , SkeletonRoot(false)
	    , HasUnheritScale(false)
	    , UnheritScale(false)
	    , HasLodDisableDistance(false)
	    , LodDisableDistance(0.f)
	    , XRef(false)
	    , Hidden(false)
	{
	}
	/// The place gave at least one key.
	bool any() const { return HasShape || HasInstanceName || HasSkeletonRoot || HasUnheritScale || HasLodDisableDistance; }
};

/// Reads the node keys of one extras object: the keys of the vocabulary above it has, with their Has
/// flags; its other nel_* keys go to notRead. False for a key of the wrong type: key receives it and
/// expected what it takes. In a place that is no file of a converter the members of nel_props are checked as
/// well: a row the import reads (importReadsNodeProp) whose value is of another type is such a key
/// ("nel_props.instance.name"), and the members of the other rows and those no row has go to notRead
/// ("nel_props.lod.dist_max").
/// \a converterLayout: the layout of the NeL data of a file a converter wrote (asset.extras.nel_layout), -1 for
/// any other place (a sidecar, a model that is no converter's). Whether a node gives a shape is decided as the
/// build from that file decides it: in a converter's file of layout 3 and later by the node's properties alone
/// (NLSCENEPROPS::nodeShapeSwitch; nel_shape is the converter's mark of what they said at the conversion), in one of
/// before by nel_shape alone (its properties are not read), elsewhere by the properties with nel_shape as the
/// older name of Don't export.
bool readNodeKeys(const NLGLTF::CJsonValue &extras, CNodeProperties &properties, std::set<std::string> &notRead, std::string &key,
    std::string &expected, int converterLayout = -1);

/// Gives the properties of a node what the rows a source stores say, as readNodeKeys reads them from a place
/// (\a converterLayout as there): whether the node gives a shape, by its switches; and outside a file of a
/// converter the instance name, the skeleton root, the scale rule and the LOD distance of a bone. For a caller
/// that holds the rows of the nodes itself (IMeshUtilsNodePropsHook): every one of these is as the source says
/// after the call, whatever the places of the model gave. A file of a converter of a layout before the third is
/// not read through its rows: nothing is changed for it.
void applyNodeProps(const NLSCENEPROPS::INodePropSource &source, int converterLayout, CNodeProperties &properties);

/// The properties of a node that two places give: every key over has replaces the one of into. The order
/// of the places is the rule of mesh_utils.h (meshUtilsMaterialSource): the model's sidecar over the
/// node's own extras in the model file.
void mergeNodeProperties(const CNodeProperties &over, CNodeProperties &into);

/// By exact node name.
typedef std::map<std::string, CNodeProperties> TNodePropertiesMap;

/// Tells a problem of a sidecar: as an error or a warning of the tool log, and in messages when given
/// (for a caller that shows them).
void tellSidecarProblem(NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath, bool error, const std::string &text,
    std::vector<std::string> *messages);

/// The properties of a node by its exact name; NULL when the sidecar has no entry for it.
const CNodeProperties *findNodeProperties(const TNodePropertiesMap &nodes, const std::string &name);

/// Reads a sidecar file as JSON; false, with the reason told, when it cannot be read or parsed.
bool readSidecarJson(const std::string &path, NLGLTF::CJsonValue &json, NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath,
    std::vector<std::string> *messages = NULL);

/** The "nodes" of a sidecar (none is fine). A node without a name, and nel_* keys the assimp route
 *	does not read (the rest of the vocabulary the .max converter writes, those of asset.extras), are
 *	warned and left; two entries of one name, two whose names differ only by letter case, a key of the
 *	wrong type and a second skeleton root are errors (false): an ambiguous or malformed sidecar never
 *	builds silently.
 *
 *	The rule of names, for the nodes and the materials of a sidecar alike (material_sidecar.h): a name
 *	binds exactly as written, as glTF names are case-sensitive; two entries whose names differ only by
 *	letter case are refused as ambiguous; and the JSON reader refuses an object that has a key twice
 *	(NLGLTF::CJsonValue::parse), so no entry has two values of one key.
 */
bool readNodeSidecar(const NLGLTF::CJsonValue &json, const std::string &path, TNodePropertiesMap &nodes,
    NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath, std::vector<std::string> *messages = NULL);

#endif /* NL_MESH_UTILS_NEL_SIDECAR_H */

/* end of file */
