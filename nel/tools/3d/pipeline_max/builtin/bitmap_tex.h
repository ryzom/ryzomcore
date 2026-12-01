/**
 * \file bitmap_tex.h
 * \brief CBitmapTex
 * \date 2012-08-22 08:56GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * CBitmapTex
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

#ifndef PIPELINE_BITMAP_TEX_H
#define PIPELINE_BITMAP_TEX_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <utility>
#include <vector>

// NeL includes

// Project includes
#include "texmap.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

class CParamBlock2;
class CStdUVGen;

/**
 * \brief CBitmapTex
 * \date 2012-08-22 08:56GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The bitmap texmap ("Bitmap", class (0x240, 0), texmap superclass 0xc10). Storage (corpus
 * census of the graphics repository, 170 335 bitmaps):
 * - references: 0 = the placement (CStdUVGen), 1 = the parameter block bmtex_params (block id
 *   0), 2 = the texture output, 3 = a time parameter block. The parameter block is the first
 *   positional ParamBlock2 of the bitmap (what a reader by position finds) and the placement its
 *   first reference of the UV generator superclass;
 * - bmtex_params: 0..3 the crop U, V, width and height (floats), 6 the crop apply flag (a
 *   boolean or an integer), 13 the bitmap (a PBBitmap: the 0x0003 container that follows the
 *   record, see CParamBlock2::bitmapContainer), 16 the legacy file name (8-bit text);
 * - the PBBitmap container: 0x1201 bitmap info (70 bytes, first, holds no file name), 0x1230 the
 *   path (UTF-16, no terminator), 0x1240 the device name, rarely 0x1220. In files of the 2010
 *   format the container holds an asset reference (0x1260) instead of the path, which lives in
 *   a separate asset stream that is not decoded: such a path is not readable here and not
 *   writable.
 * - the legacy file name follows the path when it holds the same path (case-insensitively): it
 *   is 8-bit text of a code page the file does not record, which is taken to be Windows-1252
 *   (stored_text.h), so a character of the path that code page cannot hold is the replacement
 *   character there. The path itself is UTF-16 and holds every character.
 *
 * Raw chunks stay authoritative (overlay, as CMtlBase): nothing is claimed; the edits rewrite the
 * path chunk and the parameter records in place.
 */
class CBitmapTex : public CTexmap
{
public:
	enum TCrop
	{
		CropU = 0,
		CropV = 1,
		CropW = 2,
		CropH = 3
	};
	enum TPathLayout
	{
		/// The path is stored inline in the PBBitmap container, with the known layout:
		/// readable and writable
		PathInline,
		/// The container holds an asset reference: the path is in an asset stream that is not
		/// decoded, not readable or writable here
		PathAsset,
		/// The bitmap stores no path (no container, or no path child): adding one is a
		/// structural edit
		PathNone,
		/// Anything else: the path may be readable (a path child is there), it is not written
		PathUnknown
	};

	CBitmapTex(CScene *scene);
	virtual ~CBitmapTex() NL_OVERRIDE;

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

	//! \name Objects (valid between parse and clean/disown)
	//@{
	/// bmtex_params: the first positional ParamBlock2 of the bitmap, NULL when none
	CParamBlock2 *paramsBlock() const;
	/// The placement: the first reference of the UV generator superclass, NULL when it is none
	/// or not a typed placement
	CStdUVGen *placement() const;
	/// The texture output: the first reference of the texture output superclass, NULL when none
	CReferenceMaker *output() const;
	/// Every object an edit of the bitmap's values writes, each with the one object that holds it:
	/// the parameter block (held by the bitmap), the placement (held by the bitmap), the
	/// placement's parameter block (held by the placement) and its controllers (held by that
	/// block).
	void editedObjects(std::vector<std::pair<CSceneClass *, CSceneClass *> > &objectAndOwner) const;
	//@}

	//! \name Crop
	//@{
	/// A crop value as stored (a constant, read as a float whatever its type); false when absent
	bool cropValue(TCrop c, float &out) const;
	/// The apply flag as stored (a constant boolean or integer, non-zero is on); false when absent
	bool cropApply(bool &out) const;
	bool canSetCropValue(TCrop c, std::string &why) const;
	bool setCropValue(TCrop c, float value, std::string &err);
	bool canSetCropApply(std::string &why) const;
	bool setCropApply(bool apply, std::string &err);
	//@}

	//! \name Path
	//@{
	/// The layout of the path; why explains anything but PathInline
	TPathLayout pathLayout(std::string &why) const;
	/// The path (UTF-8, trailing NUL code units left out) where it is stored inline (also in an
	/// unknown layout that holds a path child); false with err set otherwise
	bool path(std::string &utf8, std::string &err) const;
	/// The stored path bytes (UTF-16), for undo; NULL when there is no path child
	const std::vector<uint8> *pathBytes() const;
	/// Whether setPath takes the path: the PathInline layout, valid UTF-8 without NUL, and a legacy
	/// file name that follows must be writable
	bool canSetPath(const std::string &utf8, std::string &why) const;
	/// Rewrite the path; the legacy file name follows when it held the same path. The path holds every character
	/// (UTF-16); the legacy file name is 8-bit text (stored_text.h), and \a replaced, when given, receives the number
	/// of characters of the path it cannot hold, which were stored there as the replacement character
	bool setPath(const std::string &utf8, std::string &err, uint *replaced = NULL);
	/// The legacy file name as stored (8-bit bytes); false when it is not a constant string
	bool legacyFileName(std::string &bytes) const;
	//@}

private:
	CStorageContainer *bitmapContainer() const;
	CStorageRaw *pathChunk() const;

}; /* class CBitmapTex */

typedef CSceneClassDesc<CBitmapTex> CBitmapTexClassDesc;
extern const CBitmapTexClassDesc BitmapTexClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_BITMAP_TEX_H */

/* end of file */
