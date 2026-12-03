/**
 * \file nel_mtl.cpp
 * \brief CNelMaterial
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
#include "nel_mtl.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "../config.h"
#include "../scene.h"
#include "std_mat_2.h"

using namespace std;

#define PMB_SCLASS_TEXMAP 0x00000c10

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

CNelMaterial::CNelMaterial(CScene *scene)
    : CMtl(scene)
    , m_HasVersion(false)
    , m_ScriptVersion(0)
    , m_BlockCount(0)
{
}

CNelMaterial::~CNelMaterial()
{
}

const ucstring CNelMaterial::DisplayName = ucstring("NeL Material");
const char *CNelMaterial::InternalName = "NelMaterial";
const NLMISC::CClassId CNelMaterial::ClassId = NLMISC::CClassId(0x64c75fec, 0x222b9eb9);
const TSClassId CNelMaterial::SuperClassId = 0x00000c00;
const CNelMaterialClassDesc NelMaterialClassDesc(&DllPluginDescScript);

void CNelMaterial::parse(uint16 version, uint filter)
{
	CMtl::parse(version);
	if (!m_ChunksOwnsPointers)
		m_HasVersion = CScriptedPlugin::scriptVersion(this, m_ScriptVersion, m_BlockCount);
}

void CNelMaterial::clean()
{
	CMtl::clean();
}

void CNelMaterial::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim
	CMtl::build(version);
}

void CNelMaterial::disown()
{
	m_HasVersion = false;
	m_ScriptVersion = 0;
	m_BlockCount = 0;
	CMtl::disown();
}

void CNelMaterial::init()
{
	CMtl::init();
}

bool CNelMaterial::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CMtl::inherits(classId);
}

const ISceneClassDesc *CNelMaterial::classDesc() const
{
	return &NelMaterialClassDesc;
}

void CNelMaterial::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CMtl::toStringLocal(ostream, pad);
	if (m_HasVersion)
		ostream << "\n"
		        << pad << "NelMaterial: script version " << m_ScriptVersion << ", " << m_BlockCount << " blocks";
}

bool CNelMaterial::definition(const CConfig &config, SScriptClassDef &out, std::string &err)
{
	if (config.findScriptClass(SuperClassId, ClassId, out, err)) return true;
	if (err.empty()) err = "the file stores no definition of the NeL Material script in its Config stream";
	return false;
}

CSceneClass *CNelMaterial::delegate() const
{
	return nbReferences() > 0 ? getReference(0) : nullptr;
}

CStdMat2 *CNelMaterial::standardDelegate() const
{
	return dynamic_cast<CStdMat2 *>(delegate());
}

void CNelMaterial::positionalBlocks(std::vector<CParamBlock2 *> &out) const
{
	CParamBlock2::positionalBlocks(this, out);
}

CParamBlock2 *CNelMaterial::positionalBlock(uint index) const
{
	std::vector<CParamBlock2 *> blocks;
	positionalBlocks(blocks);
	return index < blocks.size() ? blocks[index] : nullptr;
}

bool CNelMaterial::checkBlocks(const SScriptClassDef &def, std::string &why) const
{
	return CScriptedPlugin::checkBlocks(this, def, why);
}

bool CNelMaterial::checkPositionalBlocks(const SScriptClassDef &def, uint count, std::string &why) const
{
	return CScriptedPlugin::checkPositionalBlocks(this, def, count, why);
}

bool CNelMaterial::findParam(const SScriptClassDef &def, const std::string &name, CParamBlock2 *&pb2, uint16 &id, std::string &err) const
{
	return CScriptedPlugin::findParam(this, def, name, pb2, id, err);
}

const CParamBlock2::SParam *CNelMaterial::textureRecord(const SScriptClassDef &def, uint slot, CParamBlock2 *&pb2, std::string &err) const
{
	if (slot >= 8)
	{
		err = "texture slots are 0 to 7";
		return nullptr;
	}
	uint16 id;
	if (!findParam(def, "tTexture_" + NLMISC::toString(slot + 1), pb2, id, err)) return nullptr;
	const CParamBlock2::SParam *p = pb2->findParam(id);
	if (!p || p->IsTab || p->baseType() != CParamBlock2::TYPE_TEXMAP || !p->RefBacked || p->RefSlot < 0)
	{
		err = "tTexture_" + NLMISC::toString(slot + 1) + " is not stored as a texmap reference";
		return nullptr;
	}
	return p;
}

CReferenceMaker *CNelMaterial::texture(const SScriptClassDef &def, uint slot, std::string &err) const
{
	CParamBlock2 *pb2;
	const CParamBlock2::SParam *p = textureRecord(def, slot, pb2, err);
	return p ? pb2->refValue(*p) : nullptr;
}

bool CNelMaterial::textureReference(const SScriptClassDef &def, uint slot, CParamBlock2 *&block, sint &refSlot, std::string &err) const
{
	block = nullptr;
	refSlot = -1;
	const CParamBlock2::SParam *p = textureRecord(def, slot, block, err);
	if (!p) return false;
	if (!block->hasReferencesChunk())
	{
		err = "the textures block stores no reference chunk";
		return false;
	}
	refSlot = p->RefSlot;
	return true;
}

bool CNelMaterial::setTexture(const SScriptClassDef &def, uint slot, CReferenceMaker *texmap, std::string &err)
{
	if (!layoutVersionKnown(err)) return false;
	CParamBlock2 *pb2;
	sint refSlot;
	if (!textureReference(def, slot, pb2, refSlot, err)) return false;
	if (refSlot < 0)
	{
		err = "the texture of slot " + NLMISC::toString(slot + 1) + " has no reference slot in its block";
		return false;
	}
	// The flat form keeps its length (the sparse form holds any slot): a reference past its end is a
	// layout no file was seen with
	if (!pb2->referencesAsMap() && (uint32)refSlot >= pb2->referencesArrayLength())
	{
		err = NLMISC::toString("the textures block stores its references as a flat array of %u, without reference slot %d of texture slot %u: a longer array is a layout no file was seen with",
		    pb2->referencesArrayLength(), refSlot, slot + 1);
		return false;
	}
	if (texmap)
	{
		uint32 index;
		if (texmap->classDesc()->superClassId() != PMB_SCLASS_TEXMAP)
		{
			err = "the object is not a texmap";
			return false;
		}
		if (texmap->container() != pb2->container() || !texmap->container() || !texmap->container()->findStorageIndex(texmap, index))
		{
			err = "the texmap is not an object of this scene";
			return false;
		}
	}
	pb2->setReference((uint)refSlot, texmap);
	return true;
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
