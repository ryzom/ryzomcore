/**
 * \file geom_buffers.h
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

#ifndef PIPELINE_GEOM_BUFFERS_H
#define PIPELINE_GEOM_BUFFERS_H
#include <nel/misc/types_nl.h>

// STL includes

// NeL includes
#include <nel/misc/vector.h>

// Project includes
#include "../../storage_object.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {
namespace STORAGE {

struct CGeomTriIndex
{
	uint32 a;
	uint32 b;
	uint32 c;
	void serial(NLMISC::IStream &stream);
	std::string toString() const;
};

struct CGeomTriIndexInfo
{
	uint32 a;
	uint32 b;
	uint32 c;
	uint32 alwaysOne;
	uint32 smoothingGroups;
	void serial(NLMISC::IStream &stream);
	std::string toString() const;
};

struct CGeomPolyVertexInfo
{
	uint32 i1;
	NLMISC::CVector v;
	void serial(NLMISC::IStream &stream);
	std::string toString() const;
};

struct CGeomPolyEdgeInfo
{
	uint32 i1;
	uint32 a;
	uint32 b;
	void serial(NLMISC::IStream &stream);
	std::string toString() const;
};

struct CGeomPolyFaceInfo
{
	CGeomPolyFaceInfo();
	/// Vertex indices in the vertex buffer
	std::vector<uint32> Vertices;
	// Bitfield (implicitly stored)
	/// Unknown 01 00 01 00
	uint32 I1;
	// Unknown?
	// Unknown?
	/// Material index in multi-submat
	uint16 Material;
	/// Bitfield with smoothing groups
	uint32 SmoothingGroups;
	/// Cuts at local vertex index to local vertex index
	std::vector<std::pair<uint32, uint32> > Triangulation;
	void serial(NLMISC::IStream &stream);
	std::string toString() const;
};

/**
 * \brief A leaf of the map channels of the poly mesh that keeps its bytes as read
 *
 * The bytes are written back as they were read. decoded() says whether they have the form of the
 * chunk; a chunk that does not loads and saves all the same, and the readers say that its channel is
 * not read (CGeomBuffers::polyMapChannels).
 */
class CGeomPolyMapLeaf : public IStorageObject
{
public:
	CGeomPolyMapLeaf();
	virtual ~CGeomPolyMapLeaf() NL_OVERRIDE;

	// inherited
	virtual void serial(NLMISC::IStream &stream) NL_OVERRIDE;

	/// Whether the bytes have the form of the chunk
	bool decoded() const { return m_Decoded; }

public: // should be protected but that doesn't compile, nice c++!
	virtual void setSize(sint32 size) NL_OVERRIDE;
	virtual bool getSize(sint32 &size) const NL_OVERRIDE;

protected:
	/// Reads the values from m_Bytes; false when the bytes do not have the form of the chunk
	virtual bool decode() = 0;

	std::vector<uint8> m_Bytes;

private:
	bool m_Decoded;
};

/**
 * \brief The map vertices of one map channel of the poly mesh (chunk 0x0128)
 *
 * A uint32 count, then that many Point3 (UVW; RGB for channel 0).
 */
class CGeomPolyMapVerts : public CGeomPolyMapLeaf
{
public:
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;

	/// The map vertices; empty when the chunk did not decode
	const std::vector<NLMISC::CVector> &verts() const { return m_Verts; }

protected:
	virtual bool decode() NL_OVERRIDE;

private:
	std::vector<NLMISC::CVector> m_Verts;
};

/**
 * \brief The map faces of one map channel of the poly mesh (chunk 0x012b)
 *
 * One record per poly face of the 0x011a array, in the same order: the uint32 degree of the face, then
 * for each of its corners, in the order of the face's vertices, the uint32 index of its map vertex in the
 * channel's 0x0128 array. The chunk has no count of its own: the records fill it.
 */
class CGeomPolyMapFaces : public CGeomPolyMapLeaf
{
public:
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;

	/// The corners of each face (map vertex indices); empty when the chunk did not decode
	const std::vector<std::vector<uint32> > &faces() const { return m_Faces; }

protected:
	virtual bool decode() NL_OVERRIDE;

private:
	std::vector<std::vector<uint32> > m_Faces;
};

/**
 * \brief CGeomBuffers
 * \date 2012-08-25 07:55GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 * CGeomBuffers
 */
