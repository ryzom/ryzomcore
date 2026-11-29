/**
 * \file scene_referrers.h
 * \brief Who uses which object of a parsed .max scene: every reference, every element of a
 * reference tab of a ParamBlock2, and every reference stored as an inline storage index.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Built once over a parsed scene container; valid while the scene stays parsed and no reference
 * changes. An editor asks it whether only the expected owners use the objects an edit writes.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_SCENE_REFERRERS_H
#define PIPELINE_MAX_EXPORT_COMMON_SCENE_REFERRERS_H

#include <nel/misc/types_nl.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace PIPELINE {
namespace MAX {
class CSceneClass;
class CSceneClassContainer;
}
}

namespace PMAXREF {

/// One use of an object.
struct SReferrer
{
	PIPELINE::MAX::CSceneClass *Owner;
	/// The reference slot of the owner; tabElementSlot(e) for element e of a reference tab;
	/// inlineSlot(id) for a reference stored as the inline storage index of parameter id.
	sint32 Slot;
};

inline sint32 tabElementSlot(uint element) { return -1 - (sint32)element; }
inline sint32 inlineSlot(uint16 paramId) { return -0x40000000 - (sint32)paramId; }
/// In an allowed list: any slot of the owner
const sint32 AnySlot = -0x7fffffff;

/// An owner and the slot it may use an object through.
typedef std::pair<const PIPELINE::MAX::CSceneClass *, sint32> TAllowedUse;

/// The material editor's sample slots and the scene material library: they show materials and
/// texmaps, which is not another use of them.
bool isMaterialView(const PIPELINE::MAX::CSceneClass *sc);

class CReferrerIndex
{
public:
	explicit CReferrerIndex(PIPELINE::MAX::CSceneClassContainer *container);

	/// Every use of an object (empty for one nothing uses)
	const std::vector<SReferrer> &referrers(const PIPELINE::MAX::CSceneClass *target) const;
	/// The storage index of an object, 0xffffffff for one the container does not hold
	uint32 storageIndex(const PIPELINE::MAX::CSceneClass *sc) const;
	/// The first use of target that is neither a view nor in allowed; NULL when there is none.
	const SReferrer *otherUse(const PIPELINE::MAX::CSceneClass *target, const std::vector<TAllowedUse> &allowed) const;
	/// The first use of target by another owner than owner (any slot), views aside; NULL when none.
	const SReferrer *otherOwner(const PIPELINE::MAX::CSceneClass *target, const PIPELINE::MAX::CSceneClass *owner) const;
	/// Whether an object of a class uses target (a NeL Multi Bitmap holding it as its bitmap...)
	bool usedByClass(const PIPELINE::MAX::CSceneClass *target, uint32 classIdA, uint32 classIdB) const;
	/// A use for messages: the owner's class and name; a ParamBlock2 speaks for the object that holds it.
	std::string describe(const SReferrer &r) const;

private:
	std::map<const PIPELINE::MAX::CSceneClass *, uint32> m_IndexOf;
	std::map<const PIPELINE::MAX::CSceneClass *, std::vector<SReferrer>> m_Referrers;
	std::vector<SReferrer> m_None;
};

} /* namespace PMAXREF */

#endif /* PIPELINE_MAX_EXPORT_COMMON_SCENE_REFERRERS_H */

/* end of file */
