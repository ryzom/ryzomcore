/**
 * \file nel_multi_bitmap.h
 * \brief CNelMultiBitmap
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The texmap of the NeL Multi Bitmap script.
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

#ifndef PIPELINE_NEL_MULTI_BITMAP_H
#define PIPELINE_NEL_MULTI_BITMAP_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <utility>
#include <vector>

// NeL includes

// Project includes
#include "texmap.h"
#include "scripted_plugin.h"

namespace PIPELINE {
namespace MAX {
class CConfig;
namespace BUILTIN {

class CParamBlock2;
class CBitmapTex;

/**
 * \brief CNelMultiBitmap
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The NeL Multi Bitmap (class (0x5a8003f9, 0x043e0955), texmap superclass 0xc10, a scripted
 * texmap that extends the bitmap texmap). Storage (corpus census: 59 759 in 4477 files):
 * - reference 0 = the bitmap texmap it extends (its own path is the preview the modelling
 *   program shows); the bitmap is its first reference that is a bitmap texmap;
 * - one parameter block with the eight file names bitmap1FileName..bitmap8FileName, ids 0..7,
 *   STRING records: the first positional block whose parameter 0 is a string (the block a reader
 *   by position finds), which the stored definition must also give for a write;
 * - the names are 8-bit text of a code page the file does not record, which is taken to be
 *   Windows-1252 (stored_text.h): read as such, and written as such with the replacement
 *   character for what it cannot hold.
 */
class CNelMultiBitmap : public CTexmap
{
public:
	enum
	{
		NumFileNames = 8
	};

	CNelMultiBitmap(CScene *scene);
	virtual ~CNelMultiBitmap() NL_OVERRIDE;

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

	/// The definition of the NeL Multi Bitmap script the file was saved with
	static bool definition(const CConfig &config, SScriptClassDef &out, std::string &err);

	//! \name Read (valid between parse and clean/disown)
	//@{
	/// The bitmap it extends: its first reference that is a bitmap texmap, NULL when none
	CBitmapTex *bitmap() const;
	/// The block of the file names (see the class comment), NULL when none
	CParamBlock2 *fileNamesBlock() const;
	/// File name k (0..7) as UTF-8 (the stored 8-bit characters read as Windows-1252); false when
	/// it is not a constant string
	bool fileName(uint k, std::string &utf8) const;
	/// Every object an edit of the texmap's values writes, each with the one object that holds
	/// it: the bitmap (held by this texmap) and what its edits write, the block of the file names
	void editedObjects(std::vector<std::pair<CSceneClass *, CSceneClass *> > &objectAndOwner) const;
	//@}

	//! \name Write
	//@{
	/// Whether file name k takes utf8: bitmap<k + 1>FileName through the stored definition must be
	/// parameter k of fileNamesBlock, stored as a constant string, and utf8 without a NUL
	bool canSetFileName(const SScriptClassDef &def, uint k, const std::string &utf8, std::string &why) const;
	/// Writes file name k in the form the file stores it; \a replaced, when given, receives the
	/// number of characters Windows-1252 cannot hold, which were written as the replacement
	/// character (fileName gives the name as stored)
	bool setFileName(const SScriptClassDef &def, uint k, const std::string &utf8, std::string &err, uint *replaced = NULL);
	//@}

private:
	bool fileNameRecord(const SScriptClassDef &def, uint k, CParamBlock2 *&pb2, uint16 &id, std::string &why) const;

}; /* class CNelMultiBitmap */

typedef CSceneClassDesc<CNelMultiBitmap> CNelMultiBitmapClassDesc;
extern const CNelMultiBitmapClassDesc NelMultiBitmapClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_NEL_MULTI_BITMAP_H */

/* end of file */
