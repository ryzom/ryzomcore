/**
 * \file param_block_2.h
 * \brief CParamBlock2
 * \date 2012-08-22 08:57GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 * \author Claude Opus 5.5
 * CParamBlock2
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

#ifndef PIPELINE_PARAM_BLOCK_2_H
#define PIPELINE_PARAM_BLOCK_2_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

// NeL includes

// Project includes
#include "reference_target.h"

namespace PIPELINE {
namespace MAX {
struct SScriptBlockDef;
namespace BUILTIN {

/**
 * \brief CParamBlock2
 * \date 2012-08-22 08:57GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 *
 * The Max ParamBlock2 (superclass 0x82). A ParamBlock2 scene object stores a single parameter
 * block: a header chunk 0x0009 = { u32 class index of the object that holds the block (the files of
 * the graphics repository: equal to the class index of its NeL Material in every block of every
 * material; scriptVersion() is the old name of the accessor), u16 blockId, u16 (a mark of the
 * version that saved the file), u16 magic (0x2328 modern / 0x0c1c version 3), u16 paramCount, u32
 * storage index of the object that holds the block }, followed by
 * one parameter record per param. Modern version 4+ uses chunk **0x000e** = { u16 paramId, u16 type,
 * 10 opaque bytes, u8 flagByte, payload }; version 3 uses chunk **0x000a** with the same fields but
 * only 6 opaque bytes (11-byte header before payload). flagByte bit 0x40 (and version 3's 0xc0) =
 * an inline constant value follows. Reference-kind params (MTL/TEXMAP/NODE/REFTARG) and
 * controller-backed params own the PB2's reference slots in record order (version 3 may also store
 * TEXMAP as an inline storage index under 0x40). Tab (array) params (type bit 0x800) carry a
 * u32 count then per-element flag+value.
 *
 * This class keeps the raw chunks authoritative (roundtrip is byte-exact by construction, the
 * overlay-codec discipline shared with CControlKeyFramerBase / CRklPatchObject): parse decodes
 * a typed model over the orphaned chunks WITHOUT moving them, build re-emits them verbatim.
 * On top of that it exposes typed read access to every parameter and an in-place modify API
 * (setFloat/setInt/setBool/setColor rewrite the owning record's payload bytes), the
 * read+modify+save foundation for programmatic .max editing and the standalone NeL material
 * editor.
 */
class CParamBlock2 : public CReferenceTarget
{
public:
	// Low bits of the parameter type word (type & 0x07ff); bit 0x0800 = Tab (array).
	enum TType
	{
		TYPE_FLOAT = 0x0,
		TYPE_INT = 0x1,
		TYPE_RGBA = 0x2,
		TYPE_POINT3 = 0x3,
		TYPE_BOOL = 0x4,
		TYPE_ANGLE = 0x5,
		TYPE_PCNT_FRAC = 0x6,
		TYPE_WORLD = 0x7,
		TYPE_STRING = 0x8,
		TYPE_FILENAME = 0x9,
		TYPE_HSV = 0xa,
		TYPE_COLOR_CHANNEL = 0xb,
		TYPE_TIMEVALUE = 0xc,
		TYPE_RADIOBTN_INDEX = 0xd,
		TYPE_MTL = 0xe,
		TYPE_TEXMAP = 0xf,
		TYPE_BITMAP = 0x10,
		TYPE_NODE = 0x11,
		TYPE_REFTARG = 0x12,
		TYPE_TAB_FLAG = 0x0800
	};

	/// One decoded parameter record (a claimed view over its 0x000e chunk; the chunk stays in
	/// the orphan list and remains the serialization authority).
	struct SParam
	{
		uint16 Id;
		uint16 Type;
		bool HasConstant;   // an inline constant payload was decoded
		bool RefBacked;     // owns a reference slot on the PB2 object
		sint RefSlot;       // reference slot index, -1 when not ref-backed
		bool IsTab;         // Tab (array) parameter

		// Scalar constant payloads by kind (F[0] for float scalars, F[0..2] for color/point3)
		float F[4];
		sint32 I;
		std::string S; // string / filename: the stored 8-bit bytes, without the terminator
		bool StringNull; // string / filename stored as a null string (length -1, no bytes)

