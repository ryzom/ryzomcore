/**
 * \file node_mesh.cpp
 * \brief The object of a node, with the modifiers on it, replaced by a mesh
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#include <nel/misc/types_nl.h>
#include "node_mesh.h"

// STL includes
#include <set>

// NeL includes
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

// Project includes
#include "class_directory_3.h"
#include "scene.h"
#include "scene_referrers.h"
#include "builtin/control_keyframer.h"
#include "builtin/control_on_off.h"
#include "builtin/control_transform.h"
#include "builtin/derived_object.h"
#include "builtin/node_impl.h"

using namespace PIPELINE::MAX::BUILTIN;
using namespace PIPELINE::MAX::UPDATE1;

namespace PIPELINE {
namespace MAX {

namespace {

/// The reference slot of the object of a node
const uint s_ObjectReference = 1;
/// The category of a node that shows geometry (CNodeImpl::objectCategory)
const uint32 s_GeometryCategory = 0x10;

std::string classNameOf(const CSceneClass *object)
{
	return ucstring(object->classDesc()->displayName()).toUtf8();
}

std::string nodeName(const INode *node)
{
	return ucstring(node->userName()).toUtf8();
}

/// The class of an object, with the name when it is a node
std::string objectText(const CSceneClass *object)
{
	const INode *node = dynamic_cast<const INode *>(object);
	return node ? "the node '" + nodeName(node) + "'" : "an object of the class " + classNameOf(object);
}

/// A controller by its superclass (float, point, transform, position, rotation, scale, master point...)
bool isController(const CSceneClass *object)
{
	return (object->classDesc()->superClassId() & 0xffffff00u) == 0x00009000u;
}

/// A controller that only puts together what the controllers it holds give
bool isCompositeController(const CSceneClass *controller)
{
	const NLMISC::CClassId id = controller->classDesc()->classId();
	return id == CControlPRS::ClassId || id == CEditableMesh::MasterPointControllerClassId
	    || id == NLMISC::CClassId(0x118f7e02, 0xffee238a) // Position XYZ
	    || id == NLMISC::CClassId(0x00002012, 0x00000000); // Euler XYZ
}

/// Whether a controller gives one value at every time, but for the controllers it holds: false with why
bool controllerStands(const CSceneClass *controller, std::string &why)
{
	uint keys = 0;
	if (const CControlKeyFramerBase *keyed = dynamic_cast<const CControlKeyFramerBase *>(controller))
		keys = keyed->keyCount() ? keyed->keyCount() : (keyed->hasKeyTable() ? 1 : 0);
	else if (const COnOffController *onOff = dynamic_cast<const COnOffController *>(controller))
		keys = onOff->keyCount();
	else if (!isCompositeController(controller))
	{
		why = "the object of the node has a controller of the class " + classNameOf(controller) + " " + controller->classDesc()->classId().toString()
		    + ", of which this cannot tell whether it animates the object: a mesh of its own does not move. Collapse the object in the modelling program";
		return false;
	}
	if (keys)
	{
		why = "the object of the node is animated (its " + classNameOf(controller)
		    + " controller has keys), and a mesh of its own does not move. Take the keys away in the modelling program first, if the object is not meant to move";
		return false;
	}
	return true;
}

} /* anonymous namespace */

