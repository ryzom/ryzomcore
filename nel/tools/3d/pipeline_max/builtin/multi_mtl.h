/**
 * \file multi_mtl.h
 * \brief CMultiMtl
 * \date 2012-08-22 08:55GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 * CMultiMtl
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

#ifndef PIPELINE_MULTI_MTL_H
#define PIPELINE_MULTI_MTL_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// NeL includes

// Project includes
#include "mtl_base.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

class CParamBlock2;

/**
 * \brief CMultiMtl
 * \date 2012-08-22 08:55GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 *
 * The Multi/Sub-Object material, ClassId {0x200, 0}, superclass 0xc00. It holds N sub-materials:
 * reference 0 is the material's own ParamBlock2, references 1..N are the sub-materials, and the
 * sub-material count rides in chunk 0x4002 (see max_geometry_formats Part I.6). This typed class
 * exposes the sub-material list on top of the CMtlBase name; the raw chunks stay authoritative
 * (byte-exact roundtrip).
 */
class CMultiMtl : public CMtlBase
{
public:
	CMultiMtl(CScene *scene);
	virtual ~CMultiMtl() NL_OVERRIDE;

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

	//! \name Sub-material access (valid between parse and clean/disown)
	//@{
	/// Declared sub-material count (chunk 0x4002); 0 when absent.
	inline uint numSubMaterials() const { return m_NumSubMaterials; }
	/// The material in slot i (0-based; reference i + 1), NULL when the slot is out of range,
	/// empty, or holds an object that is not a material (superclass 0xc00).
	CMtlBase *subMaterial(uint i) const;
	/// The materials of the slots below the count, in slot order, the empty slots left out (what
	/// the exporters build); slots receives the slot of each when not NULL.
	void usedSubMaterials(std::vector<CMtlBase *> &subs, std::vector<uint> *slots) const;
	//@}

	//! \name The slots in the material's own parameter block (its first positional block: 1 =
	//! the on/off switches, a boolean tab; 2 = the slot names, a string tab; 3 = the material ids,
	//! an integer tab; one element per slot). False when the slot's element is not stored.
	//@{
	CParamBlock2 *paramsBlock() const;
	bool slotEnabled(uint slot, bool &on) const;
	/// The name of a slot, as UTF-8 (the file stores it as 8-bit characters, read as Windows-1252)
	bool slotName(uint slot, std::string &utf8) const;
	bool slotMaterialId(uint slot, sint32 &id) const;
	//@}

	//! \name A slot given another material
	//@{
	/// Whether setSubMaterial can give slot \a slot another material: the slot holds a material (reference
	/// slot + 1, changed in place: CReferenceMaker::canReplaceReference), and where the parameter block lists
	/// the materials of the slots again (a material tab of storage indices: an older form, the files the
	/// modelling program of version 9 writes hold -1 there), the element of the slot is the same material,
	/// stored in the form the tab setter writes. False with why otherwise.
	bool canSetSubMaterial(uint slot, std::string &why) const;
	/// Gives slot \a slot another material of the same scene: the reference, and the element of the material
	/// tab where the block stores the material there. False with why, and nothing changed, otherwise.
	bool setSubMaterial(uint slot, CReferenceMaker *material, std::string &why);
	//@}

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	uint m_NumSubMaterials;

}; /* class CMultiMtl */

typedef CSceneClassDesc<CMultiMtl> CMultiMtlClassDesc;
extern const CMultiMtlClassDesc MultiMtlClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_MULTI_MTL_H */

/* end of file */
