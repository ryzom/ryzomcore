/**
 * \file mtl_base.h
 * \brief CMtlBase
 * \date 2012-08-22 08:53GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 * \author Claude Opus 5.5
 * CMtlBase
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

#ifndef PIPELINE_MTL_BASE_H
#define PIPELINE_MTL_BASE_H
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

/**
 * \brief CMtlBase
 * \date 2012-08-22 08:53GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 *
 * The shared base of every material and texmap scene class (MtlBase). Its only universally
 * present payload is the material-base container: chunk 0x4000 wraps the base state, whose
 * 0x4001 child is the material/texmap NAME (UTF-16, sized by the chunk). Older files store the
 * 0x4001 name chunk bare on the object instead of nested in 0x4000. Everything else that
 * distinguishes a concrete material — the shader/maps/extended blocks of a Standard material,
 * the crop/bitmap of a BitmapTex, the NeL-material script flags — lives in ParamBlock2 objects
 * reached through the reference wiring (see CParamBlock2, max_geometry_formats Part I).
 *
 * This class keeps the raw chunks authoritative (parse decodes the name over the orphaned
 * chunks WITHOUT moving them, build re-emits verbatim; byte-exact roundtrip, the overlay-codec
 * discipline). It gives a consumer (the exporter, a live material editor) a typed handle on
 * every material/texmap with its name, on top of the reference walk (sub-materials, textures)
 * and the typed CParamBlock2 parameters.
 */
class CMtlBase : public CReferenceTarget
{
public:
	CMtlBase(CScene *scene);
	virtual ~CMtlBase() NL_OVERRIDE;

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

	/// True when a name chunk (0x4001, bare or under 0x4000) was found.
	inline bool hasName() const { return m_NameChunk != nullptr; }
	/// True when the name chunk is a bare 0x4001 on the object, false when it is the child of
	/// the 0x4000 material-base container (or absent).
	inline bool nameIsBare() const { return m_NameIsBare; }
	/// The material/texmap name (UTF-8), empty when absent. Valid between parse and clean/disown.
	std::string name() const;
	/// Rewrite the name chunk in place: the UTF-16 code units of \a utf8, no terminator, in the
	/// chunk where the name was found (bare or inside 0x4000). Every other chunk is untouched.
	/// Refused (err set) when nameWritable refuses, or when \a utf8 is not valid UTF-8 or holds a NUL
	/// character.
	bool setName(const std::string &utf8, std::string &err);
	/// Whether setName can write the name: the scene's version is one the edits were checked on, the
	/// object has a name chunk, and the stored name is in the form setName writes (whole UTF-16 code
	/// units, no NUL, valid UTF-16); why otherwise
	bool nameWritable(std::string &why) const;
	/// The name chunk's bytes as stored (UTF-16 code units, no terminator), NULL when absent
	const std::vector<uint8> *nameBytes() const;
	/// Put back name bytes read from the same file (nameBytes), whatever they hold. Refused (err
	/// set) when the object has no name chunk.
	bool setNameRaw(const std::vector<uint8> &bytes, std::string &err);

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	void decodeName();

	/// The raw UTF-16 name chunk (0x4001), not owned (stays in the orphan list / 0x4000 base).
	CStorageRaw *m_NameChunk;
	bool m_NameIsBare;

}; /* class CMtlBase */

typedef CSceneClassDesc<CMtlBase> CMtlBaseClassDesc;
extern const CMtlBaseClassDesc MtlBaseClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_MTL_BASE_H */

/* end of file */
