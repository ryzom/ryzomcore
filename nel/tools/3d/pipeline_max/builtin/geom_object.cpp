/**
 * \file geom_object.cpp
 * \brief CGeomGeomObject
 * \date 2012-08-22 08:58GMT
 * \author Jan Boon (Kaetemi)
 * CGeomGeomObject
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
#include "geom_object.h"

// STL includes
#include <algorithm>

// NeL includes
// #include <nel/misc/debug.h>

// Project includes

// using namespace std;
// using namespace NLMISC;

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

#define PMB_GEOM_UNKNOWN0900_CHUNK_ID 0x0900
#define PMB_GEOM_BUFFERS_CHUNK_ID 0x08fe

CGeomObject::CGeomObject(CScene *scene) : CObject(scene), m_Unknown0900(nullptr)
    , m_GeomBuffers(nullptr)
{

}

CGeomObject::~CGeomObject()
{
	if (!m_ChunksOwnsPointers)
	{
		m_Unknown0900 = nullptr;
		m_GeomBuffers = nullptr;
	}
}

const ucstring CGeomObject::DisplayName = ucstring("GeomObject");
const char *CGeomObject::InternalName = "GeomObject";
const char *CGeomObject::InternalNameUnknown = "GeomObjectUnknown";
const NLMISC::CClassId CGeomObject::ClassId = NLMISC::CClassId(0x37097c44, 0x38aa3f24); /* Not official, please correct */
const TSClassId CGeomObject::SuperClassId = 0x00000010;
const CGeomObjectClassDesc GeomObjectClassDesc(&DllPluginDescBuiltin);
const CGeomObjectSuperClassDesc GeomObjectSuperClassDesc(&GeomObjectClassDesc);

void CGeomObject::parse(uint16 version, uint filter)
{
	if (filter == 0)
	{
		CObject::parse(version);
	}
	else if (filter == PMB_GEOM_OBJECT_PARSE_FILTER)
	{
		if (!m_ChunksOwnsPointers)
		{
			m_Unknown0900 = getChunk(PMB_GEOM_UNKNOWN0900_CHUNK_ID);
			m_GeomBuffers = static_cast<STORAGE::CGeomBuffers *>(getChunk(PMB_GEOM_BUFFERS_CHUNK_ID));
		}
	}
}

void CGeomObject::clean()
{
	CObject::clean();
}

void CGeomObject::build(uint16 version, uint filter)
{
	if (filter == 0)
	{
		CObject::build(version);
	}
	else if (filter == PMB_GEOM_OBJECT_PARSE_FILTER)
	{
		if (m_Unknown0900) putChunk(PMB_GEOM_UNKNOWN0900_CHUNK_ID, m_Unknown0900);
		if (m_GeomBuffers) putChunk(PMB_GEOM_BUFFERS_CHUNK_ID, m_GeomBuffers);
	}
}

void CGeomObject::disown()
{
	m_Unknown0900 = nullptr;
	m_GeomBuffers = nullptr;
	CObject::disown();
}

void CGeomObject::init()
{
	CObject::init();
}

bool CGeomObject::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CObject::inherits(classId);
}

const ISceneClassDesc *CGeomObject::classDesc() const
{
	return &GeomObjectClassDesc;
}

void CGeomObject::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	if (filter == 0)
	{
		CObject::toStringLocal(ostream, pad);
	}
	else if (filter == PMB_GEOM_OBJECT_PARSE_FILTER)
	{
		std::string padpad = pad + "\t";
		if (m_Unknown0900)
		{
			ostream << "\n" << pad << "GeomObject Unknown 0x0900: ";
			m_Unknown0900->toString(ostream, padpad);
		}
		if (m_GeomBuffers)
		{
			ostream << "\n" << pad << "GeomBuffers: ";
			m_GeomBuffers->toString(ostream, padpad);
		}
	}
}

void CGeomObject::triangulatePolyFace(std::vector<STORAGE::CGeomTriIndex> &triangles, const STORAGE::CGeomPolyFaceInfo &polyFace)
{
	std::vector<STORAGE::CGeomTriIndex> corners;
	triangulatePolyFaceCorners(corners, polyFace);
	for (std::vector<STORAGE::CGeomTriIndex>::size_type i = 0; i < corners.size(); ++i)
	{
		STORAGE::CGeomTriIndex tri;
		tri.a = polyFace.Vertices[corners[i].a];
		tri.b = polyFace.Vertices[corners[i].b];
		tri.c = polyFace.Vertices[corners[i].c];
		triangles.push_back(tri);
	}
}