bool canSetNodeMesh(CScene *scene, const CClassDirectory3 *classDirectory, const CNodeImpl *node, const CEditableMesh::SMesh &mesh, SNodeMeshEdit &plan,
    std::string &why)
{
	plan = SNodeMeshEdit();
	CSceneClassContainer *container = scene ? scene->container() : nullptr;
	if (!container || !classDirectory || !node || container->storageObjectCount() == 0 || !container->scene())
	{
		why = "the scene is not parsed";
		return false;
	}
	// (the version of the scene and the mesh)
	{
		std::vector<uint8> content;
		if (!CEditableMesh::buildContent(scene->version(), node->chunksWere64Bit(), 0, mesh, content, why)) return false;
	}
	uint32 nodeIndex = 0;
	if (node->container() != container || !container->findStorageIndex(node, nodeIndex))
	{
		why = "the node is none of this scene";
		return false;
	}
	CSceneClass *object = node->getReference(s_ObjectReference);
	if (!object)
	{
		why = "the node has no object";
		return false;
	}
	if (!node->canReplaceReference(s_ObjectReference, why)) return false;
	if (node->showsXRefObject())
	{
		why = "the node shows an object of another file (an XRef object): the object is replaced in the file that holds it";
		return false;
	}
	uint32 category = 0;
	if (node->objectCategory(category) && category != s_GeometryCategory)
	{
		why = NLMISC::toString("the object of the node (%s) is no geometry (the node stores the category 0x%x, not 0x%x)", classNameOf(object).c_str(), category,
		    s_GeometryCategory);
		return false;
	}

	// the wrappers of the modifiers, the modifiers, and the object under them
	std::vector<const CSceneClass *> stack;
	{
		std::set<const CSceneClass *> seen;
		const CSceneClass *at = object;
		while (const CDerivedObject *derived = dynamic_cast<const CDerivedObject *>(at))
		{
			if (!seen.insert(at).second) break;
			stack.push_back(derived);
			std::vector<std::string> modifiers;
			for (uint m = 0; m < derived->modifierCount(); ++m)
			{
				const CSceneClass *modifier = derived->modifier(m);
				if (!modifier) continue;
				stack.push_back(modifier);
				modifiers.push_back(classNameOf(modifier));
			}
			// (a wrapper under this one holds modifiers lower on the stack)
			plan.Modifiers.insert(plan.Modifiers.begin(), modifiers.begin(), modifiers.end());
			at = derived->baseObject();
			if (!at) break;
		}
		if (!at || dynamic_cast<const CDerivedObject *>(at))
		{
			why = "the modifiers of the node are on no object";
			return false;
		}
		stack.push_back(at);
		plan.Object = classNameOf(at);
	}

	const CReferrerIndex uses(container);
	if (!uses.unreadUsers().empty())
	{
		why = "the file holds objects whose references the library does not read (" + uses.describeUnreadUsers()
		    + "): whether one of them uses the object of the node cannot be told";
		return false;
	}
	{
		std::string others;
		uint count = 0;
		const std::vector<SReferrer> &users = uses.referrers(object);
		for (size_t i = 0; i < users.size(); ++i)
		{
			if (users[i].Owner == node) continue;
			if (!count) others = objectText(users[i].Owner);
			++count;
		}
		if (count)
		{
			why = "the object of the node is also the object of " + others + (count > 1 ? NLMISC::toString(" and of %u more", count - 1) : std::string())
			    + ", which would keep the old one. Make the object of the node unique in the modelling program first";
			return false;
		}
	}

	// what nothing refers to once the node has another object: every object all users of which are among them
	const uint32 count = container->storageObjectCount();
	std::set<const CSceneClass *> unused;
	unused.insert(object);
	for (bool more = true; more;)
	{
		more = false;
		for (uint32 i = 0; i < count; ++i)
		{
			const CSceneClass *candidate = container->getByStorageIndex(i);
			const std::vector<SReferrer> &users = uses.referrers(candidate);
			if (users.empty() || unused.count(candidate)) continue;
			bool all = true;
			for (size_t u = 0; u < users.size() && all; ++u)
				all = unused.count(users[u].Owner) != 0;
			if (!all) continue;
			unused.insert(candidate);
			more = true;
		}
	}
	for (size_t i = 0; i < stack.size(); ++i)
	{
		if (unused.count(stack[i])) continue;
		const std::vector<SReferrer> &users = uses.referrers(stack[i]);
		std::string other;
		for (size_t u = 0; u < users.size() && other.empty(); ++u)
			if (!unused.count(users[u].Owner)) other = objectText(users[u].Owner);
		why = NLMISC::toString("%s of the node (%s) is used by %s too, which would keep it. Make it unique in the modelling program first",
		    i + 1 == stack.size() ? "the object under the modifiers" : "a modifier", classNameOf(stack[i]).c_str(), other.c_str());
		return false;
	}

	// what the object is made of, down to the nodes: no other node, and nothing that is animated
	std::set<const CSceneClass *> parts;
	parts.insert(object);
	for (bool more = true; more;)
	{
		more = false;
		for (uint32 i = 0; i < count; ++i)
		{
			const CSceneClass *candidate = container->getByStorageIndex(i);
			if (parts.count(candidate)) continue;
			const std::vector<SReferrer> &users = uses.referrers(candidate);
			const CSceneClass *user = nullptr;
			for (size_t u = 0; u < users.size() && !user; ++u)
				if (parts.count(users[u].Owner)) user = users[u].Owner;
			if (!user) continue;
			if (const INode *other = dynamic_cast<const INode *>(candidate))
			{
				why = "the object of the node works by the node '" + nodeName(other) + "' (its " + classNameOf(user)
				    + " refers to it), which a mesh of its own does not follow. Take that modifier off in the modelling program first";
				return false;
			}
			if (isController(candidate) && !controllerStands(candidate, why)) return false;
			parts.insert(candidate);
			more = true;
		}
	}

	uint16 classIndex = 0;
	if (!classDirectory->findIndex(CEditableMesh::SuperClassId, CEditableMesh::ClassId, classIndex)
	    || !classDirectory->findIndex(CEditableMesh::MasterPointControllerSuperClassId, CEditableMesh::MasterPointControllerClassId, classIndex))
	{
		why = "the file holds no Editable Mesh, and so no class entry for one. Add any Editable Mesh to the scene in the modelling program and save it";
		return false;
	}
	for (uint32 i = 0; i < count; ++i)
		if (unused.count(container->getByStorageIndex(i))) plan.Unused.push_back(i);
	// (a new object takes the index of the scene object, the last of the file)
	plan.ControllerIndex = count - 1;
	plan.MeshIndex = count;
	return true;
}

