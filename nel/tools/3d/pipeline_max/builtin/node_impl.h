/**
 * \file node_impl.h
 * \brief CNodeImpl
 * \date 2012-08-22 20:01GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 5.5
 * CNodeImpl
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

#ifndef PIPELINE_NODE_IMPL_H
#define PIPELINE_NODE_IMPL_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>

// NeL includes

// Project includes
#include "i_node.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

/**
 * \brief CNodeImpl
 * \date 2012-08-22 20:01GMT
 * \author Jan Boon (Kaetemi)
 * CNodeImpl
 */
class CNodeImpl : public INode
{
public:
	CNodeImpl(CScene *scene);
	virtual ~CNodeImpl() NL_OVERRIDE;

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

	/// The reference slot of the material of a node
	static const uint MaterialReference = 3;

	// node interface
	virtual INode *parent() NL_OVERRIDE;
	virtual void setParent(INode *node) NL_OVERRIDE;
	// virtual void addChild(INode *node);
	// virtual void removeChild(INode *node); // does not delete
	virtual const ucstring &userName() const NL_OVERRIDE;

	//! \name The name of the node (chunk 0x0962: its UTF-16 code units without a terminator, at any length; the node
	//! reads it at parse and writes it at build). The other objects of a file hold a node by reference: a new name
	//! changes that chunk alone.
	//@{
	/// Whether the name chunk of the node can be written: the node was read, and the Scene version is one the edits were
	/// checked on. False with why otherwise.
	bool userNameWritable(std::string &why) const;
	/// Whether the stored name is text: valid UTF-16 without a NUL, the form setUserName writes, so that the text of
	/// the name given to setUserName gives its bytes back. False with why for a name with a NUL or an unpaired surrogate:
	/// such a name comes back from no text, and who gives the node another name keeps userName() to put it back with
	/// setUserNameUnits.
	bool userNameIsText(std::string &why) const;
	/// Whether setUserName takes the name: userNameWritable, and the name is valid UTF-8, not empty and without a NUL
	/// character. False with why otherwise.
	bool canSetUserName(const std::string &utf8, std::string &why) const;
	/// Gives the node a name: the UTF-16 code units of the text, every character kept as it is given (one outside the
	/// basic plane as its two units), which build writes into the name chunk. Nothing else of the node changes. Refused
	/// (why set) as canSetUserName refuses.
	bool setUserName(const std::string &utf8, std::string &why);
	/// Puts a name back by the code units userName() gave, as they are, whatever they are (the name of a file that is no
	/// text among them): the name chunk has the bytes it was read with again. Refused (why set) as userNameWritable
	/// refuses, and for no code unit at all.
	bool setUserNameUnits(const ucstring &units, std::string &why);
	//@}

	// read access
	inline uint32 nodeVersion() const { return m_NodeVersion; }

