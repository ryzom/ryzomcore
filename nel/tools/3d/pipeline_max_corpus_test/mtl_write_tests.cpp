/**
 * \file mtl_write_tests.cpp
 * \brief --mtl-null-save and --mtl-edit-test: the document save helper and the material edit
 * helpers on a scratch copy of a .max file.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Every save goes through PIPELINE::MAX::CMaxDocument (temporary file, verify, replace), whose saves
 * write the saver records a tool writes (PIPELINE::MAX::stampToolSave): what a save writes is
 * compared with the source as a tool's save writes it, the source with the same step applied in
 * memory (tool_save_compare.h). A null save must be identical to it, every stream byte for byte, in
 * order, and the class id. The edit test makes one edit of each kind the file offers, saves,
 * reloads, reads the new value back, checks that every stream but Scene is identical to it and that
 * the Scene differs from the source's only in the chunks the edit is about (a chunk tree
 * comparison of the two Scene streams), then edits the value back, saves again and requires every
 * stream identical to it.
 */

/*
 * Copyright (C) 2026  by authors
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

#include <nel/misc/types_nl.h>
#include "mtl_tests.h"

#include <cstring>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/storage_object.h"
#include "../pipeline_max/stored_text.h"
#include "../pipeline_max/config.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/builtin/mtl_base.h"
#include "../pipeline_max/builtin/param_block.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/max_document.h"
#include "../pipeline_max/builtin/bitmap_tex.h"
#include "../pipeline_max/builtin/std_uv_gen.h"
#include "../pipeline_max/builtin/control_on_off.h"
#include "../pipeline_max/builtin/nel_mtl.h"
#include "../pipeline_max/tool_save_compare.h"

namespace TOOLSAVE = PIPELINE::MAX::TOOLSAVE;

#ifdef NL_OS_WINDOWS
#include <process.h>
#define PMWT_GETPID _getpid
#else
#include <unistd.h>
#define PMWT_GETPID getpid
#endif

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

typedef std::vector<std::pair<uint16, uint> > TChunkPath; // (chunk id, position) from the Scene root

std::string pathText(const TChunkPath &p)
{
	std::string s;
	for (size_t i = 0; i < p.size(); ++i)
	{
		s += NLMISC::toString("%s0x%x[%u]", i ? "/" : "", (uint32)p[i].first, p[i].second);
	}
	return s;
}

// Chunk tree comparison: the paths of every leaf that differs, and of every container whose
// child list differs in length or ids.
void diffTrees(const CStorageContainer &a, const CStorageContainer &b, TChunkPath &path, std::vector<TChunkPath> &out)
{
	const CStorageContainer::TStorageObjectContainer &ca = a.chunks();
	const CStorageContainer::TStorageObjectContainer &cb = b.chunks();
	if (ca.size() != cb.size())
	{
		out.push_back(path);
		return;
	}
	CStorageContainer::TStorageObjectConstIt ia = ca.begin(), ib = cb.begin();
	for (uint i = 0; ia != ca.end(); ++ia, ++ib, ++i)
	{
		path.push_back(std::make_pair(ia->first, i));
		if (ia->first != ib->first) out.push_back(path);
		else
		{
			const CStorageContainer *sa = dynamic_cast<const CStorageContainer *>(ia->second);
			const CStorageContainer *sb = dynamic_cast<const CStorageContainer *>(ib->second);
			const CStorageRaw *ra = dynamic_cast<const CStorageRaw *>(ia->second);
			const CStorageRaw *rb = dynamic_cast<const CStorageRaw *>(ib->second);
			if (sa && sb) diffTrees(*sa, *sb, path, out);
			else if (ra && rb)
			{
				if (ra->Value != rb->Value) out.push_back(path);
			}
			else out.push_back(path);
		}
		path.pop_back();
	}
}

bool sceneDiff(const std::vector<uint8> &a, const std::vector<uint8> &b, std::vector<TChunkPath> &out, std::string &err)
{
	CStorageContainer ta, tb;
	try
	{
		{
			CStorageStream s(a);
			ta.serial(s);
		}
		{
			CStorageStream s(b);
			tb.serial(s);
		}
	}
	catch (const std::exception &e)
	{
		err = std::string("scene chunk read: ") + e.what();
		return false;
	}
	TChunkPath path;
	diffTrees(ta, tb, path, out);
	return true;
}

using TOOLSAVE::findStream;
using TOOLSAVE::SFileStreams;

/// One edit kind: find a target in a loaded document, edit, check the reloaded value, edit back.
class IEditKind
{
public:
	virtual ~IEditKind() { }
	virtual const char *name() const = 0;
	/// Find a target and remember it by storage index; false when the file has none.
	virtual bool find(CMaxDocument &doc) = 0;
	/// Apply the edit (forward) or restore the original value (back).
	virtual bool apply(CMaxDocument &doc, bool forward, std::string &err) = 0;
	/// Check the reloaded document holds the forward value.
	virtual bool check(CMaxDocument &doc, std::string &err) = 0;
	/// The target found takes no edit in this file: its keys are kept as the time the file was saved at holds them
	/// (a file saved away from frame 0), which why says. False for the kinds that edit no keys.
	virtual bool lockedAtFileTime(CMaxDocument &doc, std::string &why)
	{
		(void)doc;
		(void)why;
		return false;
	}
	/// Storage indices of the objects whose chunks the edit may change, and the chunk ids the
	/// differing leaves may have.
	std::set<uint32> Objects;
	std::set<uint16> Leaves;
	/// The edit may add or remove chunks of the objects (their chunk lists change length)
	bool Structural;
	std::string Detail;
	IEditKind()
	    : Structural(false)
	{
	}
};

CSceneClass *object(CMaxDocument &doc, uint32 index)
{
	return doc.scene()->container()->getByStorageIndex(index);
}

uint32 indexOf(CMaxDocument &doc, const CSceneClass *sc)
{
	uint32 i = 0xffffffff;
	doc.scene()->container()->findStorageIndex(sc, i);
	return i;
}

bool nelDef(CMaxDocument &doc, SScriptClassDef &def)
{
	std::string err;
	return doc.config() && CNelMaterial::definition(*doc.config(), def, err);
}

// --- name -----------------------------------------------------------------------------------
// " édité" (UTF-8), so the UTF-16 encoding of a non-ASCII name is exercised
const char *s_NameSuffix = " \xc3\xa9"
                           "dit\xc3\xa9";

class CEditName : public IEditKind
{
public:
	uint32 m_Index;
	std::string m_Old;
	virtual const char *name() const { return "name"; }
	virtual bool find(CMaxDocument &doc)
	{
		CSceneClassContainer *c = doc.scene()->container();
		// A NeL material (bare name chunk) first, else any named material or texmap.
		for (int pass = 0; pass < 2; ++pass)
			for (uint32 i = 0; i < c->storageObjectCount(); ++i)
			{
				CMtlBase *mb = dynamic_cast<CMtlBase *>(c->getByStorageIndex(i));
				if (!mb || !mb->hasName() || mb->name().empty()) continue;
				if (pass == 0 && !dynamic_cast<CNelMaterial *>(mb)) continue;
				m_Index = i;
				m_Old = mb->name();
				Objects.insert(i);
				Leaves.insert(0x4001);
				Detail = mb->nameIsBare() ? "bare" : "nested";
				return true;
			}
		return false;
	}
	virtual bool apply(CMaxDocument &doc, bool forward, std::string &err)
	{
		CMtlBase *mb = dynamic_cast<CMtlBase *>(object(doc, m_Index));
		return mb && mb->setName(forward ? m_Old + s_NameSuffix : m_Old, err);
	}
	virtual bool check(CMaxDocument &doc, std::string &err)
	{
		CMtlBase *mb = dynamic_cast<CMtlBase *>(object(doc, m_Index));
		if (mb && mb->name() == m_Old + s_NameSuffix) return true;
		err = "name reads back as '" + (mb ? mb->name() : std::string("?")) + "'";
		return false;
	}
};

// --- string ---------------------------------------------------------------------------------
class CEditString : public IEditKind
{
public:
	uint32 m_Index;
	uint16 m_Id;
	std::string m_Old;
	bool m_OldNull;
	std::string m_New;
	virtual const char *name() const { return "string"; }
	virtual bool find(CMaxDocument &doc)
	{
		CSceneClassContainer *c = doc.scene()->container();
		// Prefer a texture file name of a NeL Multi Bitmap (the strings the editor writes).
		for (int pass = 0; pass < 2; ++pass)
			for (uint32 i = 0; i < c->storageObjectCount(); ++i)
			{
				CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(c->getByStorageIndex(i));
				if (!pb2) continue;
				for (size_t k = 0; k < pb2->params().size(); ++k)
				{
					const CParamBlock2::SParam &p = pb2->params()[k];
					if (p.IsTab || !p.HasConstant || !p.Chunk || p.PayloadOff == 0) continue;
					if (p.baseType() != CParamBlock2::TYPE_STRING && p.baseType() != CParamBlock2::TYPE_FILENAME) continue;
					if (pass == 0 && p.S.empty()) continue;
					if (p.S.find('\0') != std::string::npos) continue;
					m_Index = i;
					m_Id = p.Id;
					m_Old = p.S;
					m_OldNull = p.StringNull;
					m_New = p.S.empty() ? std::string("R:\\graphics\\edit_test.tga") : PIPELINE::MAX::storedTextToUtf8(p.S) + "_edit";
					Objects.insert(i);
					Leaves.insert(p.Chunk->Value.size() >= 15 ? 0x000e : 0x000a);
					Leaves.insert(0x000e);
					Leaves.insert(0x000a);
					Detail = p.StringNull ? "null" : (p.S.empty() ? "empty" : "text");
					return true;
				}
			}
		return false;
	}
	virtual bool apply(CMaxDocument &doc, bool forward, std::string &err)
	{
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(object(doc, m_Index));
		if (!pb2) return false;
		if (forward)
		{
			// A text outside ASCII is stored as Windows-1252, and a character that code page cannot
			// hold as the replacement character, which the write counts.
			uint replaced = 0;
			if (!pb2->setString(m_Id, "caf\xc3\xa9\xc5\x82", err, &replaced)) return false;
			std::string bytes, text;
			pb2->getString(m_Id, bytes);
			pb2->getText(m_Id, text);
			if (replaced != 1 || bytes != "caf\xe9_" || text != "caf\xc3\xa9_")
			{
				err = "a text outside ASCII was not stored as Windows-1252 with one replacement";
				return false;
			}
			return pb2->setString(m_Id, m_New, err);
		}
		return pb2->setStringRaw(m_Id, m_Old, m_OldNull, err);
	}
	virtual bool check(CMaxDocument &doc, std::string &err)
	{
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(object(doc, m_Index));
		std::string s;
		if (pb2 && pb2->getText(m_Id, s) && s == m_New) return true;
		err = "string reads back as '" + s + "'";
		return false;
	}
};

// --- bitmap path ----------------------------------------------------------------------------
class CEditBitmapPath : public IEditKind
{
public:
	uint32 m_Index;
	uint32 m_Block;
	std::string m_Old;
	std::string m_New;
	bool m_Has16;
	std::string m_Old16;
	bool m_Old16Null;
	virtual const char *name() const { return "bitmap-path"; }
	virtual bool find(CMaxDocument &doc)
	{
		CSceneClassContainer *c = doc.scene()->container();
		for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		{
			CBitmapTex *sc = dynamic_cast<CBitmapTex *>(c->getByStorageIndex(i));
			std::string why;
			if (!sc || sc->pathLayout(why) != CBitmapTex::PathInline) continue;
			std::string err;
			if (!sc->path(m_Old, err)) continue;
			bool ascii = true;
			for (size_t k = 0; k < m_Old.size(); ++k)
				if ((uint8)m_Old[k] >= 0x80) ascii = false;
			if (!ascii) continue;
			m_Index = i;
			CParamBlock2 *pb2 = sc->paramsBlock();
			m_Block = indexOf(doc, pb2);
			const CParamBlock2::SParam *p16 = pb2->findParam(16);
			m_Has16 = p16 && p16->HasConstant && p16->PayloadOff;
			if (m_Has16)
			{
				m_Old16 = p16->S;
				m_Old16Null = p16->StringNull;
			}
			std::string stem = NLMISC::CFile::getFilenameWithoutExtension(m_Old);
			std::string ext = NLMISC::CFile::getExtension(m_Old);
			std::string dir = NLMISC::CFile::getPath(m_Old);
			m_New = dir + stem + "_edit" + (ext.empty() ? std::string() : "." + ext);
			if (m_Old.empty()) m_New = "R:\\graphics\\edit_test.tga";
			Objects.insert(m_Block);
			Leaves.insert(0x1230);
			Leaves.insert(0x000e);
			Detail = m_Has16 ? (NLMISC::nlstricmp(m_Old16, m_Old) == 0 ? "param16-follows" : "param16-kept") : "no-param16";
			return true;
		}
		return false;
	}
	virtual bool apply(CMaxDocument &doc, bool forward, std::string &err)
	{
		CBitmapTex *sc = dynamic_cast<CBitmapTex *>(object(doc, m_Index));
		if (!sc || !sc->setPath(forward ? m_New : m_Old, err)) return false;
		if (!forward && m_Has16)
		{
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(object(doc, m_Block));
			return pb2 && pb2->setStringRaw(16, m_Old16, m_Old16Null, err);
		}
		return true;
	}
	virtual bool check(CMaxDocument &doc, std::string &err)
	{
		std::string p;
		CBitmapTex *bt = dynamic_cast<CBitmapTex *>(object(doc, m_Index));
		if (!bt || !bt->path(p, err)) return false;
		if (p != m_New)
		{
			err = "path reads back as '" + p + "'";
			return false;
		}
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(object(doc, m_Block));
		std::string s16;
		if (m_Has16 && !m_Old16Null && NLMISC::nlstricmp(m_Old16, m_Old) == 0 && !m_Old16.empty())
		{
			if (!pb2->getString(16, s16) || s16 != m_New)
			{
				err = "legacy file name did not follow: '" + s16 + "'";
				return false;
			}
		}
		else if (m_Has16 && (!pb2->getString(16, s16) || s16 != m_Old16))
		{
			err = "legacy file name changed";
			return false;
		}
		return true;
	}
};

// --- texture reference ----------------------------------------------------------------------
class CEditTexture : public IEditKind
{
public:
	uint32 m_Index;
	uint m_Slot;
	uint32 m_Texmap;
	SScriptClassDef m_Def;
	virtual const char *name() const { return "texture-reference"; }
	virtual bool find(CMaxDocument &doc)
	{
		if (!nelDef(doc, m_Def)) return false;
		CSceneClassContainer *c = doc.scene()->container();
		for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		{
			CNelMaterial *mtl = dynamic_cast<CNelMaterial *>(c->getByStorageIndex(i));
			if (!mtl) continue;
			std::string err;
			CReferenceMaker *t1 = mtl->texture(m_Def, 0, err);
			if (!t1) continue;
			for (uint s = 1; s < 8; ++s)
			{
				err.clear();
				if (mtl->texture(m_Def, s, err) || !err.empty()) continue;
				m_Index = i;
				m_Slot = s;
				m_Texmap = indexOf(doc, dynamic_cast<CSceneClass *>(t1));
				CParamBlock2 *pb2;
				uint16 id;
				mtl->findParam(m_Def, "tTexture_1", pb2, id, err);
				Objects.insert(indexOf(doc, pb2));
				Leaves.insert(0x2034);
				Leaves.insert(0x2035);
				Detail = pb2->referencesAsMap() ? "map" : "array";
				return true;
			}
		}
		return false;
	}
	virtual bool apply(CMaxDocument &doc, bool forward, std::string &err)
	{
		CNelMaterial *mtl = dynamic_cast<CNelMaterial *>(object(doc, m_Index));
		CReferenceMaker *t = forward ? dynamic_cast<CReferenceMaker *>(object(doc, m_Texmap)) : nullptr;
		if (!mtl)
		{
			err = "not a NeL material";
			return false;
		}
		if (forward)
		{
			// A non-texmap must be refused.
			std::string e2;
			if (mtl->setTexture(m_Def, m_Slot, mtl, e2))
			{
				err = "a material was accepted as a texmap";
				return false;
			}
		}
		return mtl->setTexture(m_Def, m_Slot, t, err);
	}
	virtual bool check(CMaxDocument &doc, std::string &err)
	{
		SScriptClassDef def;
		if (!nelDef(doc, def))
		{
			err = "no definition after reload";
			return false;
		}
		CNelMaterial *mtl = dynamic_cast<CNelMaterial *>(object(doc, m_Index));
		CReferenceMaker *t = mtl ? mtl->texture(def, m_Slot, err) : nullptr;
		if (t && indexOf(doc, dynamic_cast<CSceneClass *>(t)) == m_Texmap) return true;
		if (err.empty()) err = "slot does not reference the texmap";
		return false;
	}
};

// --- placement ------------------------------------------------------------------------------
class CEditPlacement : public IEditKind
{
public:
	uint32 m_Index;
	float m_OldOffset;
	bool m_OldU, m_OldV;
	sint32 m_OldChannel;
	virtual const char *name() const { return "placement"; }
	virtual bool find(CMaxDocument &doc)
	{
		CSceneClassContainer *c = doc.scene()->container();
		for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		{
			CStdUVGen *pl = dynamic_cast<CStdUVGen *>(c->getByStorageIndex(i));
			if (!pl || !pl->valid() || pl->isAnimated(CStdUVGen::UOffset) || !pl->value(CStdUVGen::UOffset, m_OldOffset)) continue;
			if (!pl->mapChannel(m_OldChannel)) continue;
			m_OldU = pl->wrapU();
			m_OldV = pl->wrapV();
			m_Index = i;
			Objects.insert(i);
			Objects.insert(indexOf(doc, pl->getReference(0)));
			Leaves.insert(0x9002);
			Leaves.insert(0x900b);
			Leaves.insert(0x0100);
			return true;
		}
		return false;
	}
	virtual bool apply(CMaxDocument &doc, bool forward, std::string &err)
	{
		CStdUVGen *pl = dynamic_cast<CStdUVGen *>(object(doc, m_Index));
		if (!pl)
		{
			err = "not a placement";
			return false;
		}
		if (forward)
			return pl->setValue(CStdUVGen::UOffset, m_OldOffset + 0.25f, err) && pl->setWrap(!m_OldU, m_OldV, err) && pl->setMapChannel(m_OldChannel + 1, err);
		return pl->setValue(CStdUVGen::UOffset, m_OldOffset, err) && pl->setWrap(m_OldU, m_OldV, err) && pl->setMapChannel(m_OldChannel, err);
	}
	virtual bool check(CMaxDocument &doc, std::string &err)
	{
		CStdUVGen *pl = dynamic_cast<CStdUVGen *>(object(doc, m_Index));
		float v = 0;
		sint32 ch = 0;
		if (pl && pl->value(CStdUVGen::UOffset, v) && v == m_OldOffset + 0.25f && pl->wrapU() == !m_OldU && pl->wrapV() == m_OldV
		    && pl->mapChannel(ch) && ch == m_OldChannel + 1)
			return true;
		err = "placement values do not read back";
		return false;
	}
};

// --- keys: Linear Float (key count change), Bezier Float (value and time) -------------------
class CEditLinearKeys : public IEditKind
{
public:
	uint32 m_Index;
	std::vector<CStorageLinFloatKey> m_Old;
	std::vector<sint32> m_NewTimes;
	std::vector<float> m_NewValues;
	virtual const char *name() const { return "keys-linear-float"; }
	virtual bool find(CMaxDocument &doc)
	{
		CSceneClassContainer *c = doc.scene()->container();
		for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		{
			CControlFloatLinear *kf = dynamic_cast<CControlFloatLinear *>(c->getByStorageIndex(i));
			if (!kf || kf->keyCount() < 2) continue;
			m_Index = i;
			m_Old.assign(kf->keys(), kf->keys() + kf->keyCount());
			for (size_t k = 0; k < m_Old.size(); ++k)
			{
				m_NewTimes.push_back(m_Old[k].Time);
				m_NewValues.push_back(m_Old[k].Val + 0.5f);
			}
			m_NewTimes.push_back(m_Old.back().Time + 160);
			m_NewValues.push_back(m_Old.back().Val);
			Objects.insert(i);
			Leaves.insert(0x2511);
			Leaves.insert(0x3003);
			Detail = NLMISC::toString((uint32)m_Old.size()) + "+1 keys";
			return true;
		}
		return false;
	}
	virtual bool lockedAtFileTime(CMaxDocument &doc, std::string &why)
	{
		CControlFloatLinear *kf = dynamic_cast<CControlFloatLinear *>(object(doc, m_Index));
		return kf && !kf->keysWritableAtFileTime(why);
	}
	virtual bool apply(CMaxDocument &doc, bool forward, std::string &err)
	{
		CControlFloatLinear *kf = dynamic_cast<CControlFloatLinear *>(object(doc, m_Index));
		if (!kf) return false;
		if (forward)
		{
			std::vector<sint32> bad(m_NewTimes);
			std::swap(bad[0], bad[1]);
			std::string e2;
			if (kf->setKeys(bad, m_NewValues, e2))
			{
				err = "unordered key times were accepted";
				return false;
			}
			return kf->setKeys(m_NewTimes, m_NewValues, err);
		}
		return kf->setKeys(m_Old, err);
	}
	virtual bool check(CMaxDocument &doc, std::string &err)
	{
		CControlFloatLinear *kf = dynamic_cast<CControlFloatLinear *>(object(doc, m_Index));
		sint32 rs, re;
		if (!kf || kf->keyCount() != m_NewTimes.size() || !kf->range(rs, re) || rs != m_NewTimes.front() || re != m_NewTimes.back())
		{
			err = "key count or range does not read back";
			return false;
		}
		for (size_t k = 0; k < m_NewTimes.size(); ++k)
		{
			uint32 wantFlags = m_Old[k < m_Old.size() ? k : m_Old.size() - 1].Flags & ~(uint32)0xf;
			if (k < m_Old.size()) wantFlags = m_Old[k].Flags;
			if (kf->keys()[k].Time != m_NewTimes[k] || kf->keys()[k].Val != m_NewValues[k] || kf->keys()[k].Flags != wantFlags)
			{
				err = "key " + NLMISC::toString((uint32)k) + " does not read back";
				return false;
			}
		}
		return true;
	}
};

class CEditBezierKeys : public IEditKind
{
public:
	uint32 m_Index;
	CStorageBezFloatKey m_Old0;
	sint32 m_NewTime;
	virtual const char *name() const { return "keys-bezier-float"; }
	virtual bool find(CMaxDocument &doc)
	{
		CSceneClassContainer *c = doc.scene()->container();
		for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		{
			CControlFloatBezier *kf = dynamic_cast<CControlFloatBezier *>(c->getByStorageIndex(i));
			if (!kf || kf->keyCount() < 2) continue;
			if (kf->keys()[1].Time - kf->keys()[0].Time < 2) continue;
			m_Index = i;
			m_Old0 = kf->keys()[0];
			m_NewTime = m_Old0.Time + 1;
			Objects.insert(i);
			Leaves.insert(0x2525);
			Leaves.insert(0x3003);
			return true;
		}
		return false;
	}
	virtual bool lockedAtFileTime(CMaxDocument &doc, std::string &why)
	{
		CControlFloatBezier *kf = dynamic_cast<CControlFloatBezier *>(object(doc, m_Index));
		return kf && !kf->keysWritableAtFileTime(why);
	}
	virtual bool apply(CMaxDocument &doc, bool forward, std::string &err)
	{
		CControlFloatBezier *kf = dynamic_cast<CControlFloatBezier *>(object(doc, m_Index));
		if (!kf) return false;
		if (forward)
		{
			std::string e2;
			if (kf->setKeyTime(0, kf->keys()[1].Time, e2))
			{
				err = "a key moved onto its neighbour";
				return false;
			}
			return kf->setKeyValue(0, m_Old0.Val + 1.0f, err) && kf->setKeyTime(0, m_NewTime, err);
		}
		return kf->setKeyValue(0, m_Old0.Val, err) && kf->setKeyTime(0, m_Old0.Time, err);
	}
	virtual bool check(CMaxDocument &doc, std::string &err)
	{
		CControlFloatBezier *kf = dynamic_cast<CControlFloatBezier *>(object(doc, m_Index));
		sint32 rs, re;
		if (kf && kf->keyCount() >= 2 && kf->keys()[0].Val == m_Old0.Val + 1.0f && kf->keys()[0].Time == m_NewTime
		    && kf->keys()[0].InTan == m_Old0.InTan && kf->keys()[0].OutTan == m_Old0.OutTan && kf->range(rs, re) && rs == m_NewTime)
			return true;
		err = "Bezier key does not read back";
		return false;
	}
};

// --- On/Off controller: initial state and a toggle added (chunk insertion) --------------------
class CEditOnOff : public IEditKind
{
public:
	uint32 m_Index;
	bool m_OldState;
	std::vector<sint32> m_OldTimes;
	std::vector<uint32> m_OldFlags;
	std::vector<sint32> m_NewTimes;
	virtual const char *name() const { return "on-off"; }
	virtual bool find(CMaxDocument &doc)
	{
		CSceneClassContainer *c = doc.scene()->container();
		for (int pass = 0; pass < 2; ++pass)
			for (uint32 i = 0; i < c->storageObjectCount(); ++i)
			{
				COnOffController *oo = dynamic_cast<COnOffController *>(c->getByStorageIndex(i));
				if (!oo || !oo->valid()) continue;
				std::vector<sint32> t = oo->toggleTimes();
				if (pass == 0 && t.empty()) continue; // prefer a keyed one
				m_Index = i;
				m_OldState = oo->initialState();
				m_OldTimes = t;
				m_OldFlags = oo->keyFlags();
				m_NewTimes = t;
				m_NewTimes.push_back(t.empty() ? 160 : t.back() + 160);
				Objects.insert(i);
				Leaves.insert(0x0130);
				Leaves.insert(0x0140);
				Leaves.insert(0x0100);
				Leaves.insert(0x0110);
				Structural = true;
				Detail = NLMISC::toString((uint32)t.size()) + "+1 toggles";
				return true;
			}
		return false;
	}
	virtual bool lockedAtFileTime(CMaxDocument &doc, std::string &why)
	{
		// (the edit adds a toggle: the controller has keys after it)
		COnOffController *oo = dynamic_cast<COnOffController *>(object(doc, m_Index));
		return oo && !oo->keysWritableAtFileTime(true, why);
	}
	virtual bool apply(CMaxDocument &doc, bool forward, std::string &err)
	{
		COnOffController *oo = dynamic_cast<COnOffController *>(object(doc, m_Index));
		if (!oo)
		{
			err = "not an On/Off controller";
			return false;
		}
		if (forward) return oo->setInitialState(!m_OldState, err) && oo->setToggleTimes(m_NewTimes, err);
		// The keys as they were, their flags included
		return oo->setInitialState(m_OldState, err) && oo->setToggleKeys(m_OldTimes, m_OldFlags, err);
	}
	virtual bool check(CMaxDocument &doc, std::string &err)
	{
		COnOffController *oo = dynamic_cast<COnOffController *>(object(doc, m_Index));
		if (oo && oo->valid() && oo->initialState() == !m_OldState && oo->toggleTimes() == m_NewTimes) return true;
		err = "On/Off controller does not read back";
		return false;
	}
};

bool copyToScratch(const std::string &src, const std::string &dst, std::string &err)
{
	NLMISC::CFile::deleteFile(dst);
	if (!NLMISC::CFile::copyFile(dst, src))
	{
		err = "cannot copy " + src + " to " + dst;
		return false;
	}
	return true;
}

// Edit, save, reload, check, compare, edit back, save, compare. toolSave is the source as a tool's save writes it (with
// the saver records a tool writes): the saves are compared with it, the Scene of the edited file by its chunks. A target
// whose keys the time of the file locks (IEditKind::lockedAtFileTime) is refused: the edit must fail with that reason,
// and nothing is saved.
bool runKind(IEditKind &kind, const std::string &maxFile, const std::string &scratch, const SFileStreams &toolSave, bool verbose, std::string &result,
    bool &refused)
{
	refused = false;
	std::string err;
	if (!copyToScratch(maxFile, scratch, err))
	{
		result = err;
		return false;
	}
	CMaxDocument::SSaveOptions opt;
	opt.KeepBackup = false;
	{
		CMaxDocument doc;
		if (!doc.load(scratch, err))
		{
			result = "load: " + err;
			return false;
		}
		if (!kind.find(doc))
		{
			result = "skip";
			return true;
		}
		std::string locked;
		if (kind.lockedAtFileTime(doc, locked))
		{
			if (kind.apply(doc, true, err))
			{
				result = "the edit of a target the time of the file locks was taken (" + locked + ")";
				return false;
			}
			if (err != locked)
			{
				result = "the edit was refused for another reason than the time of the file (" + err + "), which locks it (" + locked + ")";
				return false;
			}
			refused = true;
			result = locked;
			return true;
		}
		if (!kind.apply(doc, true, err))
		{
			result = "edit: " + err;
			return false;
		}
		if (!doc.save(err, opt))
		{
			result = "save: " + err;
			return false;
		}
		// The document stays usable after the save: the value is still there.
		if (!kind.check(doc, err))
		{
			result = "after save: " + err;
			return false;
		}
	}
	SFileStreams edited;
	if (!TOOLSAVE::readFile(scratch, edited, err))
	{
		result = err;
		return false;
	}
	// every stream but the Scene as a tool's save writes it, the Scene compared by its chunks below
	if (!TOOLSAVE::compare(toolSave, edited, false, TOOLSAVE::AgainstToolSave, err))
	{
		result = "edited: " + err;
		return false;
	}
	const std::vector<uint8> *sceneBefore = findStream(toolSave, "Scene"), *sceneEdited = findStream(edited, "Scene");
	if (!sceneBefore)
	{
		result = "the source has no Scene stream";
		return false;
	}
	std::vector<TChunkPath> diffs;
	if (!sceneDiff(*sceneBefore, *sceneEdited, diffs, err))
	{
		result = err;
		return false;
	}
	if (diffs.empty())
	{
		result = "the edit did not change the Scene";
		return false;
	}
	for (size_t i = 0; i < diffs.size(); ++i)
	{
		const TChunkPath &p = diffs[i];
		bool ok = p.size() >= 3 && kind.Objects.count(p[1].second) && kind.Leaves.count(p.back().first);
		if (!ok && kind.Structural && p.size() == 2 && kind.Objects.count(p[1].second)) ok = true;
		if (!ok)
		{
			result = "the Scene changed outside the edited chunks at " + pathText(p);
			return false;
		}
		if (verbose) std::cerr << "  " << kind.name() << " changed " << pathText(p) << "\n";
	}
	{
		CMaxDocument doc;
		if (!doc.load(scratch, err))
		{
			result = "reload: " + err;
			return false;
		}
		if (!kind.check(doc, err))
		{
			result = "reload: " + err;
			return false;
		}
		if (!kind.apply(doc, false, err))
		{
			result = "edit back: " + err;
			return false;
		}
		if (!doc.save(err, opt))
		{
			result = "save back: " + err;
			return false;
		}
	}
	SFileStreams back;
	if (!TOOLSAVE::readFile(scratch, back, err))
	{
		result = err;
		return false;
	}
	if (!TOOLSAVE::compare(toolSave, back, true, TOOLSAVE::AgainstToolSave, err))
	{
		result = "edited back: " + err;
		return false;
	}
	result = "ok " + NLMISC::toString((uint32)diffs.size()) + " chunks" + (kind.Detail.empty() ? std::string() : " " + kind.Detail);
	return true;
}

std::string scratchName(const std::string &dir, const char *what)
{
	return dir + "pipeline_max_" + what + "." + NLMISC::toString((sint32)PMWT_GETPID()) + ".max";
}

} /* anonymous namespace */

