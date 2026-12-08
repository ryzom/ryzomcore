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
static const NLMISC::CClassId CLASSID_PARAM_BLOCK_2(0x00000082, 0x00000000);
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

bool particleSystemFile(CSceneClass *object, std::string &file)
{
	// The constant string parameter 0 of the first ParamBlock2 the object references, from the raw records of the block:
	// 0x000e = [u16 parameter id][u16 type][10 bytes][flag byte, bit 0x40: a constant value follows][u32 length]
	// [characters, the null counted in the length]
	const uint16 paramId = 0;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(object);
	if (!rm) return false;
	CReferenceMaker *pb2 = nullptr;
	for (uint i = 0; i < rm->nbReferences() && !pb2; ++i)
	{
		CReferenceMaker *r = dynamic_cast<CReferenceMaker *>(rm->getReference(i));
		if (r && dynamic_cast<CSceneClass *>(r) && dynamic_cast<CSceneClass *>(r)->classDesc()->classId() == CLASSID_PARAM_BLOCK_2)
			pb2 = r;
	}
	if (!pb2) return false;
	const CStorageContainer::TStorageObjectContainer &orphans = pb2->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first != 0x000e) continue;
		CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
		if (!raw || raw->Value.size() < 15) continue;
		uint16 id;
		memcpy(&id, nlVectorData(raw->Value), 2);
		if (id != paramId) continue;
		uint8 flag = raw->Value[14];
		if (!(flag & 0x40)) return false; // controller-backed, not a constant
		if (raw->Value.size() < 15 + 4) return false;
		uint32 len;
		memcpy(&len, nlVectorData(raw->Value) + 15, 4);
		if (len > raw->Value.size() - 19) len = (uint32)(raw->Value.size() - 19);
		std::string s((const char *)nlVectorData(raw->Value) + 19, len);
		while (!s.empty() && s[s.size() - 1] == '\0') s.resize(s.size() - 1);
		file = s;
		return true;
	}
	return false;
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