bool setNodeMesh(CScene *scene, const CClassDirectory3 *classDirectory, CNodeImpl *node, const CEditableMesh::SMesh &mesh, SNodeMeshEdit &made,
    std::string &why)
{
	if (!canSetNodeMesh(scene, classDirectory, node, mesh, made, why)) return false;
	CSceneClassContainer *container = scene->container();
	uint16 controllerClass = 0, meshClass = 0;
	classDirectory->findIndex(CEditableMesh::MasterPointControllerSuperClassId, CEditableMesh::MasterPointControllerClassId, controllerClass);
	classDirectory->findIndex(CEditableMesh::SuperClassId, CEditableMesh::ClassId, meshClass);
	uint added = 0;
	std::string failed;
	std::vector<uint8> content;
	CReferenceMaker *object = nullptr;
	if (CSceneClass *controller = container->appendObject(controllerClass, std::vector<uint8>(), failed))
	{
		++added;
		// (files store the object without content as an empty chunk that is no container)
		controller->setReadAsLeaf(true);
		if (CEditableMesh::buildContent(scene->version(), node->chunksWere64Bit(), (sint32)made.ControllerIndex, mesh, content, failed))
			object = dynamic_cast<CReferenceMaker *>(container->appendObject(meshClass, content, failed));
		if (object) ++added;
	}
	if (!object || !node->replaceReference(s_ObjectReference, object, failed))
	{
		why = failed.empty() ? "the object added is no Editable Mesh" : failed;
		std::string undone;
		if (!container->removeLast(added, undone)) why += " (and the objects added could not be taken out again: " + undone + ")";
		made = SNodeMeshEdit();
		return false;
	}
	return true;
}

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
