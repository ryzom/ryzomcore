/**
 * \file nel_multi_bitmap.cpp
 * \brief CNelMultiBitmap
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <nel/misc/types_nl.h>
#include "nel_multi_bitmap.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "../config.h"
#include "param_block_2.h"
#include "bitmap_tex.h"

using namespace std;

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

CNelMultiBitmap::CNelMultiBitmap(CScene *scene)
    : CTexmap(scene)
{
}

CNelMultiBitmap::~CNelMultiBitmap()
{
}

const ucstring CNelMultiBitmap::DisplayName = ucstring("Nel Multi Bitmap");
const char *CNelMultiBitmap::InternalName = "NelMultiBitmap";
const NLMISC::CClassId CNelMultiBitmap::ClassId = NLMISC::CClassId(0x5a8003f9, 0x043e0955);
const TSClassId CNelMultiBitmap::SuperClassId = 0x00000c10;
const CNelMultiBitmapClassDesc NelMultiBitmapClassDesc(&DllPluginDescScript);

void CNelMultiBitmap::parse(uint16 version, uint filter)
{
	CTexmap::parse(version);
}

void CNelMultiBitmap::clean()
{
	CTexmap::clean();
}

void CNelMultiBitmap::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim
	CTexmap::build(version);
}

void CNelMultiBitmap::disown()
{
	CTexmap::disown();
}

void CNelMultiBitmap::init()
{
	CTexmap::init();
}

bool CNelMultiBitmap::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CTexmap::inherits(classId);
}

const ISceneClassDesc *CNelMultiBitmap::classDesc() const
{
	return &NelMultiBitmapClassDesc;
}

bool CNelMultiBitmap::definition(const CConfig &config, SScriptClassDef &out, std::string &err)
{
	if (config.findScriptClass(SuperClassId, ClassId, out, err)) return true;
	if (err.empty()) err = "the file stores no definition of the NeL Multi Bitmap script in its Config stream";
	return false;
}

CBitmapTex *CNelMultiBitmap::bitmap() const
{
	for (uint i = 0; i < nbReferences(); ++i)
		if (CBitmapTex *b = dynamic_cast<CBitmapTex *>(getReference(i))) return b;
	return nullptr;
}

CParamBlock2 *CNelMultiBitmap::fileNamesBlock() const
{
	std::vector<CParamBlock2 *> blocks;
	CParamBlock2::positionalBlocks(this, blocks);
	for (size_t i = 0; i < blocks.size(); ++i)
	{
		const CParamBlock2::SParam *p0 = blocks[i]->findParam(0);
		if (p0 && p0->baseType() == CParamBlock2::TYPE_STRING) return blocks[i];
	}
	return nullptr;
}

bool CNelMultiBitmap::fileName(uint k, std::string &bytes) const
{
	CParamBlock2 *pb2 = fileNamesBlock();
	const CParamBlock2::SParam *p = pb2 && k < NumFileNames ? pb2->findParam((uint16)k) : nullptr;
	if (!p || !p->HasConstant) return false;
	bytes = p->S;
	return true;
}

void CNelMultiBitmap::editedObjects(std::vector<std::pair<CSceneClass *, CSceneClass *> > &out) const
{
	CSceneClass *self = const_cast<CNelMultiBitmap *>(this);
	if (CBitmapTex *b = bitmap())
	{
		out.push_back(std::make_pair((CSceneClass *)b, self));
		b->editedObjects(out);
	}
	if (CParamBlock2 *pb2 = fileNamesBlock()) out.push_back(std::make_pair((CSceneClass *)pb2, self));
}

bool CNelMultiBitmap::fileNameRecord(const SScriptClassDef &def, uint k, CParamBlock2 *&pb2, uint16 &id, std::string &why) const
{
	CParamBlock2 *names = fileNamesBlock();
	if (!names || k >= NumFileNames)
	{
		why = "the texmap holds no NeL Multi Bitmap file names";
		return false;
	}
	const std::string name = "bitmap" + NLMISC::toString(k + 1) + "FileName";
	if (!CScriptedPlugin::findParam(this, def, name, pb2, id, why)) return false;
	if (pb2 != names || id != (uint16)k)
	{
		why = "the stored NeL Multi Bitmap definition puts '" + name + "' where the exporter does not read it";
		return false;
	}
	const CParamBlock2::SParam *p = pb2->findParam(id);
	if (!p || p->IsTab || !p->HasConstant || p->PayloadOff == 0)
	{
		why = "the file name is not stored as a constant string (adding one is a structural edit)";
		return false;
	}
	return true;
}

bool CNelMultiBitmap::canSetFileName(const SScriptClassDef &def, uint k, const std::string &utf8, std::string &why) const
{
	CParamBlock2 *pb2;
	uint16 id;
	if (!fileNameRecord(def, k, pb2, id, why)) return false;
	for (std::string::size_type i = 0; i < utf8.size(); ++i)
	{
		if (utf8[i] == '\0' || (uint8)utf8[i] >= 0x80)
		{
			why = "'" + utf8 + "' has characters outside 7-bit ASCII; NeL Multi Bitmap file names are 8-bit text of the code page of the machine that saved the file, which the file does not record: use ASCII characters only";
			return false;
		}
	}
	return true;
}

bool CNelMultiBitmap::setFileName(const SScriptClassDef &def, uint k, const std::string &utf8, std::string &err)
{
	if (!canSetFileName(def, k, utf8, err)) return false;
	CParamBlock2 *pb2;
	uint16 id;
	fileNameRecord(def, k, pb2, id, err);
	if (!pb2->canWrite(id, err)) return false;
	return pb2->setString(id, utf8, err);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