	//! \name Typed overlay over the node's optional state chunks (valid between parse and
	//! clean/disown). These decode from the orphaned chunks WITHOUT claiming them (the raw
	//! chunks stay authoritative and re-emit verbatim in position), the CParamBlock/CParamBlock2
	//! discipline — CNodeImpl's own claimed trio (version/parent/name) is rebuilt from typed
	//! state on build, but the optional chunks sit among other orphans (AppData, material refs)
	//! whose relative order a claim-and-re-put would disturb.
	//@{
	/// The category of the node's object (chunk 0x0963, first dword; observed 8 bytes = 2 equal
	/// dwords): a value, not a set of flags, the superclass of the object as the scene shows it. In
	/// the test scene of the material editor work (max_probes/H_test_scene, 261 nodes) it is 0x10 on
	/// every geometry node, 0x20 on the cameras, 0x30 on the lights, 0x40 on the shapes and 0x50 on
	/// the helpers, whatever their hidden state; a node that shows an object of another file (an
	/// XRef object, superclass 0x60) has 0x60. Over the 8636 files of the graphics folder: 0x10 on
	/// 390351 nodes, 0x20 on 263, 0x30 on 14598, 0x40 on 5879, 0x50 on 87626, 0x60 on 13851, 0x830
	/// on 4. False when the chunk is absent.
	bool objectCategory(uint32 &category) const;
	/// Whether the node itself is hidden: bit 0x00100000 of the flags the parent chunk stores
	/// (parentFlags). The modelling program reports a node as hidden exactly when it is set: in
	/// the test scene a node hidden by the program's hide and its twin that differs in nothing
	/// else differ in that bit alone, and it agrees with the program's own report on every node of
	/// that scene but the one on a hidden layer (260 of 261), and on the 90 nodes of three files of
	/// the graphics folder the probes listed (tr_mo_mektoub_engarde_demitour_droite.max, chutea.max,
	/// fy_s1_baobab_a.max, the last also as the program itself saved it again). A node on a hidden
	/// layer stores nothing of it: the layer does (not read by this library).
	bool isHidden() const;
	/// Whether the node is frozen: bit 0x00200000 of the flags the parent chunk stores (parentFlags), set on the nodes
	/// of the test scene the program froze. A frozen node also stores an empty chunk 0x0976, which the zone and
	/// instance group exports read before: over the 512627 nodes of the 8634 files of the graphics folder the bit and
	/// the chunk agree on every node (26345 frozen).
	bool isFrozen() const;
	/// The flags the parent chunk stores beside the parent (bit 0x00100000: hidden, isHidden;
	/// bit 0x00200000: frozen, isFrozen; the other bits not established).
	inline uint32 parentFlags() const { return m_ParentFlags; }
	/// Rendering-control flags (chunk 0x099c, first dword; e.g. bit 0x200 = cast shadows).
	bool renderFlags(uint32 &flags) const;
	/// Whether the node is renderable (the Renderable property), from the bits 0x8000 and 0x4000 of the rendering-control
	/// flags. Both are set on each of the 19 nodes the modelling program was asked of and called renderable, and both are
	/// clear on each of the 5 it called not renderable (seven files of the graphics folder). Which of the two is the property
	/// is not established: false, with renderable untouched, when one of them alone is set (0x4000 on 67068 of the 512627
	/// nodes of the graphics folder, 0x8000 on 15), and when the flags are absent.
	bool isRenderable(bool &renderable) const;
	/// Object-offset PRS (chunks 0x096a pos CVector / 0x096b rot Quat x,y,z,w as stored /
	/// 0x096c ScaleValue: CVector scale + Quat axis system) — the GetObjOffset{Pos,Rot,Scale}
	/// the reference exporter composes into objectTM = offsetTM * nodeTM. Each returns false
	/// when its chunk is absent (identity applies).
	bool objectOffsetPos(float pos[3]) const;
	bool objectOffsetRot(float rot[4]) const;
	bool objectOffsetScale(float s[3], float q[4]) const;
	/// The CVector head of 0x096c alone (biped bone dimensions ride this chunk on biped rigs;
	/// requires only the first 12 bytes where the full ScaleValue read requires 28).
	bool objectOffsetScaleVec(float s[3]) const;
	//@}

	//! \name The material of the node: reference 3 (valid between parse and disown). Corpus census of
	//! the graphics repository: every node stores its references in the sparse 0x2035 form (slot 0 the
	//! transform controller, 1 the object, 3 the material when it has one, 6 the layer), a node without a
	//! material has no pair for slot 3; the shape exporter reads the material from this reference.
	//@{
	/// The material (a material object, superclass 0xc00, or a Multi/Sub-Object), NULL when the node
	/// has none
	CReferenceMaker *material() const;
	/// Whether setMaterial can give the node this material (NULL: take its material away), with the
	/// reason when not: the node stores a reference chunk with a place for slot 3 (the sparse form, or
	/// a flat array that has the slot), it does not show an XRef object, neither its material nor the new
	/// one is an XRef material (those come from another file), slot 3 holds nothing or a material, and the
	/// material is a material object of the same scene
	bool canSetMaterial(const CReferenceMaker *material, std::string &why) const;
	/// The object of the node (reference 1), through the modifier wrappers, is an XRef object
	bool showsXRefObject() const;
	/// The object is of the XRef material class
	static bool isXRefMaterial(const CSceneClass *material);
	/// Sets reference 3 (NULL takes it away). Only the reference chunk changes, rebuilt in the form it
	/// was read (the sparse form gains or loses the pair of slot 3, a flat array keeps its length)
	bool setMaterial(CReferenceMaker *material, std::string &why);
	//@}

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	void decodeStateChunks();

	uint32 m_NodeVersion;
	NLMISC::CRefPtr<INode> m_Parent;
	uint32 m_ParentFlags;
	ucstring m_UserName;

	// typed overlay over the optional node state chunks (presence + first-match values)
	bool m_HasNodeFlags;
	uint32 m_NodeFlags;
	bool m_HasRenderFlags;
	uint32 m_RenderFlags;
	bool m_HasObjOffsetPos;
	float m_ObjOffsetPos[3];
	bool m_HasObjOffsetRot;
	float m_ObjOffsetRot[4];
	bool m_HasObjOffsetScaleVec; // 0x096c first 12 bytes
	bool m_HasObjOffsetScale;    // 0x096c full 28 bytes
	float m_ObjOffsetScaleS[3];
	float m_ObjOffsetScaleQ[4];

}; /* class CNodeImpl */

typedef CSceneClassDesc<CNodeImpl> CNodeImplClassDesc;
extern const CNodeImplClassDesc NodeImplClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_NODE_IMPL_H */

/* end of file */
