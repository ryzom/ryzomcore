/**
 * \file texmap_container.h
 * \brief CTexmapContainer
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The Texmaps object of a Standard material: its map references.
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

#ifndef PIPELINE_TEXMAP_CONTAINER_H
#define PIPELINE_TEXMAP_CONTAINER_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>

// NeL includes

// Project includes
#include "reference_target.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

/**
 * \brief CTexmapContainer
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The Texmaps object (class (0x1200, 0), superclass 0x1080), reference 1 of a Standard material.
 * Map slot i is reference 2i + 1, and reference 2i is the controller of its amount. Orphan 0x5003
 * is a 4-byte mask with bit i set when map slot i is on: the enable of the slot, which the maps
 * block of the material holds, a second time. Corpus census, every map slot of every Standard
 * material of the graphics repository (8 636 files, 8 586 120 slots): the bit is the enable in all
 * but 6 slots (no map, on, bit clear). It is no mask of the slots that hold a map: 867 slots hold
 * a map, are off and have the bit clear, 803 hold none, are on and have the bit set. How the
 * modelling program reads the bit is not known. The 0x5100 + i chunks (the amounts) are not
 * read. Raw chunks stay authoritative (overlay).
 */
class CTexmapContainer : public CReferenceTarget
{
public:
	CTexmapContainer(CScene *scene);
	virtual ~CTexmapContainer() NL_OVERRIDE;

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

	/// The map of slot i, NULL when empty
	CReferenceMaker *map(uint i) const;
	/// The amount controller of slot i, NULL when none
	CReferenceMaker *amountController(uint i) const;
	/// Whether the reference array reaches map slot i (setMap does not grow it)
	bool hasMapSlot(uint i) const;
	/// The mask; false when it is not stored as 4 bytes
	bool mask(uint32 &out) const;

	/// Point slot i at an existing object of the scene, or clear it (NULL); a map is only set in a
	/// slot that has its amount controller (adding one is a structural edit)
	bool setMap(uint i, CReferenceMaker *texmap, std::string &err);
	bool setMaskBit(uint i, bool set, std::string &err);

private:
	CStorageRaw *m_Mask;

}; /* class CTexmapContainer */

typedef CSceneClassDesc<CTexmapContainer> CTexmapContainerClassDesc;
extern const CTexmapContainerClassDesc TexmapContainerClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_TEXMAP_CONTAINER_H */

/* end of file */
