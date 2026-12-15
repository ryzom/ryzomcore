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
class CClassDirectory3;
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
	/// The script version and the block count a material of that definition stores (chunk 0x0010).
	/// An enumeration, not static const members of an integral type: the compiler of Visual Studio 2008
	/// emits the definition of such a member into every compilation unit that includes this header
	/// (nel_mtl.cpp.obj and builtin.cpp.obj then collide on them at the link of a program, LNK2005),
	/// and refuses the definition written again with its initializer (C2374). The values are only
	/// read, and hold in a uint32 wherever they are stored.
	enum
	{
		Version14 = 14,
		Version14Blocks = 9
	};

	//! \name A NeL Material made over a Standard material of a scene (Convert to NeL Material)
	//! The Standard material becomes the material under a new NeL Material of script version 14, and every
	//! node, every slot of a Multi/Sub-Object and the entry of the scene's material library that held the
	//! Standard material hold the NeL Material: the form the modelling program stores and loads when the
	//! existing Standard material is put in the place of the one it makes under a new NeL Material (its name
	//! kept, nothing of it rewritten). A sample slot of the program's material editor that shows the Standard
	//! material goes on showing it: the program gives the material of a slot a custom attribute container of
	//! its own, which is not made here. Ten objects are added
	//! (CSceneClassContainer::appendObject): the nine parameter blocks of the script in their order, each
	//! built from the definition the file stores (CParamBlock2::buildContent), then the material. The ten
	//! basic values of the NeL Material are those of the Standard material (the script's "on create"), its
	//! texture slot 1 is the Diffuse map of the Standard material and its slot 2 the Specular map when that is
	//! there and switched on (the script's rule for the Specular shader): the same objects. Every other value
	//! is the default of the script, for a caller to set. The Standard material is not rewritten.
	//! A file that holds no NeL Material gets the class entry (CClassDirectory3::getOrCreateIndex) and the
	//! definition of version 14 (definitionOfVersion14, CConfig::addScriptClass); a file that stores another
	//! definition of the script is refused. The functions work on a parsed scene with its class directory
	//! and its Config, so on any parse of a file. A program that holds a file in several parses makes the edit
	//! in each of them in the order the edits were made, and holds the records against each other (sameOver):
	//! the record of one parse finds the objects of the edit in another (findOver).
	//@{
	/// Which map of the Standard material becomes texture slot 2 of the new material
	enum TSpecularTexture
	{
		/// Its Specular map when that is there and switched on in this scene (the script's rule)
		SpecularAsStored,
		/// Its Specular map, switched on or not: for a caller that holds the switch itself (a parse of the file
		/// in which the switch was not edited yet, where another parse has it edited)
		SpecularTexture,
		/// None
		NoSpecularTexture
	};
	struct SOver
	{
		/// The new material and the Standard material under it (makeOver), in the scene the edit was made in
		CNelMaterial *Material;
		CStdMat2 *Standard;
		/// Their storage indexes, and the class index of the material's class (the entry the file has or gets)
		uint32 MaterialIndex;
		uint32 StandardIndex;
		uint16 ClassIndex;
		/// Texture slot 2 of the material is the Specular map of the Standard material
		bool SpecularSlot;
		/// The storage index of the first object added (the first block), and how many are added: the material
		/// is the last of them
		uint32 FirstIndex;
		uint Objects;
		/// The file gets the class entry and the definition of the script
		bool AddsClassEntry;
		bool AddsDefinition;
		/// What held the Standard material and holds the NeL Material after: nodes, slots of Multi/Sub-Objects,
		/// the scene's material library
		uint Nodes;
		uint Slots;
		bool Library;
		/// The sample slots of the modelling program's material editor that show the Standard material, and go
		/// on showing it: the material is then both in a slot and under the NeL Material
		uint SampleSlots;
		/// The basic values of the Standard material that are no constants (a controller drives them), by the
		/// name of the parameter of the NeL Material: it has the value at the time of the file (a value whose
		/// controller the library does not evaluate there is refused by the check)
		std::vector<std::string> NotConstant;
		/// CSceneClassContainer::appendObject's sentence for a file of the later scene version, empty otherwise
		std::string Unverified;

		SOver()
		    : Material(NULL)
		    , Standard(NULL)
		    , MaterialIndex(0)
		    , StandardIndex(0)
		    , ClassIndex(0)
		    , SpecularSlot(false)
		    , FirstIndex(0)
		    , Objects(0)
		    , AddsClassEntry(false)
		    , AddsDefinition(false)
		    , Nodes(0)
		    , Slots(0)
		    , Library(false)
		    , SampleSlots(0)
		{
		}
	};
	/// Whether makeOver takes the Standard material, and what it would do (plan: the counts and the two
	/// switches). False with why, which names what the file does not allow: a scene version the edits are not
	/// made for; no Config; another definition of the script, or a definitions chunk of a form a definition is
	/// not added to; a material that is under a NeL Material already; a material no node and no slot of a
	/// Multi/Sub-Object holds; a use the edit does not change (an object of another kind, named with the nodes
	/// it serves; a node, a slot or a list whose reference is not stored in the form the edit writes); objects
	/// whose references the library does not read; a Diffuse or Specular map that is no texture map; no flags
	/// chunk; no name chunk; a basic value whose controller the library does not evaluate; a Specular texture
	/// asked for of a material without a Specular map.
	static bool canMakeOver(CScene *scene, CClassDirectory3 *classDirectory, const CConfig *config, const CStdMat2 *standard, SOver &plan, std::string &why,
	    TSpecularTexture specular = SpecularAsStored);
	/// Makes the NeL Material. False with why when canMakeOver refuses or a step fails: what was made is then
	/// taken out again, and \a asBefore (when given) says whether that worked: false when the scene, the
	/// class directory or the Config is left with what was made (a caller holds that parse for broken).
	static bool makeOver(CScene *scene, CClassDirectory3 *classDirectory, CConfig *config, CStdMat2 *standard, SOver &made, std::string &why,
	    TSpecularTexture specular = SpecularAsStored, bool *asBefore = NULL);
	/// For the tests of a caller: the next makeOver that gets to add its objects fails after it added them, and
	/// takes them out again, or (keep) leaves them, as a failed taking back would
	static void failNextMakeOverForTests(bool keep);
	/// The objects of an edit in another parse of the same file, in which it was made too: the record with the
	/// material and the Standard material of that scene, by their storage indexes. False with why when the
	/// object at the index of the material is no NeL Material over the object at the index of the Standard
	/// material.
	static bool findOver(CScene *scene, const SOver &record, SOver &found, std::string &why);
	/// Whether two records say the same edit: the storage indexes of the two materials and of the first object
	/// added, the count of objects, the class index, whether the class entry and the definition were added,
	/// what held the Standard material (nodes, slots, the library, sample slots), the Specular texture. False
	/// with what differs, as "the nodes that held the material (2 and 1)".
	static bool sameOver(const SOver &a, const SOver &b, std::string &what);
	/// Takes the NeL Material off again: everything that holds it holds the Standard material, the objects
	/// are taken out (CSceneClassContainer::removeLast), with the class entry and the definition when
	/// makeOver added them. Every step that can refuse is checked before anything changes: false with why,
	/// and nothing changed, when the objects are not the last ones added to the scene (what was added after
	/// them is taken off first), a use of the NeL Material is one the edit does not change, an object that
	/// stays uses one of the objects, or the last definition or the last class entry is not the one the edit
	/// added. \a asBefore (when given) is false when a step failed after those checks had passed.
	static bool takeOff(CScene *scene, CClassDirectory3 *classDirectory, CConfig *config, const SOver &made, std::string &why, bool *asBefore = NULL);
	/// The chunks of a NeL Material of script version 14 as makeOver builds them, for a check of the built
	/// form against stored materials: its references (the material under it, then the blocks), the name as
	/// its stored bytes, the flags (chunk 0x4003), with chunk headers of the width of the file
	/// (storage_bytes.h). False with why for another scene version than the two the layout is known for.
	static bool buildContent(uint16 sceneVersion, bool wideHeaders, const std::vector<sint32> &references, const std::vector<uint8> &nameBytes, uint32 flags,
	    std::vector<uint8> &content, std::string &why);
	//@}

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
