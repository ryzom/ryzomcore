/**
 * \file gltf_nel_scene.h
 * \brief Exact-tier glTF import for NeL: when a .gltf carries the nel_* extras written by
 * pipeline_max_export_gltf (max2gltf), reconstruct the pre-build CMeshBuild/CMeshBaseBuild/
 * CMaterial state directly from the glTF JSON + buffer (no assimp — the extras and the NeL
 * reconstruction accessors are read from the document itself, per the max2gltf plan), then
 * replay the same NL3D build calls the direct .max exporter runs. Output .shape files are
 * byte-comparable with the direct route's.
 *
 * Artist-authored glTF without nel_* extras (or with --no-nel-extras) keeps going through the
 * assimp route in mesh_utils.cpp.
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

#ifndef NL_MESH_UTILS_GLTF_NEL_SCENE_H
#define NL_MESH_UTILS_GLTF_NEL_SCENE_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

#include "../nel_scene_props/scene_props.h"

struct CMeshUtilsSettings;

namespace NLGLTF {
class CJsonValue;
}

/// Is this file a nel-extras glTF (extension .gltf and asset.extras.nel_source present)?
bool isNelGltfFile(const std::string &filePath);

/// Export the nel-extras glTF to .shape files. Returns EXIT_SUCCESS / EXIT_FAILURE. Each value the export takes from the
/// file is checked before it is used: a file with a value that fails a check is refused whole, with an ERROR line that
/// names the place of the value in the file, the value and its limit, and none of its outputs is written (each output is
/// written as it is made to a temporary file beside its place, and they take their places once the whole file is read).
/// A file that cannot be written and a node whose shape the build cannot make or the export does not write (its name, a
/// property changed since the conversion, the numbers of an MRM, the trail of a remanence) are errors of their own (an
/// ERROR line each, with the place), and the export goes on with the others; the classes the route leaves out as the
/// direct exporter does (the converter's nel_skip_class, a skinned mesh past the vertex limit, a node without a mesh) are
/// said by the SKIP and SKIPCLASS lines and are not errors.
int exportNelGltfScene(const CMeshUtilsSettings &settings);

/// The outputs of the export of a .max file that a nel-extras glTF holds as the bytes written at its conversion
/// (a mask of NLSCENEPROPS::TKeptOutput), by the members of the asset extras of the file (\a root: its JSON). The
/// export writes them out again as they are, and leaves one out, with an error, once a property of a node that
/// may change it (NLSCENEPROPS::nodePropKeptOutputs) is no longer what the file was converted with.
uint32 nelGltfKeptOutputs(const NLGLTF::CJsonValue &root);
/// The outputs of such a file (\a root: its JSON) that the export leaves out once \a prop of a node is no longer
/// what the file was converted with: those it holds (nelGltfKeptOutputs) that the property may change
/// (NLSCENEPROPS::nodePropKeptOutputs), but the zones of a ligo brick for Don't export, which the brick flow of the
/// zone process writes whether its patch is flagged not to export or not.
uint32 nelGltfKeptOutputsChangedBy(const NLGLTF::CJsonValue &root, NLSCENEPROPS::TNodeProp prop);
/// The words of each output of a mask, for a sentence ("the instance groups", "the collision meshes").
void nelGltfKeptOutputWords(uint32 mask, std::vector<std::string> &words);
/// Whether the shape of a node of such a file (\a nodeExtras: the extras of the node) is one the file holds whole
/// as the conversion made it (a water surface, a remanence, a flare, a shape kept as its bytes): the export builds
/// it by the switches that select its node alone (NLSCENEPROPS::nodePropSelectsShape), and refuses it once another
/// property the shape process reads was changed.
bool nelGltfHoldsWholeShape(const NLGLTF::CJsonValue &nodeExtras);
/// The nodes of such a file (\a root: its JSON) whose multi-LOD shape the export builds with a node as a level, per
/// node of the "nodes" array (their indices there): the nodes with the data of a shape the file does not hold whole
/// whose LOD list of the conversion (nel_lod_name_<n>) names the node, found as the export finds a level (by the
/// name of the scene, nel_name, else the name of the node, the case of the letters aside). A list that names a name
/// several nodes have builds no shape, and names no node here. The export refuses such a shape once a property of
/// one of its levels that the build does not read from the node is no longer what the file was converted with, as
/// it refuses the shape of a node for a property of its own.
void nelGltfLodMasters(const NLGLTF::CJsonValue &root, std::vector<std::vector<uint> > &masters);

#endif /* NL_MESH_UTILS_GLTF_NEL_SCENE_H */

/* end of file */
