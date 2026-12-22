/**
 * \file editable_mesh.h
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

#ifndef PIPELINE_EDITABLE_MESH_H
#define PIPELINE_EDITABLE_MESH_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// NeL includes
#include <nel/misc/vector.h>

// Project includes
#include "../builtin/tri_object.h"

namespace PIPELINE {
namespace MAX {
namespace UPDATE1 {

/**
 * \brief CEditableMesh
 * \date 2012-08-26 12:11GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 * CEditableMesh
 */
class CEditableMesh : public PIPELINE::MAX::BUILTIN::CTriObject
{
public:
	CEditableMesh(CScene *scene);
	virtual ~CEditableMesh() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	// inherited
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;
	virtual void init() NL_OVERRIDE;
	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;
	virtual void toStringLocal(std::ostream &ostream, const std::string &pad = "", uint filter = 0) const NL_OVERRIDE;

	/// Soft selection on (chunk 0x4020 non-zero): the modifiers above act on weights that fall off around the
	/// selected sub-objects, not on the selection alone. The falloff, pinch and bubble follow in 0x4024..0x4026.
	bool softSelection() const;

	//! \name The mesh, and a new object that holds one
	//! A new object is stored as the modelling program of version 9 stores a mesh made in it: the chunks below in their
	//! order, with the values of the Editable Meshes without map channels of the test scene, which were made there
	//! (buildContent gives the bytes of those objects back from their mesh). Over 11211 Editable Meshes of 1500 files of the
	//! graphics folder the chunks and their order are the same but for the chunks of animated vertices (0x3002 to 0x3004,
	//! with the sparse reference chunk 0x2035) and of application data. Reference 0 is a Master Point Controller of the
	//! object's own on every one of them, stored just before it: an object without any content where no vertex is animated.
	//@{
	/// A triangle
	struct SFace
	{
		/// The vertices, counted from 0
		uint32 V[3];
		/// The smoothing groups: bit n is the group the modelling program shows as n + 1
		uint32 SmoothingGroups;
		/// The material id as the file stores it: the modelling program shows one more
		uint16 MaterialId;
		/// The visible edges: bit 0 the edge from V[0] to V[1], bit 1 from V[1] to V[2], bit 2 from V[2] to V[0]
		uint8 VisibleEdges;
		SFace();
	};
	struct SMesh
	{
		std::vector<NLMISC::CVector> Verts;
		std::vector<SFace> Faces;
	};
	/// The controller of the vertices of every Editable Mesh
	static const NLMISC::CClassId MasterPointControllerClassId;
	static const TSClassId MasterPointControllerSuperClassId;
	/// Whether the mesh is one an object can hold: it has vertices and faces, every coordinate is a finite number, every
	/// face has three different vertices the mesh has and no other edge bits than the three. False with why, which names
	/// the vertex or the face.
	static bool checkMesh(const SMesh &mesh, std::string &why);
	/// The content of an object that holds the mesh, for CSceneClassContainer::appendObject: the mesh without map
	/// channels, selection or animated vertices. \a masterPointController is the storage index of its controller,
	/// \a wideHeaders whether the chunks of the file have 64-bit headers. False with why for a mesh checkMesh refuses and
	/// for a file of another scene version than 0x200e, whose Editable Meshes were not compared with what is written here.
	static bool buildContent(uint16 sceneVersion, bool wideHeaders, sint32 masterPointController, const SMesh &mesh, std::vector<uint8> &content,
	    std::string &why);
	/// The mesh the object holds: its vertices and its faces, without the map channels (mapChannels of its geometry
	/// buffers has them), the selection and the hidden state of a face. False with why when it stores none.
	bool mesh(SMesh &out, std::string &why) const;
	//@}

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	TStorageObjectContainer m_EditableMeshUnknown;

}; /* class CEditableMesh */

typedef CSceneClassDesc<CEditableMesh> CEditableMeshClassDesc;
extern const CEditableMeshClassDesc EditableMeshClassDesc;

} /* namespace UPDATE1 */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_EDITABLE_MESH_H */

/* end of file */
