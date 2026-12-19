/**
 * \file max_scene_instances.cpp
 * \brief The instances of an instance group of MAXSCENE (see max_scene.h): which nodes the instance group export
 * writes as instances, and the name of the shape of each. A source of the instance group export and the Material
 * Editor, apart from the sources of the shape process, which reads none of the rows it names.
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

#include <nel/misc/types_nl.h>
#include "max_scene.h"

#include <cstring>
#include <string>

#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>

#include "../pipeline_max/storage_object.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/param_block_2.h"

#include "appdata_util.h"
#include "export_ids.h"
#include "xref_resolve.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace MAXSCENE {

// ---------------------------------------------------------------------------------------------
// The instances of an instance group, as the instance group export takes them (it kept these as statics of its own).

static const NLMISC::CClassId CLASSID_RKL_PATCH_OBJECT(0x368c679f, 0x711c22ee);
static const NLMISC::CClassId CLASSID_TARGET_OBJECT(0x00001020, 0x00000000);
static const uint32 CLASSID_PARTA_DUMMY = 0x876234;
static const TSClassId SCLASS_GEOMOBJECT = 0x00000010;

bool isZone(INode &node)
{
	CSceneClass *obj = XREFRESOLVE::baseObjectOf(node);
	return obj && obj->classDesc()->classId() == CLASSID_RKL_PATCH_OBJECT;
}

bool isMesh(INode &node, bool excludeCollision)
{
	CSceneClass *obj = XREFRESOLVE::baseObjectOf(node);
	if (!obj) return false;
	if (obj->classDesc()->superClassId() != SCLASS_GEOMOBJECT) return false;
	if (obj->classDesc()->classId() == CLASSID_TARGET_OBJECT) return false;
	if (excludeCollision)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
		if (n && APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_COLLISION, 0) == 1) return false;
	}
	return true;
}

bool isDummy(INode &node)
{
	CSceneClass *obj = XREFRESOLVE::baseObjectOf(node);
	return obj && obj->classDesc()->classId().a() == CLASSID_PARTA_DUMMY;
}

bool isParticleSystemObject(CSceneClass *object)
{
	return object && object->classDesc()->classId().a() == CLASSID_PARTA_NEL_PS;
}

CParamBlock2 *particleSystemBlock(CSceneClass *object)
{
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(object);
	for (uint i = 0; rm && i < rm->nbReferences(); ++i)
	{
		if (CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(rm->getReference(i)))
			return pb2;
	}
	return NULL;
}

bool particleSystemFile(CSceneClass *object, std::string &file)
{
	CParamBlock2 *pb2 = particleSystemBlock(object);
	return pb2 && pb2->getText((uint16)CNelParticleSystem::ParamFileName, file);
}

bool isInstanceGroupInstance(INode &node)
{
	const int accelerator = APPDATA::getScriptAppDataInt(dynamic_cast<CNodeImpl *>(&node), NEL3D_APPDATA_ACCEL, 32);
	return (accelerator & 3) == 0 && !isZone(node) && (isMesh(node) || isDummy(node));
}

std::string instanceShapeName(INode &node)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	std::string nodeName = n ? ucstring(n->userName()).toUtf8() : std::string();
	CSceneClass *obj = XREFRESOLVE::baseObjectOf(node);

	// A particle system: the file it holds
	if (isParticleSystemObject(obj))
	{
		std::string psName;
		if (particleSystemFile(obj, psName) && !psName.empty())
			return NLMISC::CFile::getFilename(psName);
	}

	// The Instance shape of the node
	std::string s;
	if (n && APPDATA::getScriptAppData(n, NEL3D_APPDATA_INSTANCE_SHAPE, s))
		return s.empty() ? nodeName : s;

	// The Instance shape of its object
	if (obj && APPDATA::getScriptAppData(obj, NEL3D_APPDATA_INSTANCE_SHAPE, s))
		return s.empty() ? nodeName : NLMISC::CFile::getFilename(s);

	return nodeName;
}

} /* namespace MAXSCENE */

/* end of file */
