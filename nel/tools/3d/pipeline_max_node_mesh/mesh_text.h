/**
 * \file mesh_text.h
 * \brief A mesh of triangles as text: the form pipeline_max_node_mesh reads and writes
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 *
 * One record per line, its fields separated by spaces or tabs. '#' starts a comment up to the end of the line; a line with
 * nothing else is passed over.
 *
 *   node_mesh 1 <vertices> <faces>
 *   v <index> <x> <y> <z>
 *   f <index> <v0> <v1> <v2> <material id> <smoothing groups> <edge 0-1> <edge 1-2> <edge 2-0>
 *
 * - The first record names the form and its version, and says how many vertices and faces follow: a file that was cut is
 *   not taken for a smaller mesh. The vertices come before the faces.
 * - The index counts the vertices, and the faces, from 0, in the order the mesh stores them: that of each line is the
 *   number of the lines of its kind before it.
 * - The coordinates are those of the object space of the node, in the units of the scene file. Nine significant digits
 *   give every value the file can store back (the text is written so).
 * - v0, v1, v2 are the corners of the face, by the index of their vertex.
 * - The material id is the one the file stores, 0 to 65535. The modelling program shows one more; a collision mesh and the
 *   exporters have the stored one.
 * - The smoothing groups are a mask, decimal or with 0x in hexadecimal: bit n is the group the program shows as n + 1. 0
 *   for none.
 * - The three edges, between v0 and v1, v1 and v2, v2 and v0, are 1 when visible and 0 when not.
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

#ifndef PIPELINE_MAX_NODE_MESH_MESH_TEXT_H
#define PIPELINE_MAX_NODE_MESH_MESH_TEXT_H
#include <nel/misc/types_nl.h>

#include <string>

#include "../pipeline_max/update1/editable_mesh.h"

namespace MESHTEXT {

typedef PIPELINE::MAX::UPDATE1::CEditableMesh::SMesh TMesh;

/// Reads the text. False with why, which names the line, when it is not of the form, or the mesh is not valid
/// (CEditableMesh::checkMesh)
bool read(const std::string &text, TMesh &mesh, std::string &why);

/// The text of a mesh, which read gives back bit for bit
std::string write(const TMesh &mesh);

} /* namespace MESHTEXT */

#endif /* PIPELINE_MAX_NODE_MESH_MESH_TEXT_H */

/* end of file */
