/**
 * \file std_uv_gen.h
 * \brief CStdUVGen
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The texture placement of a bitmap texmap ("Placement", class (0x100, 0) under the UV generator
 * superclass 0xc20).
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

#ifndef PIPELINE_STD_UV_GEN_H
#define PIPELINE_STD_UV_GEN_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// NeL includes

// Project includes
#include "reference_target.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

class CParamBlock;

/**
 * \brief CStdUVGen
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Storage (corpus census of the graphics repository, 165 236 placements, every one with this
 * layout):
 * - orphan 0x9002, 4 bytes: flags; bit 0 = U wrap, bit 1 = V wrap; the other bits are kept as
 *   they are (0x50000000 and 0x10000000 are set on most);
 * - orphan 0x900b, 4 bytes: the map channel (1 on nearly all, up to 4 in the corpus; the
 *   modelling program offers 0 to 99);
 * - reference 0: an old-style ParamBlock (CParamBlock) with 13 entries, of which 0 U offset, 1 V
 *   offset, 2 U tiling, 3 V tiling, 4 U angle, 5 V angle and 6 W angle are the coordinates
 *   (angles in radians). An animated coordinate is a controller of the block (Linear or Bezier
 *   Float in the corpus, see CParamBlock::controllerForParam).
 *
 * The raw chunks stay authoritative (overlay): parse locates the two chunks without claiming
 * them, the edits rewrite their 4 bytes in place, build re-emits them verbatim. The coordinates
 * are read and written through the ParamBlock's typed model.
 */
class CStdUVGen : public CReferenceTarget
{
public:
	enum TCoord
	{
		UOffset = 0,
		VOffset = 1,
		UTiling = 2,
		VTiling = 3,
		UAngle = 4,
		VAngle = 5,
		WAngle = 6,
		NumCoords = 7
	};

	CStdUVGen(CScene *scene);
	virtual ~CStdUVGen() NL_OVERRIDE;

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

	/// The parameter block of the coordinates (reference 0), NULL when it is not an old-style
	/// ParamBlock
	CParamBlock *paramBlock() const;
	/// Both chunks and the parameter block are stored (the layout every edit needs)
	bool valid() const;

	//! \name Flags and map channel
	//@{
	bool flags(uint32 &out) const;
	bool wrapU() const;
	bool wrapV() const;
	bool canSetWrap(std::string &why) const;
	bool setWrap(bool u, bool v, std::string &err);
	bool mapChannel(sint32 &out) const;
	/// Whether the channel chunk is stored and takes channel (0 to 99)
	bool canSetMapChannel(sint32 channel, std::string &why) const;
	bool setMapChannel(sint32 channel, std::string &err);
	//@}

	//! \name Coordinates
	//@{
	bool isAnimated(TCoord c) const;
	/// The controller of an animated coordinate, NULL for a constant one
	CReferenceMaker *controller(TCoord c) const;
	/// A constant coordinate; false for an animated or absent one
	bool value(TCoord c, float &out) const;
	/// Whether setValue takes a value for the coordinate (stored as a constant float)
	bool canSetValue(TCoord c, std::string &why) const;
	bool setValue(TCoord c, float v, std::string &err);
	/// The coordinates the texture matrix animation uses, in its order: U offset, V offset, U
	/// tiling, V tiling, W angle (i = 0..4).
	static TCoord animatableCoord(uint i);
	/// Whether the keys of an animated coordinate can be replaced: a Linear Float controller with
	/// keys drives it, the new keys (at least one) are in strictly increasing time, and the range
	/// is given as it will be written (the span of the keys, or none when the controller stores
	/// none).
	bool canSetKeys(TCoord c, const std::vector<sint32> &times, bool hasRange, sint32 rangeBegin, sint32 rangeEnd, std::string &why) const;
	bool setKeys(TCoord c, const std::vector<sint32> &times, const std::vector<float> &values, std::string &err);
	//@}

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	// Views into the orphan list (not owned); NULL when not stored as a 4-byte leaf
	CStorageRaw *m_Flags;
	CStorageRaw *m_Channel;

}; /* class CStdUVGen */

typedef CSceneClassDesc<CStdUVGen> CStdUVGenClassDesc;
extern const CStdUVGenClassDesc StdUVGenClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_STD_UV_GEN_H */

/* end of file */
