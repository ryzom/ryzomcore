/**
 * \file geom_buffers.cpp
 * \brief CGeomBuffers
 * \date 2012-08-25 07:55GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 * \author Claude Fable 5
 * \author Claude Opus 5.5
 * CGeomBuffers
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
#include "geom_buffers.h"

// STL includes
#include <map>
#include <sstream>

// NeL includes
// #include <nel/misc/debug.h>s

// Project includes
#include "../../storage_array.h"
#include "../../storage_stream.h"
#include "../../storage_value.h"

// using namespace std;
// using namespace NLMISC;

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {
namespace STORAGE {

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

#define PMBS_GEOM_BUFFERS_PARSE 1

// Elevate warnings to errors in this file for stricter reading
#undef nlwarning
#define nlwarning nlerror

// Elevate debug to error in this file for debugging
// #undef nldebug
// #define nldebug nlerror

// Chunk identifiers
#define PMBS_GEOM_BUFFERS_TRI_A_VERTEX_CHUNK_ID 0x0914
#define PMBS_GEOM_BUFFERS_TRI_A_INDEX_CHUNK_ID 0x0912
#define PMBS_GEOM_BUFFERS_TRI_B_VERTEX_CHUNK_ID 0x0916
#define PMBS_GEOM_BUFFERS_TRI_B_INDEX_CHUNK_ID 0x0918
#define PMBS_GEOM_BUFFERS_TRI_C_VERTEX_CHUNK_ID 0x0938
#define PMBS_GEOM_BUFFERS_TRI_C_INDEX_CHUNK_ID 0x0942
#define PBMS_GEOM_BUFFERS_POLY_A_VERTEX_CHUNK_ID 0x0100
#define PBMS_GEOM_BUFFERS_POLY_A_EDGE_CHUNK_ID 0x010a
#define PBMS_GEOM_BUFFERS_POLY_A_FACE_CHUNK_ID 0x011a
// Map-channel chunk family, repeated per stored channel in file order (corpus-established:
// 0x0959 always 4 bytes, 0x2398 always 4 bytes value 1, 0x2394/0x2396 always exactly
// count-prefixed at stride 12; EditableMesh only, stable from version 3 through version 2010).
#define PMBS_GEOM_BUFFERS_MAP_CHANNEL_CHUNK_ID 0x0959
#define PMBS_GEOM_BUFFERS_MAP_SUPPORT_CHUNK_ID 0x2398
#define PMBS_GEOM_BUFFERS_MAP_VERTEX_CHUNK_ID 0x2394
#define PMBS_GEOM_BUFFERS_MAP_FACE_CHUNK_ID 0x2396
// Map channels of the poly mesh: the channel count (0x0120, not read), then per stored channel its
// index, its map vertices (CGeomPolyMapVerts) and its map faces (CGeomPolyMapFaces); EditablePoly
// only. The count and the index stay raw leaves (CStorageRaw::getU32).
#define PMBS_GEOM_BUFFERS_POLY_MAP_CHANNEL_CHUNK_ID 0x0124
#define PMBS_GEOM_BUFFERS_POLY_MAP_VERTEX_CHUNK_ID 0x0128
#define PMBS_GEOM_BUFFERS_POLY_MAP_FACE_CHUNK_ID 0x012b

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

void CGeomTriIndex::serial(NLMISC::IStream &stream)
{
	stream.serial(a);
	stream.serial(b);
	stream.serial(c);
}

std::string CGeomTriIndex::toString() const
{
	std::stringstream ss;
	ss << a << " " << b << " " << c;
	return ss.str();
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

void CGeomTriIndexInfo::serial(NLMISC::IStream &stream)
{
	stream.serial(a);
	stream.serial(b);
	stream.serial(c);
	stream.serial(alwaysOne);
	stream.serial(smoothingGroups);
}

std::string CGeomTriIndexInfo::toString() const
{
	std::stringstream ss;
	ss << a << " " << b << " " << c << ", " << alwaysOne << " " << smoothingGroups;
	return ss.str();
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

void CGeomPolyVertexInfo::serial(NLMISC::IStream &stream)
{
	stream.serial(i1);
	stream.serial(v);
}

std::string CGeomPolyVertexInfo::toString() const
{
	std::stringstream ss;
	ss << "0x" << NLMISC::toString("%x", i1) << ", " << v.toString();
	return ss.str();
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

void CGeomPolyEdgeInfo::serial(NLMISC::IStream &stream)
{
	stream.serial(i1);
	stream.serial(a);
	stream.serial(b);
}

std::string CGeomPolyEdgeInfo::toString() const
{
	std::stringstream ss;
	ss << "0x" << NLMISC::toString("%x", i1) << ", " << a << " " << b;
	return ss.str();
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CGeomPolyFaceInfo::CGeomPolyFaceInfo() : I1(0), Material(0), SmoothingGroups(0)
{

}

void CGeomPolyFaceInfo::serial(NLMISC::IStream &stream)
{
	// nldebug("go");
	stream.serialCont(Vertices);
	// nldebug("%i vertices", Vertices.size());
	uint16 bitfield;
	if (!stream.isReading())
	{
		/*nldebug("writing");*/
		bitfield = 0x0000;
		if (I1) bitfield |= 0x0001;
		// bitfield |= 0x0002;
		// bitfield |= 0x0004;
		if (Material) bitfield |= 0x0008;
		if (SmoothingGroups) bitfield |= 0x0010;
		if (Triangulation.size()) bitfield |= 0x0020;
		// bitfield |= 0x0040;
		// bitfield |= 0x0080;
	}
	stream.serial(bitfield);
	// nldebug("bitfield 0x%x", (uint32)bitfield);
	if (bitfield & 0x0001) { /*nldebug("i1");*/ stream.serial(I1); nlassert(I1); bitfield &= ~0x0001; }
	else I1 = 0;
	if (bitfield & 0x0008) { /*nldebug("material");*/ stream.serial(Material); nlassert(Material); bitfield &= ~0x0008; }
	else Material = 0;
	if (bitfield & 0x0010) { /*nldebug("smoothing");*/ stream.serial(SmoothingGroups); nlassert(SmoothingGroups); bitfield &= ~0x0010; }
	else SmoothingGroups = 0;
	if (bitfield & 0x0020)
	{
		/*nldebug("triangles");*/
		if (stream.isReading()) Triangulation.resize(Vertices.size() - 3);
		else nlassert(Triangulation.size() == Vertices.size() - 3);
		for (std::vector<std::pair<uint32, uint32> >::size_type i = 0; i < Triangulation.size(); ++i)
		{
			stream.serial(Triangulation[i].first);
			/*nldebug("cut from %i", Triangulation[i].first);*/
			nlassert(Triangulation[i].first < Vertices.size());
			stream.serial(Triangulation[i].second);
			/*nldebug("to %i", Triangulation[i].second);*/
			nlassert(Triangulation[i].second < Vertices.size());
		}
		nlassert(Triangulation.size());
		bitfield &= ~0x0020;
	}
	if (bitfield) nlerror("Remaining bitfield value 0x%x, please debug and implement", (uint32)bitfield);
}