class CGeomBuffers : public CStorageContainer
{
public:
	CGeomBuffers();
	virtual ~CGeomBuffers() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	//! \name Typed geometry access (valid when the typed leaf serializers are enabled — the
	//! PMBS_GEOM_BUFFERS_PARSE default). NULL when the chunk is absent or rode through raw.
	//@{
	/// The tri-mesh vertex array (chunk 0x0914, count-prefixed CVector[]).
	const std::vector<NLMISC::CVector> *triVertices() const;
	/// The tri-mesh face array (chunk 0x0912, count-prefixed CGeomTriIndexInfo[]): a,b,c indices
	/// plus the two per-face dwords. The field names alwaysOne/smoothingGroups are historical
	/// mislabels; the corpus-validated meaning is smGroup at offset 12 and faceFlags (matID in
	/// the high word) at offset 16.
	const std::vector<CGeomTriIndexInfo> *triFaces() const;
	/// The poly-mesh vertex array (chunk 0x0100, count-prefixed CGeomPolyVertexInfo[]): carries
	/// the vertex position plus a per-vertex uint32 the format uses as an internal id. Used by
	/// the EditablePoly path in the shape exporter.
	const std::vector<CGeomPolyVertexInfo> *polyVertices() const;
	/// The poly-mesh face array (chunk 0x011a, CGeomPolyFaceInfo[]) — variable-size records with
	/// vertex list, optional matID / smoothing group / triangulation cuts. Use
	/// CGeomObject::triangulatePolyFace to convert each face to triangles.
	const std::vector<CGeomPolyFaceInfo> *polyFaces() const;
	//@}

	//! \name Typed map channels (tri mesh path)
	//! The map-channel chunk family, repeated per stored channel IN FILE ORDER inside this
	//! container (corpus-established): 0x0959 uint32 channel index (0 = vertex color, 1.. = UVW;
	//! 0..5 observed), 0x2398 uint32 support flag (1 on every corpus instance), 0x2394 count-
	//! prefixed CVector map vertices, 0x2396 count-prefixed CGeomTriIndex map-face corner
	//! triples (parallel to the 0x0912 mesh faces; count equality holds corpus-wide). The
	//! family occurs on EditableMesh objects only; the EditablePoly channels are another id set
	//! (polyMapChannels below). One version 3 witness carries a group with no leading
	//! 0x0959 (Channel stays -1); consumers drop it, matching the historical raw read.
	//@{
	struct CMapChannelView
	{
		CMapChannelView() : Channel(-1), SupportFlag(0), HasSupportFlag(false), Verts(nullptr)
		    , Faces(nullptr) { }
		/// 0x0959 value; -1 when the group lacks the announce leaf (one version 3 corpus witness).
		sint32 Channel;
		/// 0x2398 value (1 corpus-wide), valid when HasSupportFlag.
		uint32 SupportFlag;
		bool HasSupportFlag;
		/// 0x2394 map vertices (UVW as CVector; RGB for channel 0). NULL when the group lacks it.
		const std::vector<NLMISC::CVector> *Verts;
		/// 0x2396 per-face map corner indices into Verts. NULL when the group lacks it.
		const std::vector<CGeomTriIndex> *Faces;
	};
	/// Collect the stored map-channel groups in file order. Valid when the typed leaf
	/// serializers are enabled (the PMBS_GEOM_BUFFERS_PARSE default); raw-form chunks (a scene
	/// that rode through untyped) are not decoded here.
	void mapChannels(std::vector<CMapChannelView> &out) const;
	//@}

	//! \name Typed map channels (poly mesh path)
	//! The map channels of the poly mesh, after its vertices, edges and faces (0x0100, 0x010a,
	//! 0x011a): 0x0120 uint32 the number of map channels the mesh has, then per stored channel IN
	//! FILE ORDER 0x0124 uint32 its index (0 = vertex color, 1.. = UVW), 0x0128 the map vertices
	//! (CGeomPolyMapVerts) and 0x012b the map faces (CGeomPolyMapFaces, parallel to the 0x011a
	//! faces). A channel the mesh does not use is not stored (0x0120 can count more channels than
	//! follow). Corpus-established on the EditablePoly objects of the graphics folder and of a later
	//! revision of fy_hof_underwear.max; the ids occur on no other object. Every one of these chunks
	//! is kept as read (0x0120 and 0x0124 as raw leaves), so a chunk of another form loads and saves.
	//@{
	struct CPolyMapChannelView
	{
		CPolyMapChannelView()
		    : Channel(-1)
		    , HasIndex(false)
		    , Verts(nullptr)
		    , Faces(nullptr)
		{
		}
		/// 0x0124 value as a signed index (a negative one is a hidden channel); valid when HasIndex.
		sint32 Channel;
		/// The group starts with a readable 0x0124.
		bool HasIndex;
		/// 0x0128 map vertices. NULL when the group lacks them or they are not readable.
		const std::vector<NLMISC::CVector> *Verts;
		/// 0x012b map faces, a list of corners per poly face. NULL when the group lacks them or they
		/// are not readable.
		const std::vector<std::vector<uint32> > *Faces;
		/// Empty when the channel fits the poly faces: an index stored once, map vertices, and a map
		/// face per poly face with as many corners, on map vertices the channel has. Otherwise what
		/// is wrong with it, in words ("has map faces that are not readable"); the channel is not to
		/// be used then. Every copy of an index stored more than once has a problem.
		std::string Problem;
	};
	/// Collect the stored map channels of the poly mesh in file order, each checked against the
	/// poly faces.
	void polyMapChannels(std::vector<CPolyMapChannelView> &out) const;
	//@}

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

}; /* class CGeomBuffers */

} /* namespace STORAGE */
} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_GEOM_BUFFERS_H */

/* end of file */
