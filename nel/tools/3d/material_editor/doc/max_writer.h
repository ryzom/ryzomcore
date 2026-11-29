/**
 * \file max_writer.h
 * \brief Writes edited NeL materials into the objects of a parsed .max scene, and tells before any
 * edit what it can write.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The writer works on one PMAXDOC::CMaxDocument (a load of the file of its own, never the scene a
 * view evaluated) and addresses a material by its storage index, which is the same in every load of
 * an unchanged file. It is the inverse of the exporter's extraction (MATBUILD::extractNelMaterial):
 * after a write, the extraction of the material gives the parameters that were written, which
 * writeMaterial checks on the objects in memory.
 *
 * What it writes, and where (every value is located the way the extraction reads it; script
 * parameters by name through the definition the file stores in its Config stream, checked against
 * the exporter's parameter ids):
 * - scalar parameters of the blocks nlbp, main, textures and slot1..slot4: an inline constant in
 *   place; a parameter driven by a controller that the extraction evaluates at tick 0 (an On/Off
 *   controller on a boolean, a Linear or Bezier Float controller on a number) through that
 *   controller, so that its value at tick 0 is the new one (On/Off: the state before the first
 *   toggle, the toggle times stay; keyed float controllers: the key that holds tick 0; controllers
 *   without keys: their default value);
 * - the shader type with every flag derived from it: constant flags in place, flags driven by an
 *   On/Off controller through their state at tick 0 (the parameters keep what the exporter reads for
 *   those, see NLMTL::shaderTypeChanges);
 * - the material name;
 * - per texture slot: clearing it; the texmap in place when only this slot uses it (the maps of the
 *   material's own Standard delegate aside, which show the same material) (name, bitmap
 *   path with the legacy file name parameter as setBitmapPath keeps it, the eight file names of a
 *   NeL Multi Bitmap, placement offsets, tilings and angles, wrap flags, map channel, crop, the keys
 *   of Linear Float placement controllers); otherwise the slot is pointed at a texmap the file
 *   already holds with exactly the new values;
 * - the Standard delegate, for what the script mirrors into it: two-sided (std2_shader block, id 2),
 *   opacity (std2_extended block, id 1), ambient, diffuse, specular, specular level, glossiness,
 *   self illumination colour, amount and "use colour" (block 0 of the Blinn shader, ids 0, 1, 2, 9,
 *   10, 8, 7, 6) when those are constants, and its diffuse map when texture slot 1 is pointed at
 *   another texmap or cleared (the Texmaps object's reference 3, element 1 of the std_maps map
 *   table and of its enable table, bit 1 of the Texmaps object's 0x5003 mask). Delegate values it
 *   cannot write are notes, not failures: the exporter reads the NeL blocks.
 *
 * Everything else is refused with the reason: a texmap of another kind or a new texmap in a slot,
 * a value made animated or constant, keys added to a controller without keys, structural edits,
 * files of versions the save is not enabled for, materials whose stored definition does not match
 * their blocks or the exporter's ids.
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

#ifndef NLMTLDOC_MAX_WRITER_H
#define NLMTLDOC_MAX_WRITER_H

#include <nel/misc/types_nl.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "../../nel_material/material_catalogue.h"
#include "../../nel_material/material_params.h"
#include "../../pipeline_max/config.h"

namespace PIPELINE {
namespace MAX {
class CSceneClass;
class CSceneClassContainer;
namespace BUILTIN {
class CReferenceMaker;
class CParamBlock2;
}
}
}

namespace PMAXDOC {
class CMaxDocument;
}

namespace NLMTLDOC {

/// Field by field through the catalogue (every parameter and texmap field, the tracks, the name,
/// the kind, the script version and the notes): one line per difference between the parameters
/// read from a file and the ones of a document, empty when they are equal.
std::vector<std::string> paramDifferences(const NLMTL::CMaterialParams &file, const NLMTL::CMaterialParams &document);

class CMaxMaterialWriter
{
public:
	/// Over a loaded document (its scene and Config); reads the reference graph once. The writer
	/// must not outlive the document's parse (a save of the document parses it again).
	explicit CMaxMaterialWriter(PMAXDOC::CMaxDocument &document);
	~CMaxMaterialWriter();

	// -----------------------------------------------------------------------------------------
	// What can be written, before any edit (independent of the values)

	/// The file as a whole (scene version, layout).
	bool fileWritable(std::string &reason) const;
	/// A NeL material at a storage index: its stored definition, script version and blocks.
	bool materialWritable(uint32 index, std::string &reason) const;
	/// The name of a material (NeL material or Multi/Sub-Object) at a storage index.
	bool nameWritable(uint32 index, std::string &reason) const;
	/// A script parameter or a texmap field of a NeL material. For TexFieldKind: whether the slot
	/// can be cleared (texMapKindWritable tells about the other kinds).
	bool paramWritable(uint32 index, const NLMTL::CParamKey &key, std::string &reason) const;
	/// Whether a texture slot (0..7) can be given a texmap of a kind: TexMapNone when the slot holds
	/// a texmap; another kind only when the slot holds a texmap of that kind already (its fields are
	/// then edited), or by pointing the slot at a texmap of the file with the new values, which only
	/// writeMaterial can tell.
	bool texMapKindWritable(uint32 index, uint slot, NLMTL::TTexMapKind kind, std::string &reason) const;
	/// The keys of one animated texture matrix coordinate of a slot.
	bool trackWritable(uint32 index, uint slot, NLMTL::TTexMatCoord coord, std::string &reason) const;

	// -----------------------------------------------------------------------------------------
	// Writing

	/// The parameters of a NeL material as the exporter's extraction reads them now.
	bool fileParams(uint32 index, NLMTL::CMaterialParams &params, std::string &err) const;

	/// Every difference between the file's parameters of the NeL material and after that cannot be
	/// written goes to problems (each names the material and the value). With apply, and no problem,
	/// the differences are written and the material is read back against after (a difference is a
	/// problem then). notes receives what was not kept in step on the Standard delegate. A failed
	/// apply may leave part of the edit in the scene: the document is not to be saved then.
	bool writeMaterial(uint32 index, const NLMTL::CMaterialParams &after, bool apply, std::vector<std::string> &problems,
	    std::vector<std::string> &notes);
	/// Starts a check or a write of a whole document: forgets which texmaps the previous one edited
	/// in place or pointed slots at (a check and the write after it must see the same conflicts).
	void beginPass();
	/// The name of a Multi/Sub-Object (NeL materials take theirs from writeMaterial).
	bool writeName(uint32 index, const std::string &name, bool apply, std::vector<std::string> &problems);

private:
	CMaxMaterialWriter(const CMaxMaterialWriter &);
	CMaxMaterialWriter &operator=(const CMaxMaterialWriter &);

	struct SReferrer
	{
		PIPELINE::MAX::CSceneClass *Owner;
		/// The reference slot of the owner, or -1 - element for an element of a reference tab
		sint32 Slot;
	};

	/// How a scalar parameter of a NeL material is stored.
	struct SScalar
	{
		enum TKind
		{
			None,
			Constant,
			OnOff,
			FloatController
		};
		TKind Kind;
		PIPELINE::MAX::BUILTIN::CParamBlock2 *Block;
		uint16 Id;
		PIPELINE::MAX::CSceneClass *Controller;
		std::string Reason;
		SScalar()
		    : Kind(None)
		    , Block(nullptr)
		    , Id(0)
		    , Controller(nullptr)
		{
		}
	};

	/// The objects of a texmap that the extraction reads.
	struct STexObjects
	{
		PIPELINE::MAX::CSceneClass *Texmap;
		NLMTL::TTexMapKind Kind;
		/// The bitmap texmap with the path, the crop and the placement (the delegate of a NeL Multi
		/// Bitmap)
		PIPELINE::MAX::CSceneClass *Bitmap;
		PIPELINE::MAX::BUILTIN::CParamBlock2 *BitmapParams;
		PIPELINE::MAX::CSceneClass *Placement;
		/// The NeL Multi Bitmap's block of file names
		PIPELINE::MAX::BUILTIN::CParamBlock2 *MultiParams;
		STexObjects()
		    : Texmap(nullptr)
		    , Kind(NLMTL::TexMapNone)
		    , Bitmap(nullptr)
		    , BitmapParams(nullptr)
		    , Placement(nullptr)
		    , MultiParams(nullptr)
		{
		}
	};

	PIPELINE::MAX::CSceneClass *object(uint32 index) const;
	uint32 indexOf(const PIPELINE::MAX::CSceneClass *sc) const;
	std::string materialLabel(uint32 index) const;
	std::string describeReferrer(const SReferrer &r) const;

	bool materialCheck(uint32 index, std::string &reason) const;
	bool materialCheckUncached(uint32 index, std::string &reason) const;
	/// Drop what was read from the objects (after a write)
	void forgetReads();
	SScalar scalar(uint32 index, NLMTL::TParamId id) const;
	bool scalarWritable(uint32 index, NLMTL::TParamId id, std::string &reason) const;
	bool writeScalar(uint32 index, NLMTL::TParamId id, const NLMTL::CParamValue &value, bool apply, std::string &problem);
	bool writeDerivedFlags(uint32 index, const NLMTL::CMaterialParams &after, bool apply, std::vector<std::string> &problems);

	PIPELINE::MAX::CSceneClass *slotTexmap(uint32 index, uint slot) const;
	STexObjects texObjects(PIPELINE::MAX::CSceneClass *texmap) const;
	/// The objects an in-place edit of the slot's texmap writes, and whether only that slot (and the
	/// maps of the material's own Standard delegate) uses them.
	bool slotExclusive(uint32 index, uint slot, std::string &reason) const;
	bool fieldWritable(uint32 index, uint slot, NLMTL::TTexField field, std::string &reason) const;
	bool writeSlot(uint32 index, uint slot, const NLMTL::CTextureSlot &before, const NLMTL::CTextureSlot &after, bool apply,
	    std::vector<std::string> &problems, std::vector<std::string> &notes);
	/// track: record the texmap as edited (the writes of a save and their check, not the probes of
	/// the capability queries)
	bool writeSlotInPlace(uint32 index, uint slot, const NLMTL::CTextureSlot &before, const NLMTL::CTextureSlot &after, bool apply,
	    std::vector<std::string> &problems, bool track);
	PIPELINE::MAX::CSceneClass *findTexmapWith(const NLMTL::CTextureSlot &content) const;
	const NLMTL::CTextureSlot &texmapContent(PIPELINE::MAX::CSceneClass *texmap) const;
	bool pointSlot(uint32 index, uint slot, PIPELINE::MAX::CSceneClass *texmap, bool apply, std::vector<std::string> &problems,
	    std::vector<std::string> &notes);
	void writeDelegateValues(uint32 index, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after, bool apply,
	    std::vector<std::string> &notes);

	PMAXDOC::CMaxDocument &m_Document;
	PIPELINE::MAX::CSceneClassContainer *m_Container;
	std::map<const PIPELINE::MAX::CSceneClass *, uint32> m_IndexOf;
	std::map<const PIPELINE::MAX::CSceneClass *, std::vector<SReferrer>> m_Referrers;
	bool m_FileWritable;
	std::string m_FileReason;
	bool m_HaveNelDef;
	PIPELINE::MAX::SScriptClassDef m_NelDef;
	std::string m_NelDefError;
	bool m_HaveMultiDef;
	PIPELINE::MAX::SScriptClassDef m_MultiDef;
	std::string m_MultiDefError;
	mutable std::map<const PIPELINE::MAX::CSceneClass *, NLMTL::CTextureSlot> m_TexContent;
	/// The material checks (the structure, which no write changes) and the extracted parameters
	/// (dropped by every write)
	mutable std::map<uint32, std::pair<bool, std::string>> m_CheckCache;
	mutable std::map<uint32, NLMTL::CMaterialParams> m_ParamsCache;
	/// Texmaps edited in place by this writer (their content changed) and texmaps a slot was
	/// pointed at (their content must stay).
	std::set<const PIPELINE::MAX::CSceneClass *> m_EditedTexmaps;
	std::set<const PIPELINE::MAX::CSceneClass *> m_PointedTexmaps;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_MAX_WRITER_H */

/* end of file */
