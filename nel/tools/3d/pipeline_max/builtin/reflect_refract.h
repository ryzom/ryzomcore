/**
 * \file reflect_refract.h
 * \brief CReflectRefract
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The Reflect/Refract texmap.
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

#ifndef PIPELINE_REFLECT_REFRACT_H
#define PIPELINE_REFLECT_REFRACT_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// NeL includes

// Project includes
#include "texmap.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

class CParamBlock2;

/**
 * \brief CReflectRefract
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The Reflect/Refract texmap (class (0x250, 0), texmap superclass 0xc10): a cube map, which the modelling program
 * renders from the scene (source Automatic) or takes from six bitmap files (source From File). Storage (the one of
 * the graphics repository, in ge_mission_snowman.max, and the one of the test scene, both of the Scene version
 * 0x200e):
 * - reference 0 = its parameter block, block id 0 of 12 parameters: the first positional ParamBlock2 of the texmap;
 *   it has no placement (no reference of the UV generator superclass);
 * - in that block: 0 an integer (100 in both), 1 to 4 floats, 5 the source (an integer: 0 Automatic, 1 From File),
 *   6 and 7 booleans, 8 and 9 integers, 10 the six bitmap names (a file name tab, "bitmapName", in the order up,
 *   down, left, right, front, back), 11 a file name (the output name; a null string in both);
 * - a name of the tab is 8-bit text of a code page the file does not record, taken to be Windows-1252
 *   (stored_text.h), or a null string where none was given (the six names of a texmap made with the source on
 *   Automatic are null).
 * The reference exporter plugin reads the bitmap names alone (buildTextureCubeFromReflectRefract), and does not
 * finish the shape of a node with a texmap whose names are null; the other parameters are not exposed here.
 *
 * Raw chunks stay authoritative (overlay, as CMtlBase): nothing is claimed, and nothing is written.
 */
class CReflectRefract : public CTexmap
{
public:
	enum TSource
	{
		SourceAutomatic = 0,
		SourceFromFile = 1
	};
	enum
	{
		/// The faces of the cube, one bitmap name each
		NumFaces = 6
	};

	CReflectRefract(CScene *scene);
	virtual ~CReflectRefract() NL_OVERRIDE;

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

	//! \name Read (valid between parse and clean/disown)
	//@{
	/// The block of the parameters: the first positional ParamBlock2 of the texmap, NULL when none
	CParamBlock2 *paramsBlock() const;
	/// The source as stored (a constant integer: SourceAutomatic, SourceFromFile, or another value the file holds);
	/// false when the block stores no constant integer there
	bool source(sint32 &out) const;
	/// The bitmap names, in the order the tab stores them (up, down, left, right, front, back), each as UTF-8 (the
	/// stored 8-bit characters read as Windows-1252), an empty string for a null one. False with why when the block
	/// does not hold them in the known layout: a block of id 0 with a header, and parameter 10 a string or file name
	/// tab read to its end
	bool bitmapNames(std::vector<std::string> &utf8, std::string &why) const;
	//@}

}; /* class CReflectRefract */

typedef CSceneClassDesc<CReflectRefract> CReflectRefractClassDesc;
extern const CReflectRefractClassDesc ReflectRefractClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_REFLECT_REFRACT_H */

/* end of file */
