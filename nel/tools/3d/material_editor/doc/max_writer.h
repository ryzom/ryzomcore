/**
 * \file max_writer.h
 * \brief Writes edited NeL materials into the objects of a parsed .max scene, and tells before any
 * edit what it can write.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The writer works on one PIPELINE::MAX::CMaxDocument (a load of the file of its own, never the
 * scene a view evaluated) and addresses a material by its storage index, which is the same in every
 * load of an unchanged file. It is the inverse of the exporter's extraction
 * (MATBUILD::extractNelMaterial): after a write, the extraction of the material gives the
 * parameters that were written, which writeMaterial checks on the objects in memory.
 *
 * What it writes (the storage of each thing is the .max library's: script parameters by name
 * through the definition the file stores in its Config stream, BUILTIN::CNelMaterial::findParam,
 * checked against the exporter's ids and blocks; controllers through
 * BUILTIN::COnOffController::setStateAtFileTime and the float controllers' setValueAt0; texmaps through
 * BUILTIN::CBitmapTex, CNelMultiBitmap and CStdUVGen; the Standard delegate through
 * BUILTIN::CStdMat2; who uses an object through PIPELINE::MAX::CReferrerIndex). This class holds
 * what the NeL Material script means: which catalogue parameters there are, which flags follow the
 * shader type, which delegate values mirror which parameters.
 * - scalar parameters of the blocks nlbp, main, textures and slot1..slot4: inline constants, and
 *   parameters driven by a controller that the extraction evaluates (an On/Off controller on a
 *   boolean, a Linear or Bezier Float controller on a number), so that their value at tick 0 (the state
 *   of an On/Off controller at the time the scene is read at) is the new one; when that changes the
 *   controller's animation at other times (the toggles of an On/Off controller, a key of a float
 *   controller), a note says so. A float controller with keys in a file saved at another time than tick
 *   0, whose value there the file stores, is not written (CControlKeyFramerBase::keysWritableAtFileTime);
 * - the shader type with every flag derived from it, constant or driven by an On/Off controller
 *   (the parameters keep what the exporter reads for the latter, see NLMTL::shaderTypeChanges);
 * - the material name;
 * - per texture slot: clearing it; the texmap in place when only this slot uses it (the maps of the
 *   material's own Standard delegate aside, which show the same material): name, bitmap path, the
 *   eight file names of a NeL Multi Bitmap, placement values, wrap flags, map channel, crop, the keys
 *   of Linear Float placement controllers; otherwise the slot is pointed at a texmap the file
 *   already holds with exactly the new values;
 * - the Standard delegate, for what the script mirrors into it: two-sided, opacity, ambient,
 *   diffuse, specular, specular level, glossiness, self illumination colour, amount and "use
 *   colour", when those are constants, and its diffuse map when texture slot 1 is pointed at another
 *   texmap or cleared. Delegate values it cannot write are notes, not failures: the exporter reads
 *   the NeL blocks.
 *
 * Everything else is refused with the reason: a texmap of another kind or a new texmap in a slot,
 * a value made animated or constant, keys added to a controller without keys, structural edits,
 * files a save would not reproduce, materials whose stored definition does not match their blocks
 * or the exporter's ids.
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
#include "../../pipeline_max/scene_referrers.h"

namespace PIPELINE {
namespace MAX {
class CSceneClass;
class CSceneClassContainer;
class CMaxDocument;
namespace BUILTIN {
class CReferenceMaker;
class CParamBlock2;
class CNelMaterial;
class CStdMat2;
class CBitmapTex;
}
}
}

namespace NLMTLDOC {

/// What a write says besides its problems, a line each: in Warnings what the edit changed or left that has to be looked at (a
/// controller that drives the value, a path the file also keeps in a shorter form), in Information how the parts the export does
/// not read were kept (the Standard material under a NeL Material, the material library)
struct SWriteNotes
{
	std::vector<std::string> Warnings;
	std::vector<std::string> Information;
};

/// Field by field through the catalogue (every parameter and texmap field, the tracks, the name,
/// the kind, the script version and the notes): one line per difference between the parameters
/// read from a file and the ones of a document, empty when they are equal.
std::vector<std::string> paramDifferences(const NLMTL::CMaterialParams &file, const NLMTL::CMaterialParams &document);

class CMaxMaterialWriter
{
public:
	/// Over a loaded document (its scene and Config); reads the reference graph once. The writer
	/// must not outlive the document's parse (a save of the document parses it again).
	explicit CMaxMaterialWriter(PIPELINE::MAX::CMaxDocument &document);
	~CMaxMaterialWriter();

	// -----------------------------------------------------------------------------------------
	// What can be written, before any edit (independent of the values)

	/// The file as a whole (whether a save reproduces it, see PIPELINE::MAX::CMaxDocument::isWritable).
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
	/// On a file read again after a save: what the copies of the Bitmaps of its texture slots that the Standard material
	/// under the NeL Material shows do not read back with, of the file and the crop that a save from before to after
	/// writes into them (the extraction of the parameters does not read the copies). Empty when they read back as
	/// written.
	std::vector<std::string> copyDifferences(uint32 index, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after) const;

	/// Every difference between the file's parameters of the NeL material and after that cannot be
	/// written goes to problems (each names the material and the value). With apply, and no problem,
	/// the differences are written and the material is read back against after (a difference is a
	/// problem then). notes receives what was not kept in step on the Standard delegate. A failed
	/// apply may leave part of the edit in the scene: the document is not to be saved then.
	bool writeMaterial(uint32 index, const NLMTL::CMaterialParams &after, bool apply, std::vector<std::string> &problems,
	    SWriteNotes &notes);
	// -----------------------------------------------------------------------------------------
	// A Standard material edited in place: the values the export reads of it, which are the values
	// the NeL Material script copies into the Standard material under a NeL Material

	/// Whether a parameter of the catalogue is one of those values (2-Sided, the three colors, the
	/// specular level, the glossiness, the opacity, the self-illumination switch, color and amount).
	static bool isStandardValue(NLMTL::TParamId id);
	/// Whether a key is one of the maps the export reads of a Standard material: the enable of texture slot 1
	/// (the Diffuse map) or 2 (the Specular map), a field of the texmap of slot 1, or the enable of the Opacity
	/// map (NLMTL::StandardOpacityMapEnabled).
	static bool isStandardMapKey(const NLMTL::CParamKey &key);
	/// The range the modelling program has for a value of a Standard material, where it is another than
	/// the range of the NeL Material's control of the same parameter (as fractions: the Specular Level
	/// goes to 999 percent there, the Glossiness to 100); false for a value without one.
	static bool standardValueRange(NLMTL::TParamId id, float &minimum, float &maximum);
	/// The values the export's Standard path uses for the values a Standard material does not store as
	/// constants (a controller drives them): what a parameter set shows for those.
	static void standardExportDefaults(NLMTL::CMaterialParams &params);
	/// A Standard material at a storage index that is edited in place: an object of the Standard class
	/// that is not the material under a NeL Material (that one follows its NeL Material), in a file the
	/// edits were checked on, whose blocks and shader no other object uses.
	bool standardWritable(uint32 index, std::string &reason) const;
	/// One of its values: stored as a constant its setter takes (CStdMat2::canSetValue).
	bool standardValueWritable(uint32 index, NLMTL::TParamId id, std::string &reason) const;
	/// One of its maps (isStandardMapKey): the enable of a slot that holds a map, in the layout its setter
	/// writes (CStdMat2::canSetMapEnabled); a field of the Diffuse map's texmap as a field of a texture slot
	/// of a NeL Material is (a Bitmap or NeL Multi Bitmap nothing outside the material uses; any map slot of
	/// the material itself may show it), but none while the Specular map shows the same texmap, and not its
	/// name while the Opacity map does (the document holds what those two show). A map is not put into a
	/// slot, taken out of it or replaced.
	bool standardMapWritable(uint32 index, const NLMTL::CParamKey &key, std::string &reason) const;
	/// The values and the maps as the file stores them, into the parameters of the same meaning; the other
	/// parameters are left as they are, and so is a value that is not stored as a constant.
	bool standardValues(uint32 index, NLMTL::CMaterialParams &params, std::string &err) const;
	/// The values of a Standard material object (of any scene).
	static void readStandardValues(const PIPELINE::MAX::BUILTIN::CStdMat2 *material, NLMTL::CMaterialParams &params);
	/// The maps the export's Standard path reads of a Standard material object (of any scene), as stored: the
	/// Diffuse map into texture slot 1 (the texmap as a texture slot's is read, the enable of the map slot),
	/// the Specular map into texture slot 2 the same way (the export reads of it only that there is one,
	/// enabled), the Opacity map into CMaterialParams::OpacityMap (the same). The class of a map that is no
	/// Bitmap and no NeL Multi Bitmap is the name the file has for it. messages (may be NULL) receives what
	/// the reading finds wrong with the Diffuse map (a Bitmap without a crop Apply switch), after "Diffuse
	/// map: " in a load message.
	static void readStandardMaps(const PIPELINE::MAX::BUILTIN::CStdMat2 *material, NLMTL::CMaterialParams &params,
	    std::vector<std::string> *messages = nullptr);
	/// The values and maps of two parameter sets that differ, by the name the Standard material has for each;
	/// empty when they are the same.
	static std::vector<std::string> standardDifferences(const NLMTL::CMaterialParams &a, const NLMTL::CMaterialParams &b);
	/// The values of a Standard material object set from parameters: those that differ from the stored
	/// ones are written. False with the value and the reason at the first that cannot be.
	static bool setStandardValues(PIPELINE::MAX::BUILTIN::CStdMat2 *material, const NLMTL::CMaterialParams &values, std::string &err);
	/// The maps of a Standard material object of another parse of this writer's file (the scene a view
	/// builds from) set from parameters: the enables that differ from the stored ones, and the fields of
	/// the Diffuse map's texmap that do. What may be written is this writer's to say first
	/// (standardMapWritable): no use by another object is checked here. False with the reason at the
	/// first that cannot be written.
	bool setStandardMaps(PIPELINE::MAX::BUILTIN::CStdMat2 *material, const NLMTL::CMaterialParams &values, std::string &err) const;
	/// Every value and map that differs from the file's and cannot be written goes to problems. With
	/// apply, and no problem, they are written and read back against after (of the Opacity map, whether
	/// there is one and its enable: its name and class are not written). The Ambient map, which the
	/// export does not read, is not written. notes receives what the save note says of a write.
	bool writeStandard(uint32 index, const NLMTL::CMaterialParams &after, bool apply, std::vector<std::string> &problems,
	    SWriteNotes &notes);

	/// Starts a check or a write of a whole document: forgets which texmaps the previous one edited
	/// in place or pointed slots at (a check and the write after it must see the same conflicts).
	void beginPass();
	/// The name of a Multi/Sub-Object (NeL materials take theirs from writeMaterial).
	bool writeName(uint32 index, const std::string &name, bool apply, std::vector<std::string> &problems);

	/// No material (writeNodeMaterial takes the node's material away).
	static const uint32 NoMaterial = 0xffffffff;
	/// Whether the node at a storage index can take the material at another (NoMaterial: none): the node's
	/// own material reference holds it (PIPELINE::MAX::BUILTIN::CNodeImpl::canSetMaterial), not an XRef
	/// object or material, in a file of a Scene version the edits were checked on. reason says why not.
	bool nodeMaterialWritable(uint32 node, uint32 material, std::string &reason) const;
	/// The material of a node: checked, and written with apply (the reference is read back); problems
	/// receives what cannot be written.
	bool writeNodeMaterial(uint32 node, uint32 material, bool apply, std::vector<std::string> &problems);
	/// Whether the scene's material library (the object the scene holds at its reference 1) holds the
	/// object at a storage index among its references; false also for a scene without one
	bool libraryHolds(uint32 material) const;
	/// The name of the material at a storage index, for the notes
	std::string materialName(uint32 material) const;

private:
	CMaxMaterialWriter(const CMaxMaterialWriter &);
	CMaxMaterialWriter &operator=(const CMaxMaterialWriter &);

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

	PIPELINE::MAX::CSceneClass *object(uint32 index) const;
	std::string materialLabel(uint32 index) const;
	/// The one owner each of the objects may have (beside views); false with why naming another use
	bool ownedOnly(const std::vector<std::pair<PIPELINE::MAX::CSceneClass *, PIPELINE::MAX::CSceneClass *>> &objectAndOwner, std::string &why) const;

	bool materialCheck(uint32 index, std::string &reason) const;
	bool materialCheckUncached(uint32 index, std::string &reason) const;
	/// Drop what was read from the objects (after a write)
	void forgetReads();
	SScalar scalar(uint32 index, NLMTL::TParamId id) const;
	bool scalarWritable(uint32 index, NLMTL::TParamId id, std::string &reason) const;
	bool writeScalar(uint32 index, NLMTL::TParamId id, const NLMTL::CParamValue &value, bool apply, std::string &problem, SWriteNotes &notes);
	bool writeDerivedFlags(uint32 index, const NLMTL::CMaterialParams &after, bool apply, std::vector<std::string> &problems, SWriteNotes &notes);
	/// The note for a write at tick 0 into a controller that animates the value at other times too,
	/// empty when it has no keys
	std::string controllerNote(uint32 index, NLMTL::TParamId id, const SScalar &s, bool derived) const;

	/// The texmap of a texture slot of a NeL Material; of a Standard material, the map the export reads
	/// as that slot (slot 0 the Diffuse map, slot 1 the Specular map)
	PIPELINE::MAX::CSceneClass *slotTexmap(uint32 index, uint slot) const;
	/// The NeL material at a storage index, NULL for another object
	PIPELINE::MAX::BUILTIN::CNelMaterial *nelMaterial(uint32 index) const;
	/// The material's Standard delegate (reference 0), NULL when it is none
	PIPELINE::MAX::BUILTIN::CStdMat2 *delegateOf(uint32 index) const;
	/// The Standard material whose maps show the slots of the material: the delegate of a NeL Material, a
	/// Standard material itself
	PIPELINE::MAX::BUILTIN::CStdMat2 *mapsHolder(uint32 index) const;
	/// "material 'Wall', texture slot 1", or for a Standard material "material 'Wall', Diffuse map"
	std::string slotLabel(uint32 index, uint slot) const;
	/// The content of the slot's texmap as the file stores it
	bool slotContent(uint32 index, uint slot, NLMTL::CTextureSlot &content, std::string &reason) const;
	bool writeStandardMaps(uint32 index, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after, bool apply,
	    std::vector<std::string> &problems, SWriteNotes &notes);
	/// The Standard material at a storage index, NULL for an object of another class
	PIPELINE::MAX::BUILTIN::CStdMat2 *standardMaterial(uint32 index) const;
	/// Whether only that slot (and the maps of the material's own Standard delegate) uses the slot's texmap; of
	/// a Standard material itself, any of its own map slots may show it.
	bool slotExclusive(uint32 index, uint slot, std::string &reason) const;
	/// Whether an in-place edit of the slot's texmap changes nothing outside the material: the objects it writes
	/// (the placement and its block and controllers with placement, the bitmap's block and the NeL Multi Bitmap's file
	/// names without) are used by no other object than their owner, another part of the same texmap, or a copy of the
	/// texmap the material's own Standard delegate shows with the same placement (copies receives those, for the
	/// edit to keep them in step).
	bool partsExclusive(uint32 index, uint slot, bool placement, std::vector<PIPELINE::MAX::BUILTIN::CBitmapTex *> &copies,
	    std::string &reason) const;
	bool fieldWritable(uint32 index, uint slot, NLMTL::TTexField field, std::string &reason) const;
	bool writeSlot(uint32 index, uint slot, const NLMTL::CTextureSlot &before, const NLMTL::CTextureSlot &after, bool apply,
	    std::vector<std::string> &problems, SWriteNotes &notes);
	/// track: record the texmap as edited (the writes of a save and their check, not the probes of
	/// the capability queries); notes (may be NULL) receives what the save note says of the write
	bool writeSlotInPlace(uint32 index, uint slot, const NLMTL::CTextureSlot &before, const NLMTL::CTextureSlot &after, bool apply,
	    std::vector<std::string> &problems, bool track, SWriteNotes *notes = nullptr);
	PIPELINE::MAX::CSceneClass *findTexmapWith(const NLMTL::CTextureSlot &content) const;
	const NLMTL::CTextureSlot &texmapContent(PIPELINE::MAX::CSceneClass *texmap) const;
	bool pointSlot(uint32 index, uint slot, PIPELINE::MAX::CSceneClass *texmap, bool apply, std::vector<std::string> &problems,
	    SWriteNotes &notes);
	void writeDelegateValues(uint32 index, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after, bool apply,
	    SWriteNotes &notes);
	/// The maps of the Standard delegate the script mirrors from the texture slots: texture slot 1 into
	/// the diffuse and the ambient map, texture slot 2 into the specular map, each enable from the
	/// slot's bEnableSlot, for an edit that changes the slot's texmap or its enable
	void writeDelegateMaps(uint32 index, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after, bool apply,
	    std::vector<std::string> &problems, SWriteNotes &notes);

	PIPELINE::MAX::CMaxDocument &m_Document;
	PIPELINE::MAX::CSceneClassContainer *m_Container;
	PIPELINE::MAX::CReferrerIndex m_Uses;
	bool m_FileWritable;
	std::string m_FileReason;
	/// Not empty when the file's version is not one the edits were checked on
	std::string m_EditReason;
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
	/// The texmap each (material, texture slot) of the pass is pointed at (NULL: none), for the maps
	/// of its Standard delegate
	std::map<std::pair<uint32, uint>, PIPELINE::MAX::CSceneClass *> m_SlotTargets;
	/// The texmap each (material, texture slot) the pass points elsewhere held before it, to tell the maps of the
	/// Standard delegate that followed it from those it brings in step
	std::map<std::pair<uint32, uint>, PIPELINE::MAX::CSceneClass *> m_SlotBefore;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_MAX_WRITER_H */

/* end of file */
