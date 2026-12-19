/**
 * \file animatable.h
 * \brief CAnimatable
 * \date 2012-08-22 08:52GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * CAnimatable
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

#ifndef PIPELINE_ANIMATABLE_H
#define PIPELINE_ANIMATABLE_H
#include <nel/misc/types_nl.h>

// STL includes

// NeL includes

// Project includes
#include "../scene.h"
#include "../scene_class.h"
#include "../super_class_desc.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {
namespace STORAGE {

class CAppData;

}

/**
 * \brief CAnimatable
 * \date 2012-08-22 08:52GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * This scene class owns the AppData chunk
 */
class CAnimatable : public CSceneClass
{
public:
	CAnimatable(CScene *scene);
	virtual ~CAnimatable() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const char *InternalNameUnknown;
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

	// public
	/// The AppData container, CREATED (empty, parsed-state) when the object has none — the
	/// authoring accessor. Readers should use existingAppData() instead: creating an empty
	/// container as a side effect of a read is wasteful, and before the clean() guard below it
	/// aborted any subsequent scene clean/build (the fresh container is indistinguishable from
	/// a double-cleaned one to CAppData::clean's coding-error check).
	STORAGE::CAppData *appData();
	/// The AppData container if the source carried one (or authoring created one), else NULL.
	inline STORAGE::CAppData *existingAppData() const { return m_AppData; }
	/// Read access to the 0x2140 chunk: the modelling program's note-track attachment on the Animatable
	/// (container of 0x0130 note-track count + per note key 0x0100 time / 0x0110 flags /
	/// 0x0120 UTF-16 note string). Kept verbatim for roundtrip; NULL when the source has no
	/// note tracks. Only valid between parse and clean/disown.
	inline IStorageObject *noteTracks() const { return m_Unknown2140; }

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	IStorageObject *m_Unknown2140;
	STORAGE::CAppData *m_AppData;

}; /* class CAnimatable */

typedef CSceneClassDesc<CAnimatable> CAnimatableClassDesc;
extern const CAnimatableClassDesc AnimatableClassDesc;
typedef CSuperClassDesc<CAnimatable> CAnimatableSuperClassDesc;
extern const CAnimatableSuperClassDesc AnimatableSuperClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_ANIMATABLE_H */

/* end of file */
