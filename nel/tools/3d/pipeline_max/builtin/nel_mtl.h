/**
 * \file nel_mtl.h
 * \brief CNelMaterial
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The material of the NeL Material script.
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

#ifndef PIPELINE_NEL_MTL_H
#define PIPELINE_NEL_MTL_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// NeL includes

// Project includes
#include "mtl.h"
#include "param_block_2.h"
#include "scripted_plugin.h"

namespace PIPELINE {
namespace MAX {
class CConfig;
namespace BUILTIN {

class CStdMat2;

/**
 * \brief CNelMaterial
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The NeL Material (class (0x64c75fec, 0x222b9eb9), material superclass 0xc00, a scripted
 * material that extends the Standard material). Storage (corpus census of the graphics
 * repository: 109 198 materials in 6500 files, all of script version 14 with nine blocks):
 * - chunk 0x0010 = { u32 script version, u32 block count } (CScriptedPlugin::scriptVersion);
 * - the name chunk 0x4001 bare on the object (CMtlBase);
 * - reference 0 = the Standard delegate the script keeps in step with some of its values;
 * - the parameter blocks at the reference indices and block ids of the stored definition:
 *   nlbp (1), main (2), textures (3), slot1..slot4 (4..7), slot5, slot6 (8, 9; empty). A reader
 *   by position (the exporters, with the parameter ids of the script version) finds them in this
 *   order (checkPositionalBlocks says whether it does);
 * - texture slot i (0..7) is the record tTexture_<i + 1> of the textures block: a texmap
 *   reference, one of the block's reference slots (all eight records are stored, empty or not:
 *   giving a slot a texmap sets that reference).
 *
 * Raw chunks stay authoritative (overlay): parse reads the version chunk without claiming it.
 */
class CNelMaterial : public CMtl
{
public:
	CNelMaterial(CScene *scene);
	virtual ~CNelMaterial() NL_OVERRIDE;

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

	/// The definition of the NeL Material script the file was saved with (its Config stream)
	static bool definition(const CConfig &config, SScriptClassDef &out, std::string &err);
	/// The definition of version 14 of the NeL Material script as a file stores it, for a file that holds no
	/// NeL Material yet (CConfig::addScriptClass). Every file of the graphics repository that holds a NeL
	/// Material stores exactly this definition (6,500 files, 20,865 bytes each), and so does the modelling
	/// program of version 9 with that script today: the nine blocks nlbp, main, textures, slot1 to slot6
	/// with their rollouts, and every parameter with its type, its default and its control, in the words of
	/// the script. The script of the repository is a later version (five parameters more in main): no file
	/// of it exists to check a write against.
	static void definitionOfVersion14(SScriptValue &out);
	/// The script version and the block count a material of that definition stores (chunk 0x0010)
	static const uint32 Version14 = 14;
	static const uint32 Version14Blocks = 9;

	//! \name Read (valid between parse and clean/disown)
	//@{
	/// Whether the version chunk is stored, the script version and the block count it holds
	inline bool hasScriptVersion() const { return m_HasVersion; }
	inline uint32 scriptVersion() const { return m_ScriptVersion; }
	inline uint32 blockCount() const { return m_BlockCount; }
	/// Reference 0, the material the script extends (a Standard material in the corpus)
	CSceneClass *delegate() const;
	/// The delegate as a Standard material, NULL when it is another class
	CStdMat2 *standardDelegate() const;
	/// The positional blocks (CParamBlock2::positionalBlocks)
	void positionalBlocks(std::vector<CParamBlock2 *> &out) const;
	/// Positional block i, NULL when there are fewer
	CParamBlock2 *positionalBlock(uint index) const;
	//@}

	//! \name Through the stored definition
	//@{
	/// CScriptedPlugin::checkBlocks and checkPositionalBlocks on this material
	bool checkBlocks(const SScriptClassDef &def, std::string &why) const;
	bool checkPositionalBlocks(const SScriptClassDef &def, uint count, std::string &why) const;
	/// A parameter by its script name (CScriptedPlugin::findParam)
	bool findParam(const SScriptClassDef &def, const std::string &name, CParamBlock2 *&pb2, uint16 &id, std::string &err) const;
	/// The texmap of texture slot (0..7), NULL when empty or on error (err set)
	CReferenceMaker *texture(const SScriptClassDef &def, uint slot, std::string &err) const;
	/// Whether setTexture can write the slot (the record is a texmap reference and the block
	/// stores a reference chunk): the block and the reference slot of the record
	bool textureReference(const SScriptClassDef &def, uint slot, CParamBlock2 *&block, sint &refSlot, std::string &err) const;
	/// Point texture slot (0..7) at an existing texmap of the same scene, or clear it (NULL). Only
	/// the reference slot of the textures block changes: the record stays, the reference chunk is
	/// rebuilt in the form it was read. The enable flag and the delegate are not touched.
	bool setTexture(const SScriptClassDef &def, uint slot, CReferenceMaker *texmap, std::string &err);
	//@}

private:
	const CParamBlock2::SParam *textureRecord(const SScriptClassDef &def, uint slot, CParamBlock2 *&pb2, std::string &err) const;

	bool m_HasVersion;
	uint32 m_ScriptVersion;
	uint32 m_BlockCount;

}; /* class CNelMaterial */

typedef CSceneClassDesc<CNelMaterial> CNelMaterialClassDesc;
extern const CNelMaterialClassDesc NelMaterialClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_NEL_MTL_H */

/* end of file */
