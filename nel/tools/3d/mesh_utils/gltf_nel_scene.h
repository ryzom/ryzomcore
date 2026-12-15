/**
 * \file gltf_nel_scene.h
 * \brief Exact-tier glTF import for NeL: when a glTF (a .gltf, or a .glb such a file was packed
 * into) carries the nel_* extras written by pipeline_max_export_gltf (max2gltf), reconstruct the
 * pre-build CMeshBuild/CMeshBaseBuild/CMaterial state directly from the glTF JSON + buffers (no
 * assimp — the extras and the NeL reconstruction accessors are read from the document itself, per
 * the max2gltf plan), then replay the same NL3D build calls the direct .max exporter runs. Output
 * .shape files are byte-comparable with the direct route's.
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
#include <nel/misc/smart_ptr.h>

#include <string>
#include <vector>

#include "../nel_scene_props/scene_props.h"

struct CMeshUtilsSettings;
class IMeshUtilsFileAccess;

namespace NL3D {
class CAnimation;
class CMaterial;
class IShape;
}

namespace NLGLTF {
class CJsonValue;
}

/// What a file is to the exports of a glTF. mesh_export (exportScene), the material editor's load and its Export
/// Scene decide by this one check (checkNelGltfBytes).
enum TNelGltfMark
{
	/// Not a glTF (its name is neither .gltf nor .glb), or a glTF whose JSON has no mark of the .max converter: the
	/// import of another tool's model (assimp)
	NelGltfNotMarked,
	/// A glTF whose JSON carries the mark of the .max converter (asset.extras.nel_source): the exact route
	/// (exportNelGltfScene), whatever else is wrong with the file
	NelGltfMarked,
	/// A glTF whose JSON cannot be read (the file cannot be opened, its JSON is not found or does not parse): whether
	/// it has the mark cannot be told. It goes on to the import of another tool's model, which refuses it in its words
	NelGltfUnknown
};

/// What checkNelGltfBytes tells of a file.
struct SNelGltfCheck
{
	TNelGltfMark Mark;
	/// NelGltfUnknown: why the JSON cannot be read. NelGltfMarked: why the exact route cannot read the file (its
	/// container, its buffers), with the remedy; empty when it reads it.
	std::string Problem;
	/// NelGltfMarked: the name does not fit the bytes (a binary glTF named .gltf, a glTF text named .glb), with what
	/// the route does and the remedy; empty when it fits. The route goes by the bytes.
	std::string NameMismatch;
	/// NelGltfMarked: what the exact route reads in a way the format does not quite give, each with what it reads and
	/// the remedy (a binary chunk or a buffer file longer than its buffer by more than the padding of a chunk: the bytes
	/// of the buffer are read; a binary chunk no buffer is). The route says them as warnings.
	std::vector<std::string> Warnings;

	SNelGltfCheck()
	    : Mark(NelGltfNotMarked)
	{
	}
};

/// Checks a glTF whose bytes the caller has read: the mark by its JSON, found as the import of another tool's model
/// finds it; for a marked file its container and the buffers its bufferViews name by the rules of the exact route,
/// which reads such a buffer as a file beside the glTF, a base64 data URI, or the binary chunk of a .glb (its first
/// buffer when that has no "uri"); a buffer no view names is not looked at. The files the buffers name are looked for
/// and their sizes checked, not read; through \a access when it is given (a file it refuses is not looked at: the
/// import that reads the model through the same rule says why).
void checkNelGltfBytes(const std::string &filePath, const std::string &bytes, SNelGltfCheck &check, const IMeshUtilsFileAccess *access = NULL);
/// The same of the file on disk: a file that cannot be read is NelGltfUnknown.
void checkNelGltfFile(const std::string &filePath, SNelGltfCheck &check);
/// Whether the exact route takes the file (checkNelGltfFile tells NelGltfMarked).
bool isNelGltfFile(const std::string &filePath);

/// Export the nel-extras glTF to .shape files. Returns EXIT_SUCCESS / EXIT_FAILURE. Each value the export takes from the
/// file is checked before it is used: a file with a value that fails a check, or whose container or buffers cannot be
/// read, is refused whole, with an ERROR line that says why (the place of the value in the file, the value and its
/// limit), and none of its outputs is written (each output is written as it is made to a temporary file beside its
/// place, and they take their places once the whole file is read; the bytes of a file the buffers name are read once,
/// however many buffers name it, and a failed allocation of them is such a refusal); what SNelGltfCheck::Warnings tells
/// is said as WARNING lines. A file that cannot be written and a node whose shape the build cannot make or the export
/// does not write (its name, a property changed since the conversion, the numbers of an MRM, the trail of a remanence,
/// a shape the file holds as its bytes that readNelGltfShapeBytes refuses) are errors of their own (an ERROR line each,
/// with the place), and so are a default animation of a shape that readNelGltfShapeAnimationBytes or
/// checkNelGltfShapeAnimationChannels refuses and an output of another process the file holds as the bytes of its file
/// that readNelGltfOutputBytes refuses (an instance group, the animation, a vegetable, a character LOD, a collision mesh,
/// the skeleton weight template, the PACS primitives, the skeleton, a zone or its ligo description; the lightmap scene, a
/// file of the tools that no reader of the engine reads, is written as the file holds it): no file of it is written, and
/// the export goes on with the others; the classes the route leaves out as the direct exporter does
/// (the converter's nel_skip_class, a skinned mesh past the vertex limit, a node without a mesh) are said by the SKIP
/// and SKIPCLASS lines and are not errors.
int exportNelGltfScene(const CMeshUtilsSettings &settings);

/// Reads the shape a glTF of the .max converter holds as the bytes of its file (nel_shape_blob) as a reader of the file
/// takes it: the bytes hold the shape and nothing after it. False, with why, when they do not read (a stream error, a
/// class of shape that is not registered, a read that asks for more memory than there is) or hold more than the shape
/// ("4 bytes follow the shape"). The export writes no file of such bytes (an error of the node), and the build in
/// memory gives the node no shape (SNelGltfShape::Unread).
bool readNelGltfShapeBytes(const std::vector<uint8> &bytes, NLMISC::CSmartPtr<NL3D::IShape> &shape, std::string &why);
/// Reads a default animation of a shape such a file holds (an entry of nel_shape_anims) the same way: the bytes hold the
/// animation and nothing after it (CAnimation::serial checks its tracks: each one an object read once, and each name of
/// a track names one of them). Null, with why, when they do not; the caller owns the animation. The export writes no file
/// of such an entry (an error that names the node).
NL3D::CAnimation *readNelGltfShapeAnimationBytes(const std::vector<uint8> &bytes, std::string &why);
/// Whether a default animation of a shape plays on an instance of the shape: the value of each of its tracks the instance
/// binds to a channel (those of its transform, "pos", "rotquat"...; "<material>.<value>" of an animated material;
/// "<target>MorphFactor" of a morph target) is of the type of that channel. False, with why ("its track 'pos' gives a value
/// of another type than the channel of its name"), when one is not. The export writes no file of such an animation (an
/// error that names the node), and the material editor plays none of it.
bool checkNelGltfShapeAnimationChannels(NL3D::CAnimation &animation, std::string &why);
/// Reads an output of another process such a file holds as the bytes of its file, by the reader of the engine for the class
/// of a file of that extension, as a reader of the file takes it: ".ig" an instance group, ".anim" an animation, ".veget" a
/// vegetable, ".clod" a character LOD, ".cmb" a collision mesh, ".swt" a skeleton weight template, ".zone" a zone (each the
/// object and nothing after it), ".skel" a shape that is a skeleton, ".pacs_prim" a PACS primitive block and ".ligozone"
/// the ligo description of a zone (each an XML text the reader parses and reads). False, with why, when they do not read
/// (a stream error, among them an XML text that does not parse; a read that asks for more memory than there is; bytes
/// after the object), or for an extension no reader of the engine reads. The export writes no file of such bytes.
bool readNelGltfOutputBytes(const std::string &extension, const std::vector<uint8> &bytes, std::string &why);

/// A caller of buildNelGltfShapes that gives the materials of the shapes itself (the material editor builds them from the
/// parameters it holds, as they are edited): the material of a material of the file, by its index in the "materials" of the
/// file. False: the material the NeL data of the file builds, as the export takes it.
class INelGltfMaterialSource
{
public:
	virtual ~INelGltfMaterialSource() { }
	virtual bool nelGltfMaterial(uint fileMaterial, NL3D::CMaterial &material) = 0;
};

/// What buildNelGltfShapes builds the shapes of.
struct SNelGltfBuild
{
	/// The file, absolute: the buffers it names are read beside it.
	std::string Path;
	/// Its bytes (a .gltf or a .glb); NULL: they are read from Path. Not owned.
	const std::string *Bytes;
	/// Build also the shape of a node whose own switches keep it out of the export (flagged not to export, a collision mesh, a
	/// portal or a cluster: SNelGltfShape::Switch says which), as the export would build it without them, for a view that
	/// shows the whole scene.
	bool UnexportedShapes;
	/// NULL: the materials of the file. Not owned.
	INelGltfMaterialSource *Materials;

	SNelGltfBuild()
	    : Bytes(NULL)
	    , UnexportedShapes(false)
	    , Materials(NULL)
	{
	}
};

/// One shape of a node of such a file built in memory (buildNelGltfShapes).
struct SNelGltfShape
{
	/// The node it is built from (its index in the "nodes" of the file), and the name of its shape file without ".shape".
	uint Node;
	std::string ShapeName;
	/// The shape as the export builds it before it writes it: a shape the file holds as its bytes (nel_shape_blob) is read
	/// from them.
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	/// Per material of the shape (a material index of a CMeshBase): the material of the file it is built from (its index in
	/// "materials"), -1 for one no material of the file gives. Empty for a shape that is no CMeshBase (a water, a remanence, a
	/// flare, which build their material of their own data).
	std::vector<sint> Materials;
	/// A multi-LOD shape: the node of each of its slots (indices in "nodes"), in the order of the slots, the node itself first
	/// when its own mesh is a slot; and of each slot its place in the LOD list of the node, from 1 (0: the node itself).
	std::vector<uint> Levels;
	std::vector<uint> LevelLods;
	/// The switch of the node that keeps it out of the export (NLSCENEPROPS::TNodeShapeSwitch); NodeGivesShape for a shape the
	/// export writes.
	NLSCENEPROPS::TNodeShapeSwitch Switch;
	/// A shape the file holds as its bytes that the build in memory cannot read back, or whose bytes hold more than the shape
	/// (readNelGltfShapeBytes; Shape is NULL then): why. The export writes no file of it, with an error of the node.
	std::string Unread;

	SNelGltfShape()
	    : Node(0)
	    , Switch(NLSCENEPROPS::NodeGivesShape)
	{
	}
};

/// Builds the shapes of the nodes of a glTF of the .max converter in memory, each by the code exportNelGltfScene builds it with
/// before it writes it, in the order of the nodes. A node whose shape the export does not write gives none here either, but
/// for a shape the file holds as bytes that do not read, which is given with why in SNelGltfShape::Unread (not with the ERROR
/// line the export says of it). lines receives what the export says of the nodes (each of its WARNING, ERROR and SKIP lines
/// of a node, as it prints it, without the end of line). False, with the refusal of the export in error (what its ERROR line says), when the export refuses
/// the file whole: nothing of it is built then.
bool buildNelGltfShapes(const SNelGltfBuild &build, std::vector<SNelGltfShape> &shapes, std::vector<std::string> &lines, std::string &error);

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