int mtlNullSave(const std::string &maxFile, const std::string &scratchDir, bool verbose)
{
	std::string scratch = scratchName(scratchDir, "null_save");
	std::string err;
	SFileStreams orig;
	if (!TOOLSAVE::readFile(maxFile, orig, err))
	{
		std::cout << "FAIL mtl-null-save: " << err << "\n";
		return 1;
	}
	if (!copyToScratch(maxFile, scratch, err))
	{
		std::cout << "FAIL mtl-null-save: " << err << "\n";
		return 1;
	}
	int rc = 0;
	{
		CMaxDocument doc;
		CMaxDocument::SSaveOptions opt;
		opt.KeepBackup = true;
		std::string why;
		if (!doc.load(scratch, err))
		{
			std::cout << "FAIL mtl-null-save: load: " << err << "\n";
			rc = 1;
		}
		else if (!doc.isWritable(why)) { std::cout << "SKIP mtl-null-save: " << why << "\n"; }
		else if (!doc.save(err, opt))
		{
			std::cout << "FAIL mtl-null-save: save: " << err << "\n";
			rc = 1;
		}
		else
		{
			// What the save must have written: the source with the saver records a tool writes, every stream byte for byte
			SFileStreams toolSave, now;
			if (!TOOLSAVE::asAToolSavesIt(orig, toolSave, err) || !TOOLSAVE::readFile(scratch, now, err)
			    || !TOOLSAVE::compare(toolSave, now, true, TOOLSAVE::AgainstToolSave, err))
			{
				std::cout << "FAIL mtl-null-save: " << err << "\n";
				rc = 1;
			}
			else if (doc.changedOnDisk(why))
			{
				std::cout << "FAIL mtl-null-save: changed on disk right after the save: " << why << "\n";
				rc = 1;
			}
			else
			{
				// The backup holds the file as it was before the save.
				SFileStreams bak;
				if (!TOOLSAVE::readFile(scratch + ".bak", bak, err) || !TOOLSAVE::compare(orig, bak, true, "the input", err))
				{
					std::cout << "FAIL mtl-null-save: backup: " << err << "\n";
					rc = 1;
				}
				else
					std::cout << "OK mtl-null-save: identical to " << TOOLSAVE::AgainstToolSave << " (" << orig.Streams.size()
					          << " streams, byte for byte)\n";
			}
		}
	}
	NLMISC::CFile::deleteFile(scratch);
	if (NLMISC::CFile::fileExists(scratch + ".bak")) NLMISC::CFile::deleteFile(scratch + ".bak");
	(void)verbose;
	return rc;
}