std::string CGeomPolyFaceInfo::toString() const
{
	std::stringstream ss;
	ss << "( ";
	for (std::vector<uint32>::size_type i = 0; i < Vertices.size(); ++i)
	{
		ss << Vertices[i] << " ";
	}
	ss << ")";
	if (I1) ss << ", I1: " << "0x" << NLMISC::toString("%x", I1);
	if (Material) ss << ", M: " << Material;
	if (SmoothingGroups) ss << ", S: " << SmoothingGroups;
	if (Triangulation.size())
	{
		ss << ", ( ";
		for (std::vector<std::pair<uint32, uint32> >::size_type i = 0; i < Triangulation.size(); ++i)
		{
			ss << Triangulation[i].first << ":" << Triangulation[i].second << " ";
		}
		ss << ")";
	}
	ss << " ";
	return ss.str();
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CGeomPolyMapLeaf::CGeomPolyMapLeaf()
    : m_Decoded(false)
{
}

CGeomPolyMapLeaf::~CGeomPolyMapLeaf()
{
}

void CGeomPolyMapLeaf::serial(NLMISC::IStream &stream)
{
	// The bytes as read, written back as they are
	if (!m_Bytes.empty())
		stream.serialBuffer(&m_Bytes[0], (uint)m_Bytes.size());
	if (stream.isReading())
		m_Decoded = decode();
}

void CGeomPolyMapLeaf::setSize(sint32 size)
{
	m_Bytes.resize(size > 0 ? (size_t)size : 0);
}

bool CGeomPolyMapLeaf::getSize(sint32 &size) const
{
	size = (sint32)m_Bytes.size();
	return true;
}

////////////////////////////////////////////////////////////////////////

std::string CGeomPolyMapVerts::className() const
{
	return "GeomPolyMapVerts";
}

bool CGeomPolyMapVerts::decode()
{
	m_Verts.clear();
	if (m_Bytes.size() < 4)
		return false;
	CStorageStream stream(m_Bytes);
	uint32 count;
	stream.serial(count);
	if ((m_Bytes.size() - 4) / 12 != count || (m_Bytes.size() - 4) % 12)
		return false;
	std::vector<NLMISC::CVector> verts(count);
	for (uint32 i = 0; i < count; ++i)
		stream.serial(verts[i]);
	m_Verts.swap(verts);
	return true;
}

void CGeomPolyMapVerts::toString(std::ostream &ostream, const std::string &pad) const
{
	if (!decoded())
	{
		ostream << "(" << className() << ") { not decoded, " << m_Bytes.size() << " bytes } ";
		return;
	}
	ostream << "(" << className() << ") [" << m_Verts.size() << "] { ";
	for (size_t i = 0; i < m_Verts.size(); ++i)
		ostream << "{ " << m_Verts[i].toString() << " } ";
	ostream << "} ";
}

////////////////////////////////////////////////////////////////////////

std::string CGeomPolyMapFaces::className() const
{
	return "GeomPolyMapFaces";
}

bool CGeomPolyMapFaces::decode()
{
	m_Faces.clear();
	if (m_Bytes.size() % 4)
		return false;
	CStorageStream stream(m_Bytes);
	size_t left = m_Bytes.size() / 4;
	std::vector<std::vector<uint32> > faces;
	while (left)
	{
		// A degree of 0 is a face without corners (the geometry skips faces under three vertices)
		uint32 degree;
		stream.serial(degree);
		--left;
		if (degree > left)
			return false;
		faces.push_back(std::vector<uint32>(degree));
		for (uint32 k = 0; k < degree; ++k)
			stream.serial(faces.back()[k]);
		left -= degree;
	}
	m_Faces.swap(faces);
	return true;
}

void CGeomPolyMapFaces::toString(std::ostream &ostream, const std::string &pad) const
{
	if (!decoded())
	{
		ostream << "(" << className() << ") { not decoded, " << m_Bytes.size() << " bytes } ";
		return;
	}
	ostream << "(" << className() << ") [" << m_Faces.size() << "] { ";
	for (size_t i = 0; i < m_Faces.size(); ++i)
	{
		ostream << "( ";
		for (size_t j = 0; j < m_Faces[i].size(); ++j)
			ostream << m_Faces[i][j] << " ";
		ostream << ") ";
	}
	ostream << "} ";
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CGeomBuffers::CGeomBuffers()
{

}

CGeomBuffers::~CGeomBuffers()
{

}

std::string CGeomBuffers::className() const
{
	return "GeomBuffers";
}

void CGeomBuffers::toString(std::ostream &ostream, const std::string &pad) const
{
	CStorageContainer::toString(ostream, pad);
}

void CGeomBuffers::parse(uint16 version, uint filter)
{
#if PMBS_GEOM_BUFFERS_PARSE
	CStorageContainer::parse(version);
#else
	CStorageContainer::parse(version);
#endif
}

void CGeomBuffers::clean()
{
#if PMBS_GEOM_BUFFERS_PARSE
	CStorageContainer::clean();
#else
	CStorageContainer::clean();
#endif
}

void CGeomBuffers::build(uint16 version, uint filter)
{
#if PMBS_GEOM_BUFFERS_PARSE
	CStorageContainer::build(version);
#else
	CStorageContainer::build(version);
#endif
}

void CGeomBuffers::disown()
{
#if PMBS_GEOM_BUFFERS_PARSE
	CStorageContainer::disown();
#else
	CStorageContainer::disown();
#endif
}

const std::vector<NLMISC::CVector> *CGeomBuffers::triVertices() const
{
	const CStorageArraySizePre<NLMISC::CVector> *a =
		dynamic_cast<const CStorageArraySizePre<NLMISC::CVector> *>(findStorageObject(0x0914));
	return a ? &a->Value : nullptr;
}

const std::vector<CGeomTriIndexInfo> *CGeomBuffers::triFaces() const
{
	const CStorageArraySizePre<CGeomTriIndexInfo> *a =
		dynamic_cast<const CStorageArraySizePre<CGeomTriIndexInfo> *>(findStorageObject(0x0912));
	return a ? &a->Value : nullptr;
}

const std::vector<CGeomPolyVertexInfo> *CGeomBuffers::polyVertices() const
{
	const CStorageArraySizePre<CGeomPolyVertexInfo> *a =
		dynamic_cast<const CStorageArraySizePre<CGeomPolyVertexInfo> *>(findStorageObject(PBMS_GEOM_BUFFERS_POLY_A_VERTEX_CHUNK_ID));
	return a ? &a->Value : nullptr;
}

const std::vector<CGeomPolyFaceInfo> *CGeomBuffers::polyFaces() const
{
	const CStorageArrayDynSize<CGeomPolyFaceInfo> *a =
		dynamic_cast<const CStorageArrayDynSize<CGeomPolyFaceInfo> *>(findStorageObject(PBMS_GEOM_BUFFERS_POLY_A_FACE_CHUNK_ID));
	return a ? &a->Value : nullptr;
}

void CGeomBuffers::mapChannels(std::vector<CMapChannelView> &out) const
{
	// Walk the chunk list in file order; 0x0959 opens a new group, the family leaves that follow
	// attach to it. A family leaf before any 0x0959 opens an announce-less group (Channel -1, one
	// version 3 corpus witness) — the consumer decides what to do with it, matching the historical
	// raw read that skipped such channels.
	out.clear();
	bool haveGroup = false;
	for (TStorageObjectConstIt it = m_Chunks.begin(), end = m_Chunks.end(); it != end; ++it)
	{
		switch (it->first)
		{
		case PMBS_GEOM_BUFFERS_MAP_CHANNEL_CHUNK_ID:
			if (const CStorageValue<uint32> *v = dynamic_cast<const CStorageValue<uint32> *>(it->second))
			{
				out.resize(out.size() + 1);
				out.back().Channel = (sint32)v->Value;
				haveGroup = true;
			}
			break;
		case PMBS_GEOM_BUFFERS_MAP_SUPPORT_CHUNK_ID:
			if (const CStorageValue<uint32> *v = dynamic_cast<const CStorageValue<uint32> *>(it->second))
			{
				if (!haveGroup) { out.resize(out.size() + 1); haveGroup = true; }
				out.back().SupportFlag = v->Value;
				out.back().HasSupportFlag = true;
			}
			break;
		case PMBS_GEOM_BUFFERS_MAP_VERTEX_CHUNK_ID:
			if (const CStorageArraySizePre<NLMISC::CVector> *a = dynamic_cast<const CStorageArraySizePre<NLMISC::CVector> *>(it->second))
			{
				if (!haveGroup) { out.resize(out.size() + 1); haveGroup = true; }
				out.back().Verts = &a->Value;
			}
			break;
		case PMBS_GEOM_BUFFERS_MAP_FACE_CHUNK_ID:
			if (const CStorageArraySizePre<CGeomTriIndex> *a = dynamic_cast<const CStorageArraySizePre<CGeomTriIndex> *>(it->second))
			{
				if (!haveGroup) { out.resize(out.size() + 1); haveGroup = true; }
				out.back().Faces = &a->Value;
			}
			break;
		}
	}
}

void CGeomBuffers::polyMapChannels(std::vector<CPolyMapChannelView> &out) const
{
	// The groups in file order: 0x0124 opens a group, the map vertices and faces that follow attach to it
	out.clear();
	std::vector<uint8> stored; // per group: 1 its map vertices, 2 its map faces
	for (TStorageObjectConstIt it = m_Chunks.begin(), end = m_Chunks.end(); it != end; ++it)
	{
		const uint16 id = it->first;
		if (id == PMBS_GEOM_BUFFERS_POLY_MAP_CHANNEL_CHUNK_ID)
		{
			out.resize(out.size() + 1);
			stored.push_back(0);
			const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
			uint32 index;
			if (raw && raw->getU32(index))
			{
				out.back().Channel = (sint32)index;
				out.back().HasIndex = true;
			}
			else
			{
				out.back().Problem = "has an index that is not readable";
			}
			continue;
		}
		if (id != PMBS_GEOM_BUFFERS_POLY_MAP_VERTEX_CHUNK_ID && id != PMBS_GEOM_BUFFERS_POLY_MAP_FACE_CHUNK_ID)
			continue;
		if (out.empty())
		{
			out.resize(1);
			stored.push_back(0);
			out.back().Problem = "is stored without its index";
		}
		CPolyMapChannelView &group = out.back();
		const bool verts = id == PMBS_GEOM_BUFFERS_POLY_MAP_VERTEX_CHUNK_ID;
		const uint8 bit = verts ? 1 : 2;
		if (stored.back() & bit)
		{
			if (group.Problem.empty())
				group.Problem = verts ? "stores its map vertices twice" : "stores its map faces twice";
			continue;
		}
		stored.back() |= bit;
		if (verts)
		{
			const CGeomPolyMapVerts *v = dynamic_cast<const CGeomPolyMapVerts *>(it->second);
			if (v && v->decoded())
				group.Verts = &v->verts();
			else if (group.Problem.empty())
				group.Problem = "has map vertices that are not readable";
		}
		else
		{
			const CGeomPolyMapFaces *f = dynamic_cast<const CGeomPolyMapFaces *>(it->second);
			if (f && f->decoded())
				group.Faces = &f->faces();
			else if (group.Problem.empty())
				group.Problem = "has map faces that are not readable";
		}
	}

	// An index stored more than once: no copy is used
	std::map<sint32, uint> copies;
	for (size_t g = 0; g < out.size(); ++g)
		if (out[g].HasIndex)
			++copies[out[g].Channel];
	for (size_t g = 0; g < out.size(); ++g)
		if (out[g].HasIndex && copies[out[g].Channel] > 1)
			out[g].Problem = NLMISC::toString("is stored %u times", copies[out[g].Channel]);

	// The fit to the poly faces: a map face per poly face, with as many corners, on map vertices of the channel
	const std::vector<CGeomPolyFaceInfo> *faces = polyFaces();
	for (size_t g = 0; g < out.size(); ++g)
	{
		CPolyMapChannelView &group = out[g];
		if (!group.Problem.empty())
			continue;
		if (!group.Verts)
			group.Problem = "is stored without its map vertices";
		else if (!group.Faces)
			group.Problem = "is stored without its map faces";
		else if (!faces)
			group.Problem = "has no poly faces to map";
		else if (group.Faces->size() != faces->size())
			group.Problem = NLMISC::toString("has %u map faces for %u faces", (uint)group.Faces->size(), (uint)faces->size());
		for (size_t i = 0; group.Problem.empty() && i < group.Faces->size(); ++i)
		{
			const std::vector<uint32> &corners = (*group.Faces)[i];
			if (corners.size() != (*faces)[i].Vertices.size())
				group.Problem = NLMISC::toString("has a map face of %u corners for face %u of %u corners", (uint)corners.size(), (uint)i,
				    (uint)(*faces)[i].Vertices.size());
			for (size_t k = 0; group.Problem.empty() && k < corners.size(); ++k)
				if (corners[k] >= group.Verts->size())
					group.Problem = NLMISC::toString("uses map vertex %u of %u on face %u", corners[k], (uint)group.Verts->size(), (uint)i);
		}
	}
}

IStorageObject *CGeomBuffers::createChunkById(uint16 id, bool container)
{
#if PMBS_GEOM_BUFFERS_PARSE
	switch (id)
	{
	// the channel count and index stay raw leaves; a container of one of these ids is kept as a container
	case PMBS_GEOM_BUFFERS_POLY_MAP_VERTEX_CHUNK_ID:
		if (!container)
			return new CGeomPolyMapVerts();
		break;
	case PMBS_GEOM_BUFFERS_POLY_MAP_FACE_CHUNK_ID:
		if (!container)
			return new CGeomPolyMapFaces();
		break;
	//	nlassert(!container);
	//	return new CStorageArray<float>();
	//case PBMS_GEOM_BUFFERS_POLY_A_INDEX_B_CHUNK_ID:
	//	nlassert(!container);
	//	return new CStorageArray<uint32>();
	case PBMS_GEOM_BUFFERS_POLY_A_VERTEX_CHUNK_ID:
		nlassert(!container);
		return new CStorageArraySizePre<CGeomPolyVertexInfo>();
	case PBMS_GEOM_BUFFERS_POLY_A_EDGE_CHUNK_ID:
		nlassert(!container);
		return new CStorageArraySizePre<CGeomPolyEdgeInfo>();
	case PBMS_GEOM_BUFFERS_POLY_A_FACE_CHUNK_ID:
		nlassert(!container);
		return new CStorageArrayDynSize<CGeomPolyFaceInfo>();
	case PMBS_GEOM_BUFFERS_TRI_B_INDEX_CHUNK_ID:
	case PMBS_GEOM_BUFFERS_TRI_C_INDEX_CHUNK_ID:
		nlassert(!container);
		return new CStorageArray<CGeomTriIndex>(); // nb: parse should check if the sizes match with tri_a size (which is the master index buffer)
	case PMBS_GEOM_BUFFERS_TRI_A_INDEX_CHUNK_ID:
		nlassert(!container);
		return new CStorageArraySizePre<CGeomTriIndexInfo>();
	case PMBS_GEOM_BUFFERS_TRI_A_VERTEX_CHUNK_ID:
	case PMBS_GEOM_BUFFERS_TRI_B_VERTEX_CHUNK_ID:
	case PMBS_GEOM_BUFFERS_TRI_C_VERTEX_CHUNK_ID:
	case PMBS_GEOM_BUFFERS_MAP_VERTEX_CHUNK_ID:
		nlassert(!container);
		return new CStorageArraySizePre<NLMISC::CVector>();
	case PMBS_GEOM_BUFFERS_MAP_FACE_CHUNK_ID:
		nlassert(!container);
		return new CStorageArraySizePre<CGeomTriIndex>();
	case PMBS_GEOM_BUFFERS_MAP_CHANNEL_CHUNK_ID:
	case PMBS_GEOM_BUFFERS_MAP_SUPPORT_CHUNK_ID:
		nlassert(!container);
		return new CStorageValue<uint32>();
	}
#endif
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

} /* namespace STORAGE */
} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
