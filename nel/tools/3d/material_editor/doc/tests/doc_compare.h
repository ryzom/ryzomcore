/**
 * \file doc_compare.h
 * \brief What a document gives the window and the view, as facts that compare between two documents of one scene: a
 * .max file and the glTF the .max converter makes of it, opened each by its own backend.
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

#ifndef MTLED_DOC_COMPARE_H
#define MTLED_DOC_COMPARE_H

#include <nel/misc/types_nl.h>

#include <map>
#include <string>
#include <vector>

namespace NLMTLDOC {
class CDocument;
}

namespace MTLEDTEST {

/// The aspects of a document the facts are of, each a prefix of the key of a fact ("<aspect> <subject>"). The nodes are
/// known by their names (the second of a name as "<name>#2", in the order of the scene), the shapes by the names of the
/// documents.
namespace DocAspect {
/// A node of the scene: its kind, the class of its object, its parent, whether the file hides it
const char *const Node = "node";
/// What the export makes of it: the flags, the Export line, the multi-LOD shape it is a level of
const char *const NodeExport = "node.export";
const char *const NodeText = "node.text";
const char *const NodeLod = "node.lod";
/// The markers the view draws on it (the bits of SSceneNode::Helpers, those with the problem mark, why none is drawn) and whether it
/// is a light of the file
const char *const NodeHelpers = "node.helpers";
/// The shapes it builds or is a level of, by their names
const char *const NodeShapes = "node.shapes";
/// Its materials, by their names
const char *const NodeMaterials = "node.materials";
/// Whether it takes a material assignment, and why not
const char *const NodeAssign = "node.assign";
/// The rows of the NeL property table it stores (what the Node page shows as stored)
const char *const NodeProps = "node.props";
/// A built shape: its role, its class, whether it is skinned or carries vertex colors, why it was not built
const char *const Shape = "shape";
/// The levels of a multi-LOD shape: the node of each, the distance it reaches, whether it is a coarse mesh
const char *const ShapeLevels = "shape.levels";
/// The geometry of the shape (per slot of a multi-LOD shape): the class of each geometry, its vertices (count, format, a hash of
/// each of their values by its bits: the positions, the normals, each set of texture coordinates, the colors, the skin weights
/// and matrices), the bones it names and the weights it keeps besides its vertices, its render passes, its vertex program
const char *const ShapeGeometry = "shape.geometry";
/// The material of the document the view binds to each material of the shape, by its name
const char *const ShapeMaterials = "shape.materials";
/// The material the document builds for each of them, with its textures as the exporters name them (a digest and a summary)
const char *const ShapeMaterial = "shape.material";
/// The parameters of each material the view binds to a shape, by the members of its NeL Material record
/// (NLMTL::scriptParamsToJson), one fact a member ("<material>.<member>")
const char *const MaterialParams = "material.params";
/// A water shape as the view draws it (the water its material builds, else the shape as the document holds it): the maps as the
/// exporters name them, the waves, the color map, the flags, the outline (a hash of its points by their bits) and a hash of the bytes
/// of the shape. A water shape has no material of the document bound to a slot (shape.materials)
const char *const ShapeWater = "shape.water";
/// The material of the document the view builds a water shape of (CDocument::waterMaterial), "-" for none
const char *const ShapeWaterMaterial = "shape.water_material";
/// Where the view draws the shape (its matrix)
const char *const ShapePlace = "shape.place";
/// The default animation the view plays on it (its begin and end, each track by its name, its class and a hash of what it holds:
/// its keys, their times and values) and the materials it animates
const char *const ShapeAnimation = "shape.animation";
/// The particle systems the view runs: the node of each, the file it names, the file found of it, whether the view draws it and why
/// not (particleSystemState) and where it stands
const char *const Particles = "particles";
/// What the load says of them in the Messages tab: the text of each message (its remedy aside, which says where the file of the node
/// is chosen: in the .max file a glTF of the converter is saved from)
const char *const ParticleMessages = "particles.messages";
/// The landscape zones (their patches, a hash of every control point of each) and the cells of the ligo grid
const char *const Zone = "zone";
const char *const Ligo = "ligo";
/// The lights of the file the lighting reads
const char *const Light = "light";
/// The markers of a .max scene as its backend places them (cameras, dummies, bones, instances, particle systems...)
const char *const Marker = "marker";
/// What the document says of the whole scene: the lights and the PACS primitives it does not show, the lightmap scene it
/// gives, the shadow casters of the zones
const char *const Scene = "scene";
} // namespace DocAspect

/// The facts of a document: key "<aspect> <subject>" to its value.
typedef std::map<std::string, std::string> TDocFacts;

/// The facts of a loaded document. Not const: a material is built to be compared (CDocument::buildMaterial).
TDocFacts documentFacts(NLMTLDOC::CDocument &document);

/// One fact two documents do not share: its aspect, its subject, and the value of each ("(none)" where a document has no
/// such fact).
struct SDocDifference
{
	std::string Aspect;
	std::string Subject;
	std::string A;
	std::string B;
};

/// The facts that differ, in the order of their keys.
std::vector<SDocDifference> compareFacts(const TDocFacts &a, const TDocFacts &b);
/// The differences of the given aspects alone (an aspect given as "shape" is that aspect alone, not "shape.levels").
std::vector<SDocDifference> differencesOf(const std::vector<SDocDifference> &differences, const std::vector<std::string> &aspects);
/// The differences in lines, "<aspect> <subject>: <a> | <b>", at most maxLines and a line of the count of the others.
std::string differencesText(const std::vector<SDocDifference> &differences, size_t maxLines = 200);

} // namespace MTLEDTEST

#endif // MTLED_DOC_COMPARE_H