int mtlEditTest(const std::string &maxFile, const std::string &scratchDir, bool verbose)
{
	std::string scratch = scratchName(scratchDir, "edit_test");
	std::string err;
	SFileStreams orig, toolSave;
	if (!TOOLSAVE::readFile(maxFile, orig, err))
	{
		std::cout << "FAIL mtl-edit-test: " << err << "\n";
		return 1;
	}
	{
		CMaxDocument probe;
		std::string why;
		if (!probe.load(maxFile, err))
		{
			std::cout << "FAIL mtl-edit-test: load: " << err << "\n";
			return 1;
		}
		if (!probe.isWritable(why))
		{
			std::cout << "SKIP mtl-edit-test: " << why << "\n";
			return 0;
		}
	}
	// What the saves are compared with: the source as a tool's save writes it
	if (!TOOLSAVE::asAToolSavesIt(orig, toolSave, err))
	{
		std::cout << "FAIL mtl-edit-test: " << err << "\n";
		return 1;
	}
	CEditName kName;
	CEditString kString;
	CEditBitmapPath kBitmap;
	CEditTexture kTexture;
	CEditPlacement kPlacement;
	CEditLinearKeys kLinear;
	CEditBezierKeys kBezier;
	CEditOnOff kOnOff;
	IEditKind *kinds[] = { &kName, &kString, &kBitmap, &kTexture, &kPlacement, &kLinear, &kBezier, &kOnOff };
	uint nOk = 0, nSkip = 0, nRefused = 0, nFail = 0;
	for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); ++i)
	{
		std::string result;
		bool refused = false;
		bool ok = runKind(*kinds[i], maxFile, scratch, toolSave, verbose, result, refused);
		const char *status = !ok ? "FAIL" : (refused ? "REFUSED" : (result == "skip" ? "SKIP" : "OK"));
		if (!ok) ++nFail;
		else if (refused) ++nRefused;
		else if (result == "skip") ++nSkip;
		else ++nOk;
		std::cout << status << " edit " << kinds[i]->name() << ": " << result << "\n";
	}
	NLMISC::CFile::deleteFile(scratch);
	std::cout << (nFail ? "FAIL" : "OK") << " mtl-edit-test: " << nOk << " ok, " << nSkip << " skipped, " << nRefused << " refused, " << nFail
	          << " failed\n";
	return nFail ? 1 : 0;
}

/* end of file */