		// Tab element values (reference-kind element types put the per-element value — a scene
		// storage index, -1 = none — in TabI; 12-byte element types fill three TabF per element)
		std::vector<sint32> TabI;
		std::vector<float> TabF;
		// STRING / FILENAME tab elements (variable size: flag, sint32 size including the
		// terminator or -1 for a null string, bytes): the bytes without the terminator, and
		// per element whether it was stored null. TabI/TabF stay empty for these.
		std::vector<std::string> TabS;
		std::vector<uint8> TabSNull;
		// Every tab kind: per element the flag byte, and the byte offset of the element's value
		// (after its flag) within Chunk. TabComplete is false when the record ended before the
		// stored element count was reached.
		std::vector<uint8> TabFlags;
		std::vector<uint32> TabOff;
		uint32 TabCount;
		bool TabComplete;

		// Internal: the owning raw chunk (0x000e) and the byte offset of the payload within it,
		// for in-place modification. Not owned (the base container owns the chunk).
		CStorageRaw *Chunk;
		uint PayloadOff;

		SParam()
		    : Id(0)
		    , Type(0)
		    , HasConstant(false)
		    , RefBacked(false)
		    , RefSlot(-1)
		    , IsTab(false)
		    , I(0)
		    , StringNull(false)
		    , TabCount(0)
		    , TabComplete(false)
		    , Chunk(nullptr)
		    , PayloadOff(0)
		{
			F[0] = F[1] = F[2] = F[3] = 0.0f;
		}

		inline uint16 baseType() const { return (uint16)(Type & 0x07ff); }
		static bool typeIsRefKind(uint16 type);
	};

	/// Value kinds of the base types (type & 0x07ff), as the typed setters take them: setFloat,
	/// setInt, setColor, setBool.
	static bool typeIsFloat(uint16 type);
	static bool typeIsInt(uint16 type);
	static bool typeIsColor(uint16 type);
	static bool typeIsBool(uint16 type) { return (type & 0x07ff) == TYPE_BOOL; }
	/// The record type of a parameter type keyword as a scripted plugin definition stores it
	/// ("boolean", "integer", "float", "color", "percent", "texturemap", "string", "filename",
	/// "worldunits", "angle", "point3", "material", "node", "bitmap", "maxobject", each also with
	/// "tab"). False for another keyword.
	static bool typeOfScriptKeyword(const std::string &keyword, uint16 &type);

	CParamBlock2(CScene *scene);
	virtual ~CParamBlock2() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const char *InternalNameUnknown;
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

	//! \name Typed read access (valid between parse and clean/disown)
	//@{
	/// True when a 0x0009 header chunk was found.
	inline bool hasHeader() const { return m_HasHeader; }
	inline uint32 scriptVersion() const { return m_ScriptVersion; }
	/// The class index and the storage index of the object that holds the block, as the header stores them
	inline uint32 ownerClassIndex() const { return m_ScriptVersion; }
	inline uint32 ownerStorageIndex() const { return m_OwnerStorageIndex; }
	inline uint16 blockId() const { return m_BlockId; }
	/// Parameter count declared in the header (may exceed the number of stored records — Max
	/// only writes records for parameters that carry a value or a reference).
	inline uint16 declaredParamCount() const { return m_ParamCount; }
	/// Decoded parameter records, in file order.
	inline const std::vector<SParam> &params() const { return m_Params; }
	/// Find a parameter by id, NULL when absent.
	const SParam *findParam(uint16 id) const;

	bool getFloat(uint16 id, float &out) const;
	bool getInt(uint16 id, sint32 &out) const;
	bool getBool(uint16 id, bool &out) const;
	bool getColor(uint16 id, float out[3]) const;
	/// A string or file name constant as stored: the 8-bit characters, without the terminator.
	bool getString(uint16 id, std::string &out) const;
	/// The text of a string or file name constant, as UTF-8: the stored 8-bit characters read as
	/// Windows-1252 (stored_text.h). False as getString.
	bool getText(uint16 id, std::string &utf8) const;
	/// The text of element \a index of a string or file name tab, the same way; false when the
	/// parameter or the element is not there.
	bool tabText(uint16 id, uint index, std::string &utf8) const;

