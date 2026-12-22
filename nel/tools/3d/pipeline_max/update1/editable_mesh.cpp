/**
 * \file editable_mesh.cpp
 * \brief CEditableMesh
 * \date 2012-08-26 12:11GMT
 * \author Jan Boon (Kaetemi)
 * CEditableMesh
 */

/*
 * Copyright (C) 2012  by authors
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
#include "editable_mesh.h"

// STL includes
#include <cstring>
#include <iomanip>

// NeL includes
// #include <nel/misc/debug.h>
#include <nel/misc/common.h>

// Project includes
#include "../builtin/storage/geom_buffers.h"
#include "../storage_bytes.h"
#include "update1.h"

using namespace std;
// using namespace NLMISC;

namespace PIPELINE {
namespace MAX {
namespace UPDATE1 {

CEditableMesh::CEditableMesh(CScene *scene) : CTriObject(scene)
{

}

CEditableMesh::~CEditableMesh()
{
	if (!m_ChunksOwnsPointers)
	{
		for (TStorageObjectContainer::iterator it = m_EditableMeshUnknown.begin(), end = m_EditableMeshUnknown.end(); it != end; ++it)
			delete it->second;
		m_EditableMeshUnknown.clear();
	}
}

const ucstring CEditableMesh::DisplayName = ucstring("EditableMesh");
const char *CEditableMesh::InternalName = "EditableMesh";
const NLMISC::CClassId CEditableMesh::ClassId = NLMISC::CClassId(0xe44f10b3, 0x00000000);
const TSClassId CEditableMesh::SuperClassId = 0x00000010; // GeomObject (== CTriObject::SuperClassId); literal to avoid cross-TU static-init-order dependency
const CEditableMeshClassDesc EditableMeshClassDesc(&DllPluginDescUpdate1);

void CEditableMesh::parse(uint16 version, uint filter)
{
	CTriObject::parse(version);

	IStorageObject *so;
	so = getChunk(0x3001);
	if (so)
	{
		m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x3001, so));
		for (; ; )
		{
			if (peekChunk() == 0x2845)
			{
				so = getChunk(0x2845);
				m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x2845, so));
			}
			else if (peekChunk() == 0x2846)
			{
				so = getChunk(0x2846);
				m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x2846, so));
			}
			else if (peekChunk() == 0x2847)
			{
				so = getChunk(0x2847);
				m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x2847, so));
			}
			else break;
		}
	}
	for (; ; )
	{
		so = getChunk(0x3003);
		if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x3003, so));
		else break;
		so = getChunk(0x3004);
		if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x3004, so));
	}
	so = getChunk(0x3002);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x3002, so));
	so = getChunk(0x4020);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x4020, so));
	so = getChunk(0x4024);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x4024, so));
	so = getChunk(0x4025);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x4025, so));
	so = getChunk(0x4026);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x4026, so));
	so = getChunk(0x402c);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x402c, so));
	so = getChunk(0x402d);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x402d, so));
	so = getChunk(0x4030);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x4030, so));
	so = getChunk(0x4034);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x4034, so));
	so = getChunk(0x4038);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x4038, so));
	so = getChunk(0x403b);
	if (so) m_EditableMeshUnknown.push_back(TStorageObjectWithId(0x403b, so));

	CTriObject::parse(version, PMB_TRI_OBJECT_PARSE_FILTER);
}

void CEditableMesh::clean()
{
	CTriObject::clean();
}

void CEditableMesh::build(uint16 version, uint filter)
{
	CTriObject::build(version);

	for (TStorageObjectContainer::iterator it = m_EditableMeshUnknown.begin(), end = m_EditableMeshUnknown.end(); it != end; ++it)
		putChunk(it->first, it->second);

	CTriObject::build(version, PMB_TRI_OBJECT_PARSE_FILTER);
}

void CEditableMesh::disown()
{
	m_EditableMeshUnknown.clear();
	CTriObject::disown();
}

void CEditableMesh::init()
{
	CTriObject::init();
}

bool CEditableMesh::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CTriObject::inherits(classId);
}

const ISceneClassDesc *CEditableMesh::classDesc() const
{
	return &EditableMeshClassDesc;
}

void CEditableMesh::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CTriObject::toStringLocal(ostream, pad);

	std::string padpad = pad + "\t";
	sint i = 0;
	for (TStorageObjectContainer::const_iterator it = m_EditableMeshUnknown.begin(), end = m_EditableMeshUnknown.end(); it != end; ++it)
	{
		std::stringstream ss;
		ss << std::hex << std::setfill('0');
		ss << std::setw(4) << it->first;
		ostream << "\n" << pad << "EditableMeshUnkown[" << i << "] 0x" << ss.str() << ": ";
		it->second->toString(ostream, padpad);
		++i;
	}

	CTriObject::toStringLocal(ostream, pad, PMB_TRI_OBJECT_PARSE_FILTER);
}

bool CEditableMesh::softSelection() const
{
	for (TStorageObjectContainer::const_iterator it = m_EditableMeshUnknown.begin(), end = m_EditableMeshUnknown.end(); it != end; ++it)
	{
		if (it->first != 0x4020)
			continue;
		const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
		if (!raw || raw->Value.size() < 4)
			return false;
		uint32 on;
		memcpy(&on, &raw->Value[0], 4);
		return on != 0;
	}
	return false;
}

////////////////////////////////////////////////////////////////////////

const NLMISC::CClassId CEditableMesh::MasterPointControllerClassId = NLMISC::CClassId(0x0d9c20ff, 0x00000000);
const TSClassId CEditableMesh::MasterPointControllerSuperClassId = 0x00009010;

CEditableMesh::SFace::SFace()
    : SmoothingGroups(0)
    , MaterialId(0)
    , VisibleEdges(0)
{
	V[0] = V[1] = V[2] = 0;
}

bool CEditableMesh::checkMesh(const SMesh &mesh, std::string &why)
{
	if (mesh.Verts.empty() || mesh.Faces.empty())
	{
		why = mesh.Verts.empty() ? "the mesh has no vertices" : "the mesh has no faces";
		return false;
	}
	for (size_t i = 0; i < mesh.Verts.size(); ++i)
	{
		const NLMISC::CVector &v = mesh.Verts[i];
		if (!NLMISC::isValidDouble(v.x) || !NLMISC::isValidDouble(v.y) || !NLMISC::isValidDouble(v.z))
		{
			why = NLMISC::toString("a coordinate of the vertex %u is no finite number", (uint32)i);
			return false;
		}
	}
	for (size_t i = 0; i < mesh.Faces.size(); ++i)
	{
		const SFace &f = mesh.Faces[i];
		for (uint c = 0; c < 3; ++c)
		{
			if (f.V[c] >= mesh.Verts.size())
			{
				why = NLMISC::toString("the face %u has the vertex %u, the mesh has %u (0 to %u)", (uint32)i, f.V[c], (uint32)mesh.Verts.size(),
				    (uint32)mesh.Verts.size() - 1);
				return false;
			}
		}
		if (f.V[0] == f.V[1] || f.V[1] == f.V[2] || f.V[2] == f.V[0])
		{
			why = NLMISC::toString("the face %u has a vertex twice (%u, %u, %u)", (uint32)i, f.V[0], f.V[1], f.V[2]);
			return false;
		}
		if (f.VisibleEdges > 7)
		{
			why = NLMISC::toString("the visible edges of the face %u are 0x%x: a face has three", (uint32)i, (uint32)f.VisibleEdges);
			return false;
		}
	}
	return true;
}

bool CEditableMesh::buildContent(uint16 sceneVersion, bool wideHeaders, sint32 masterPointController, const SMesh &mesh, std::vector<uint8> &content,
    std::string &why)
{
	const bool wide = wideHeaders;
	content.clear();
	if (sceneVersion != Version9)
	{
		why = NLMISC::toString("an Editable Mesh is made for files of the Scene version 0x%04x, this file is 0x%04x", (uint32)Version9, (uint32)sceneVersion);
		return false;
	}
	if (!checkMesh(mesh, why)) return false;

	bytesPutLeaf32(content, 0x2034, (uint32)masterPointController, wide);
	bytesPutReferenceState(content, std::vector<bool>(1, masterPointController >= 0), wide);
	// the soft selection (off, falloff 20, no pinch, no bubble), then values nothing here reads
	bytesPutLeaf32(content, 0x4020, 0, wide);
	{
		std::vector<uint8> falloff;
		bytesPutFloat(falloff, 20.0f);
		bytesPutLeaf(content, 0x4024, falloff, wide);
	}
	bytesPutLeaf32(content, 0x4025, 0, wide);
	bytesPutLeaf32(content, 0x4026, 0, wide);
	bytesPutLeaf32(content, 0x402c, 0, wide);
	bytesPutLeaf32(content, 0x402d, 0, wide);
	bytesPutLeaf32(content, 0x4030, 0, wide);
	bytesPutLeaf32(content, 0x4034, 0, wide);
	bytesPutLeaf32(content, 0x4038, 0, wide);
	bytesPutLeaf32(content, 0x403b, 1, wide);
	{
		// five intervals, each of every time, and a value of all bits
		std::vector<uint8> validity;
		for (uint i = 0; i < 5; ++i)
		{
			bytesPut32(validity, 0x80000000u);
			bytesPut32(validity, 0x7fffffffu);
		}
		bytesPut32(validity, 0xffffffffu);
		bytesPutLeaf(content, 0x0900, validity, wide);
	}
	{
		std::vector<uint8> buffers;
		bytesPutLeaf32(buffers, 0x0906, 0x00000202, wide);
		{
			std::vector<uint8> ten;
			bytesPutFloat(ten, 10.0f);
			bytesPutLeaf(buffers, 0x0908, ten, wide);
		}
		std::vector<uint8> verts;
		bytesPut32(verts, (uint32)mesh.Verts.size());
		for (size_t i = 0; i < mesh.Verts.size(); ++i)
		{
			bytesPutFloat(verts, mesh.Verts[i].x);
			bytesPutFloat(verts, mesh.Verts[i].y);
			bytesPutFloat(verts, mesh.Verts[i].z);
		}
		bytesPutLeaf(buffers, 0x0914, verts, wide);
		std::vector<uint8> faces;
		bytesPut32(faces, (uint32)mesh.Faces.size());
		for (size_t i = 0; i < mesh.Faces.size(); ++i)
		{
			const SFace &f = mesh.Faces[i];
			for (uint c = 0; c < 3; ++c)
				bytesPut32(faces, f.V[c]);
			bytesPut32(faces, f.SmoothingGroups);
			// (the bits above the edges, among them that the face has map vertices, that it is hidden: none)
			bytesPut32(faces, ((uint32)f.MaterialId << 16) | f.VisibleEdges);
		}
		bytesPutLeaf(buffers, 0x0912, faces, wide);
		bytesPutLeaf32(buffers, 0x0924, 0, wide);
		bytesPutLeaf32(buffers, 0x0928, 0, wide);
		bytesPutLeaf32(buffers, 0x092a, 1, wide);
		bytesPutContainer(content, 0x08fe, buffers, wide);
	}
	{
		// (settings nothing here reads)
		std::vector<uint8> settings;
		bytesPutLeaf32(settings, 0x300d, 5, wide);
		bytesPutLeaf32(settings, 0x300e, 2, wide);
		bytesPutLeaf32(settings, 0x300f, 2, wide);
		bytesPutLeaf32(settings, 0x3014, 2, wide);
		bytesPutLeaf32(settings, 0x3015, 3, wide);
		std::vector<uint8> ten, twenty;
		bytesPutFloat(ten, 10.0f);
		bytesPutFloat(twenty, 20.0f);
		bytesPutLeaf(settings, 0x3010, ten, wide);
		bytesPutLeaf(settings, 0x3017, twenty, wide);
		bytesPutLeaf(settings, 0x3012, twenty, wide);
		bytesPutLeaf32(settings, 0x3013, 0, wide);
		bytesPutLeaf32(settings, 0x3016, 1, wide);
		bytesPutLeaf32(settings, 0x301c, 0, wide);
		bytesPutLeaf32(settings, 0x3019, 0, wide);
		bytesPutLeaf32(settings, 0x301a, 2, wide);
		bytesPutLeaf32(settings, 0x301d, 20000, wide);
		bytesPutLeaf32(settings, 0x301b, 0, wide);
		bytesPutLeaf32(settings, 0x301e, 1, wide);
		bytesPutContainer(content, 0x0901, settings, wide);
	}
	bytesPutLeaf32(content, 0x0902, 0, wide);
	bytesPutLeaf32(content, 0x0904, 1, wide);
	bytesPutLeaf32(content, 0x0903, 0, wide);
	return true;
}

bool CEditableMesh::mesh(SMesh &out, std::string &why) const
{
	out = SMesh();
	const BUILTIN::STORAGE::CGeomBuffers *buffers = geomBuffers();
	const std::vector<NLMISC::CVector> *verts = buffers ? buffers->triVertices() : nullptr;
	const std::vector<BUILTIN::STORAGE::CGeomTriIndexInfo> *faces = buffers ? buffers->triFaces() : nullptr;
	if (!verts || !faces)
	{
		why = "the object stores no triangle mesh";
		return false;
	}
	out.Verts = *verts;
	out.Faces.resize(faces->size());
	for (size_t i = 0; i < faces->size(); ++i)
	{
		// (the names of the two last fields are not what they hold: geom_buffers.h)
		const BUILTIN::STORAGE::CGeomTriIndexInfo &f = (*faces)[i];
		out.Faces[i].V[0] = f.a;
		out.Faces[i].V[1] = f.b;
		out.Faces[i].V[2] = f.c;
		out.Faces[i].SmoothingGroups = f.alwaysOne;
		out.Faces[i].MaterialId = (uint16)(f.smoothingGroups >> 16);
		out.Faces[i].VisibleEdges = (uint8)(f.smoothingGroups & 7);
	}
	return true;
}

////////////////////////////////////////////////////////////////////////

IStorageObject *CEditableMesh::createChunkById(uint16 id, bool container)
{
	return CTriObject::createChunkById(id, container);
}

} /* namespace UPDATE1 */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
