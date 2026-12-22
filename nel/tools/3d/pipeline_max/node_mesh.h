/**
 * \file node_mesh.h
 * \brief The object of a node, with the modifiers on it, replaced by a mesh
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 *
 * For a node whose object no longer gives the mesh it was made for: a compound object the modelling program computes in
 * another way than the version it was made in did, under a modifier that recorded its edits on the old result. The node is
 * given an Editable Mesh that holds the mesh, in the object space of the node, and keeps everything else: its name,
 * transform, object offset, material, layer, flags and application data.
 *
 * Two objects are added to the scene (CSceneClassContainer::appendObject): the Editable Mesh and the Master Point
 * Controller every Editable Mesh has (UPDATE1::CEditableMesh::buildContent). The node refers to the new mesh. Of the
 * objects of the file, that one reference of the node is the only thing that changes: no object is renumbered.
 *
 * The objects nothing refers to any more (the old object, the wrapper of its modifiers, the modifiers, their controllers
 * and parameter blocks) stay in the file as they are stored. The modelling program opens such a file without a message and
 * does not write them again when it saves it. Taking them out here would give every object stored after them another
 * number, and with it another content to every object that refers to one: the edit could then no longer be held against
 * the file object by object, and a reference this library does not know as one would name another object without a word.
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

#ifndef PIPELINE_NODE_MESH_H
#define PIPELINE_NODE_MESH_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// Project includes
#include "update1/editable_mesh.h"

namespace PIPELINE {
namespace MAX {

class CClassDirectory3;
class CScene;

namespace BUILTIN {
class CNodeImpl;
}

/// What setNodeMesh does, or did
struct SNodeMeshEdit
{
	/// The classes of the modifiers taken off with the old object, from the lowest, and the class of the object they were on
	std::vector<std::string> Modifiers;
	std::string Object;
	/// The storage indices of the two new objects: the controller, then the mesh
	uint32 ControllerIndex;
	uint32 MeshIndex;
	/// The storage indices of the objects nothing refers to any more, which stay in the file
	std::vector<uint32> Unused;
	SNodeMeshEdit()
	    : ControllerIndex(0)
	    , MeshIndex(0)
	{
	}
};

/// Whether setNodeMesh gives the node the mesh. False with why, which says the remedy, when:
/// - the scene is not parsed, or is of another version than 0x200e (CEditableMesh::buildContent), or holds an object
///   whose references the library does not read;
/// - the mesh is not valid (CEditableMesh::checkMesh);
/// - the node is none of the scene, has no object, or shows an object of another file or one that is no geometry;
/// - another node shows the same object, or another object uses it, one of its modifiers or the object under them;
/// - the object works by other nodes of the scene (a skin, a space warp): the mesh would no longer follow them;
/// - the object is animated, or has a controller of a class the library cannot tell it of;
/// - the file has no Editable Mesh, and so no class entry of it.
bool canSetNodeMesh(CScene *scene, const CClassDirectory3 *classDirectory, const BUILTIN::CNodeImpl *node, const UPDATE1::CEditableMesh::SMesh &mesh,
    SNodeMeshEdit &plan, std::string &why);
/// Gives the node the mesh in place of its object and the modifiers on it (see the file comment). False with why, and the
/// scene as it was, when canSetNodeMesh refuses.
bool setNodeMesh(CScene *scene, const CClassDirectory3 *classDirectory, BUILTIN::CNodeImpl *node, const UPDATE1::CEditableMesh::SMesh &mesh,
    SNodeMeshEdit &made, std::string &why);

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* PIPELINE_NODE_MESH_H */

/* end of file */