	/// Value at the time of the file — like getFloat/getColor, but a ParamBlock2 parameter may be
	/// an inline constant OR controller-backed (animated). These return the inline constant when
	/// present, and otherwise resolve the parameter's reference slot to its keyframe controller and
	/// evaluate it at the time of the file (the value the exporter/editor actually wants: the export
	/// plugin evaluates the scene there). Only float parameters (Bezier Float
	/// controller) and point3/color parameters carried by a pos-kind controller resolve; a color
	/// backed by an untyped Point3 controller falls through to false. See
	/// CControlKeyFramerBase::floatValue / posValue, which throw EValueAtTime where the file does
	/// not give the value.
	bool getFloatAtFileTime(uint16 id, float &out) const;
	bool getColorAtFileTime(uint16 id, float out[3]) const;

	/// The scene object referenced by a ref-backed parameter (texmap/material/node), NULL when
	/// absent. Resolves through the PB2 object's own reference slots.
	CReferenceMaker *refValue(const SParam &param) const;
	CReferenceMaker *refValue(uint16 id) const;
	/// The scene object element \a index of a reference-kind tab parameter stores (an inline scene
	/// storage index); NULL for -1, an index the scene does not hold, an element that is not decoded
	/// or a parameter of another kind.
	CSceneClass *tabReference(uint16 id, uint index) const;

	/// The ParamBlock2 references of an object that hold a declared parameter count or a record,
	/// in reference order: the blocks a reader that takes them by position finds.
	static void positionalBlocks(const CReferenceMaker *obj, std::vector<CParamBlock2 *> &out);
	/// The first positional block of an object with a header and that block id, NULL when none.
	static CParamBlock2 *positionalBlockById(const CReferenceMaker *obj, uint16 blockId);
	//@}

	//! \name In-place modify (rewrites the owning record's payload bytes; returns false on a
	//! type mismatch or an unsupported/absent parameter, and when canWrite refuses). The chunk stays
	//! byte-exact for every unmodified parameter.
	//@{
	/// Whether the record of a parameter can be written: the scene is of a version whose layouts the
	/// edits were checked on (CSceneClass::layoutVersionKnown), and the record is in the form its setter
	/// writes, so an edit changes the value and nothing the reader passed over: a value of exactly its
	/// size after the record header (4 bytes, 12 for a colour or point); a string as { u32 length with
	/// the terminator, the characters without NUL, one NUL } or the null form { 0xffffffff }, and nothing
	/// after either; a tab read to the end of its record, each string element in the same form. False
	/// with the reason, which names the parameter and the block, otherwise.
	bool canWrite(uint16 id, std::string &why) const;
	bool setFloat(uint16 id, float v);
	bool setInt(uint16 id, sint32 v);
	bool setBool(uint16 id, bool v);
	bool setColor(uint16 id, const float c[3]);

	/// STRING / FILENAME constant. The stored form is { u32 length including the terminator,
	/// bytes, 0 }. The bytes are 8-bit characters of a code page, which is taken to be
	/// Windows-1252 (stored_text.h): the text is written in that form, and a character it cannot
	/// hold is written as the replacement character, counted in \a replaced when given (the caller
	/// then shows the text as stored, getText, and says so). A text with a NUL is refused with err
	/// set. An empty string keeps the null form (length -1) when the parameter was stored null.
	/// The record grows or shrinks; its header bytes are kept.
	bool setString(uint16 id, const std::string &utf8, std::string &err, uint *replaced = NULL);
	/// Write the stored bytes as getString returned them (and the null form when \a null), for
	/// restoring a value read from the same file. Refuses an embedded NUL, and a record canWrite
	/// refuses.
	bool setStringRaw(uint16 id, const std::string &bytes, bool null, std::string &err);