static void addCornerTriangle(std::vector<STORAGE::CGeomTriIndex> &triangles, uint32 a, uint32 b, uint32 c)
{
	STORAGE::CGeomTriIndex tri;
	tri.a = a;
	tri.b = b;
	tri.c = c;
	triangles.push_back(tri);
}

void CGeomObject::triangulatePolyFaceCorners(std::vector<STORAGE::CGeomTriIndex> &triangles, const STORAGE::CGeomPolyFaceInfo &polyFace)
{
	nlassert(polyFace.Vertices.size() >= 3);
	nlassert(polyFace.Triangulation.size() == polyFace.Vertices.size() - 3);
	const uint32 nbVert = (uint32)polyFace.Vertices.size();
	const uint32 nbCuts = (uint32)polyFace.Triangulation.size();

	// A face of three corners is its own triangle, with its corners in their order
	if (nbVert == 3)
	{
		addCornerTriangle(triangles, 0, 1, 2);
		return;
	}

	// A quad: the triangle from the first end of its cut along the edges to the second end, then the triangle from the
	// second end along the edges back to the first
	if (nbVert == 4)
	{
		const uint32 a = polyFace.Triangulation[0].first;
		const uint32 b = polyFace.Triangulation[0].second;
		nlassert(a < 4 && b == ((a + 2) & 3));
		addCornerTriangle(triangles, a, (a + 1) & 3, b);
		addCornerTriangle(triangles, b, (b + 1) & 3, a);
		return;
	}

	// A face of more corners: the cuts in their order each divide the part of the face that holds both their ends, in two
	// parts that keep their corners in their order in the face: the corners from the lower end of the cut to the higher
	// one, which take the place of the divided part, and the others with both ends, which go after the parts. At the end
	// the parts are the triangles, in that order.
	std::vector<std::vector<uint32> > parts(1);
	for (uint32 i = 0; i < nbVert; ++i)
		parts[0].push_back(i);
	for (uint32 i = 0; i < nbCuts; ++i)
	{
		const uint32 a = std::min(polyFace.Triangulation[i].first, polyFace.Triangulation[i].second);
		const uint32 b = std::max(polyFace.Triangulation[i].first, polyFace.Triangulation[i].second);
		uint32 p = 0, ia = 0, ib = 0;
		for (; p < (uint32)parts.size(); ++p)
		{
			const std::vector<uint32> &part = parts[p];
			const std::vector<uint32>::const_iterator ita = std::find(part.begin(), part.end(), a);
			const std::vector<uint32>::const_iterator itb = std::find(part.begin(), part.end(), b);
			if (ita != part.end() && itb != part.end())
			{
				ia = (uint32)(ita - part.begin());
				ib = (uint32)(itb - part.begin());
				break;
			}
		}
		// (a cut joins two corners of one part that are not next to each other in it)
		nlassert(p < (uint32)parts.size());
		nlassert(ib - ia >= 2 && ib - ia <= (uint32)parts[p].size() - 2);
		std::vector<uint32> outer(parts[p].begin(), parts[p].begin() + ia + 1);
		outer.insert(outer.end(), parts[p].begin() + ib, parts[p].end());
		std::vector<uint32> inner(parts[p].begin() + ia, parts[p].begin() + ib + 1);
		parts[p].swap(inner);
		parts.push_back(outer);
	}
	for (uint32 p = 0; p < (uint32)parts.size(); ++p)
	{
		nlassert(parts[p].size() == 3);
		addCornerTriangle(triangles, parts[p][0], parts[p][1], parts[p][2]);
	}
}

IStorageObject *CGeomObject::createChunkById(uint16 id, bool container)
{
	switch (id)
	{
	case PMB_GEOM_UNKNOWN0900_CHUNK_ID:
		return new CStorageArray<sint32>();
	case PMB_GEOM_BUFFERS_CHUNK_ID:
		return new STORAGE::CGeomBuffers();
	}
	return CObject::createChunkById(id, container);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
