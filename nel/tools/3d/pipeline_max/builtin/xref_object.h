/**
 * \file xref_object.h
 * \brief CXRefObject
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The XRef object, the object of a node that shows the object of a node of another file.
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

#ifndef PIPELINE_XREF_OBJECT_H
#define PIPELINE_XREF_OBJECT_H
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
 * \brief CXRefObject
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The XRef object (class (0x92aab38c, 0x00000000), superclass 0x60, of no plugin): the object of a
 * node that shows the object of a node of another file. The file holds what the object names, not
 * the object itself: its one reference slot is empty, and the modelling program reads the object
 * from the other file each time it loads the scene. Its own chunks, after those of the reference
 * maker:
 *
 * - 0x0150 and 0x0160: one 16-bit value each, 1 and 0 on every XRef object of the graphics folder
 *   (not read; which switches of the object they hold is not known);
 * - 0x0170, the record of the source: 0x0099 (16-bit, 1), 0x0120 (32-bit, 0), 0x0100 the path of
 *   the file (UTF-16, as written when the XRef was made: "R:\graphics\..." everywhere), 0x0110 the
 *   name of the node of that file (UTF-16), 0x0130 (32-bit, 0), 0x0140 the handle of that node in
 *   that file (32-bit; 0 when the record holds none);
 * - 0x0180, the record of the proxy, laid out alike: its file and node names are empty
 *   everywhere, its 0x0120 is 16-bit (0, or 2 on 227 objects).
 *
 * Census of the graphics folder (8634 files): 9303 XRef objects in 85 files, shown by 13,851
 * nodes; every record names a file and a node; 802 records hold a handle, each the handle of the
 * node of that name in that file. The values said not read above are the same on every object
 * (but the proxy's 0x0120), so no file tells what they switch.
 *
 * The raw chunks stay authoritative (the overlay discipline of CParamBlock2): parse locates the
 * records without claiming them, build re-emits them verbatim. An object whose chunks do not have
 * the layout above is reported as such (valid() is false, layoutError says where), never read
 * with a guess.
 */
class CXRefObject : public CReferenceTarget
{
public:
	CXRefObject(CScene *scene);
	virtual ~CXRefObject() NL_OVERRIDE;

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

	//! \name Read (valid between parse and clean/disown)
	//@{
	/// True when the chunks have the layout above
	inline bool valid() const { return m_Valid; }
	/// Why the chunks are not read (empty when valid)
	inline const std::string &layoutError() const { return m_LayoutError; }
	/// The path of the file of the source as the record stores it (UTF-8)
	inline const std::string &fileName() const { return m_FileName; }
	/// The name of the node of that file whose object this one shows (UTF-8)
	inline const std::string &objectName() const { return m_ObjectName; }
	/// The handle of that node in that file, 0 when the record holds none
	inline uint32 sourceHandle() const { return m_SourceHandle; }
	/// The file and the node of the proxy, empty when none
	inline const std::string &proxyFileName() const { return m_ProxyFileName; }
	inline const std::string &proxyObjectName() const { return m_ProxyObjectName; }
	/// The object this one holds in its file (reference 0): NULL on every object of the graphics
	/// folder, the object is read from the source file
	CSceneClass *storedObject() const;
	//@}

	/// True for an object of the XRef object class whatever its typed state (the class id's first
	/// part, as every reader of the scene matched it)
	static bool isXRefObject(const CSceneClass *object);

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	void decodeLayout();

	bool m_Valid;
	std::string m_LayoutError;
	std::string m_FileName;
	std::string m_ObjectName;
	uint32 m_SourceHandle;
	std::string m_ProxyFileName;
	std::string m_ProxyObjectName;

}; /* class CXRefObject */

typedef CSceneClassDesc<CXRefObject> CXRefObjectClassDesc;
extern const CXRefObjectClassDesc XRefObjectClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_XREF_OBJECT_H */

/* end of file */