	/// Fixed-size tab elements, written in place (the element must be stored as an inline
	/// constant, flag 0x40). BOOL tabs take 0/1, reference kinds (TEXMAP/MTL/NODE/REFTARG tabs,
	/// stored as raw scene storage indices) take a storage index of an object of the scene, or -1
	/// for none.
	bool setTabBool(uint16 id, uint index, bool v);
	bool setTabInt(uint16 id, uint index, sint32 v);
	bool setTabFloat(uint16 id, uint index, float v);
	bool setTabColor(uint16 id, uint index, const float c[3]);
	bool setTabRefIndex(uint16 id, uint index, sint32 storageIndex);
	//@}

	//! \name A new block
	//@{
	/// The content of a new block of an object of a scripted class, as CSceneClassContainer::appendObject
	/// takes it, built from the block's definition as the file stores it (CConfig): the reference chunk when
	/// the block has parameters that are references (the pairs form, with the chunks of the reference state
	/// that go with it), the empty chunk 0x0007, the header, one record per parameter of the definition in its
	/// order, the chunk 0x000c. A record is the id (the position of the parameter), the type of its "type"
	/// keyword, ten bytes that follow from the parameter (0, the word 1, the word 0x80 with 0x02 for a
	/// parameter the script gives a default, 0; a texture: 0, 0, 0x81, 0), the flag byte (0xc0, a texture
	/// 0x40) and the value: the default of the definition (a color divided by 255, as a record stores it),
	/// zero without one. Proven on the nine blocks of the NeL Material: every block of every material of
	/// the graphics repository whose values are constants is these bytes with its values in them
	/// (pipeline_max_corpus_test --mtl-convert-test).
	/// \a ownerClassIndex and \a ownerStorageIndex are the class and the storage index of the object that
	/// will hold the block, \a state the second value of the chunk 0x000c (a state the modelling program
	/// keeps per block: 1 on every block of a NeL Material of the repository but the textures block, 0 there),
	/// \a references one storage index per parameter that is a reference, in the order of the parameters, -1
	/// for none (empty: none at all), \a wideHeaders the width of the chunk headers, which is the file's
	/// (storage_bytes.h).
	/// Returns false with why for a scene version the layout is not known for, and for a definition the
	/// records were not proven on: a parameter of another type than boolean, integer, float, percent, color or
	/// texturemap, a tab, a keyword other than "type", "default" and "ui", a default of a kind its type
	/// does not take.
	static bool buildContent(const SScriptBlockDef &block, uint16 sceneVersion, bool wideHeaders, uint32 ownerClassIndex, uint32 ownerStorageIndex, uint32 state,
	    const std::vector<sint32> &references, std::vector<uint8> &content, std::string &why);
	//@}

	/// The 0x0003 container that immediately follows a TYPE_BITMAP record (the PBBitmap value),
	/// NULL when the parameter is absent, not a bitmap, or not followed by a container.
	CStorageContainer *bitmapContainer(uint16 id) const;

	/// Write-direction self-check: re-encode every fixed-size scalar/color parameter, every
	/// string, and every element of a completely decoded tab from its decoded value and verify
	/// the bytes match the stored payload (proves the modify paths reproduce the original
	/// layout). Returns false and fills err on the first mismatch.
	bool selfTestReencode(std::string &err) const;

protected:
	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	void decodeModel();
	SParam *findParamMutable(uint16 id);
	SParam *findTabElement(uint16 id, uint index, uint elemSize);
	bool writeStringPayload(SParam &p, const std::string &bytes, bool null);
	/// The record form canWrite requires, for a parameter of this block
	bool recordCanonical(const SParam &p, std::string &why) const;
	/// "parameter <id> (type 0x..) of block <id>", for the reasons
	std::string paramLabel(const SParam &p) const;

	bool m_HasHeader;
	uint32 m_ScriptVersion;
	uint16 m_BlockId;
	uint16 m_ParamCount;
	uint32 m_OwnerStorageIndex;
	std::vector<SParam> m_Params;

}; /* class CParamBlock2 */

typedef CSceneClassDesc<CParamBlock2> CParamBlock2ClassDesc;
extern const CParamBlock2ClassDesc ParamBlock2ClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_PARAM_BLOCK_2_H */

/* end of file */
