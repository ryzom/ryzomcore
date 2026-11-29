/**
 * \file mtl_census.cpp
 * \brief --mtl-census: the facts of a .max file's material graph, one line per fact.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Every line starts with "C " and a tag, followed by key=value tokens (values never contain
 * spaces). mtl_census.py counts the lines and their values over a corpus. The checks here are
 * the evidence the material write helpers rest on: the texture slot reference rule, the
 * stored script schema against the stored ParamBlock2 headers, what the PBBitmap container of a
 * bitmap texmap holds, how strings and names are stored, and the controller layouts.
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

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/config.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/builtin/mtl_base.h"
#include "../pipeline_max/builtin/param_block.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/control_keyframer.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

const NLMISC::CClassId s_NelMtlClassId(0x64c75fec, 0x222b9eb9);
const NLMISC::CClassId s_NelBitmapClassId(0x5a8003f9, 0x043e0955);
const NLMISC::CClassId s_BitmapTexClassId(0x00000240, 0x00000000);
const NLMISC::CClassId s_StdMat2ClassId(0x00000002, 0x00000000);
const NLMISC::CClassId s_UVGenClassId(0x00000100, 0x00000000);
const uint32 s_OnOffClassIdA = 0x984b8d27;
const TSClassId s_SClassMtl = 0x00000c00;
const TSClassId s_SClassTexmap = 0x00000c10;
const TSClassId s_SClassUVGen = 0x00000c20;

// A token value without spaces.
std::string tok(const std::string &s)
{
	if (s.empty()) return "-";
	std::string r = s;
	for (std::string::size_type i = 0; i < r.size(); ++i)
		if (r[i] == ' ' || r[i] == '\t' || r[i] == '\n' || r[i] == '\r' || (uint8)r[i] < 0x20) r[i] = '_';
	return r;
}

std::string hex(uint32 v)
{
	char buf[16];
	snprintf(buf, sizeof(buf), "0x%x", v);
	return buf;
}

std::string hexBytes(const std::vector<uint8> &v, size_t max = 32)
{
	std::string s;
	for (size_t i = 0; i < v.size() && i < max; ++i)
	{
		char buf[4];
		snprintf(buf, sizeof(buf), "%02x", v[i]);
		s += buf;
	}
	if (v.size() > max) s += "..";
	if (s.empty()) s = "-";
	return s;
}

std::string className(const CSceneClass *sc)
{
	if (!sc) return "null";
	return tok(ucstring(sc->classDesc()->displayName()).toUtf8());
}

std::string classIdText(const CSceneClass *sc)
{
	if (!sc) return "null";
	return tok(sc->classDesc()->classId().toString());
}

bool containsBytes(const std::vector<uint8> &hay, const std::vector<uint8> &needle)
{
	if (needle.empty() || needle.size() > hay.size()) return false;
	for (size_t i = 0; i + needle.size() <= hay.size(); ++i)
		if (memcmp(&hay[i], &needle[0], needle.size()) == 0) return true;
	return false;
}

std::vector<uint8> asciiBytes(const std::string &s)
{
	return std::vector<uint8>(s.begin(), s.end());
}

std::vector<uint8> utf16Bytes(const std::string &utf8)
{
	ucstring us;
	us.fromUtf8(utf8);
	std::vector<uint8> v;
	for (ucstring::size_type i = 0; i < us.size(); ++i)
	{
		v.push_back((uint8)(us[i] & 0xff));
		v.push_back((uint8)(us[i] >> 8));
	}
	return v;
}

std::string utf16Text(const std::vector<uint8> &raw)
{
	ucstring us;
	us.resize(raw.size() / 2);
	if (!us.empty()) memcpy(&us[0], &raw[0], us.size() * 2);
	std::string s = us.toUtf8();
	while (!s.empty() && s[s.size() - 1] == '\0') s.resize(s.size() - 1);
	return s;
}

bool isAscii(const std::string &s)
{
	for (std::string::size_type i = 0; i < s.size(); ++i)
		if ((uint8)s[i] >= 0x80) return false;
	return true;
}

CStorageRaw *orphanRaw(const CSceneClass *sc, uint16 id)
{
	const CStorageContainer::TStorageObjectContainer &orphans = sc->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
		if (it->first == id) return dynamic_cast<CStorageRaw *>(it->second);
	return nullptr;
}

// MAXScript parameter type names (as stored in the Config schema) against the ParamBlock2
// record type codes. Names not listed are not checked.
bool scriptTypeCode(const std::string &name, uint16 &code)
{
	std::string n = NLMISC::toLowerAscii(name);
	bool tab = false;
	if (n.size() > 3 && n.substr(n.size() - 3) == "tab")
	{
		tab = true;
		n = n.substr(0, n.size() - 3);
	}
	uint16 c;
	if (n == "boolean") c = CParamBlock2::TYPE_BOOL;
	else if (n == "integer") c = CParamBlock2::TYPE_INT;
	else if (n == "float") c = CParamBlock2::TYPE_FLOAT;
	else if (n == "color") c = CParamBlock2::TYPE_RGBA;
	else if (n == "percent") c = CParamBlock2::TYPE_PCNT_FRAC;
	else if (n == "texturemap") c = CParamBlock2::TYPE_TEXMAP;
	else if (n == "string") c = CParamBlock2::TYPE_STRING;
	else if (n == "filename") c = CParamBlock2::TYPE_FILENAME;
	else if (n == "worldunits") c = CParamBlock2::TYPE_WORLD;
	else if (n == "angle") c = CParamBlock2::TYPE_ANGLE;
	else if (n == "point3") c = CParamBlock2::TYPE_POINT3;
	else if (n == "material") c = CParamBlock2::TYPE_MTL;
	else if (n == "node") c = CParamBlock2::TYPE_NODE;
	else if (n == "bitmap") c = CParamBlock2::TYPE_BITMAP;
	else if (n == "maxobject") c = CParamBlock2::TYPE_REFTARG;
	else return false;
	code = (uint16)(c | (tab ? CParamBlock2::TYPE_TAB_FLAG : 0));
	return true;
}

// The stored schema against the stored blocks of one scripted object: block id, declared
// parameter count, and the record types. "match", or the first difference.
std::string schemaCheck(CReferenceMaker *obj, const SScriptClassDef &def)
{
	for (size_t b = 0; b < def.Blocks.size(); ++b)
	{
		const SScriptBlockDef &bd = def.Blocks[b];
		if (bd.RefIndex < 0) return "bad-refindex:" + tok(bd.Name);
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(obj->getReference((uint)bd.RefIndex));
		if (!pb2) return "no-block:" + tok(bd.Name);
		if (!pb2->hasHeader()) return "no-header:" + tok(bd.Name);
		if ((sint32)pb2->blockId() != bd.BlockId) return "blockid:" + tok(bd.Name);
		if (pb2->declaredParamCount() != bd.Params.size()) return "count:" + tok(bd.Name);
		const std::vector<CParamBlock2::SParam> &ps = pb2->params();
		for (size_t i = 0; i < ps.size(); ++i)
		{
			if (ps[i].Id >= bd.Params.size()) return "id-range:" + tok(bd.Name);
			uint16 code;
			if (scriptTypeCode(bd.Params[ps[i].Id].Type, code) && code != ps[i].Type)
				return "type:" + tok(bd.Name) + "." + tok(bd.Params[ps[i].Id].Name) + ":" + hex(ps[i].Type) + "!=" + tok(bd.Params[ps[i].Id].Type);
		}
	}
	return "match";
}

std::string paramName(const SScriptClassDef *def, sint32 blockIndex, uint16 id)
{
	if (!def || blockIndex < 0 || (size_t)blockIndex >= def->Blocks.size() || id >= def->Blocks[blockIndex].Params.size())
		return "id" + NLMISC::toString(id);
	return tok(def->Blocks[blockIndex].Params[id].Name);
}

void censusStrings(const CParamBlock2 *pb2, const std::string &owner)
{
	const std::vector<CParamBlock2::SParam> &ps = pb2->params();
	for (size_t i = 0; i < ps.size(); ++i)
	{
		const CParamBlock2::SParam &p = ps[i];
		uint16 bt = p.baseType();
		if (bt != CParamBlock2::TYPE_STRING && bt != CParamBlock2::TYPE_FILENAME) continue;
		if (p.IsTab)
		{
			std::set<uint8> flags(p.TabFlags.begin(), p.TabFlags.end());
			std::string fl;
			for (std::set<uint8>::const_iterator it = flags.begin(); it != flags.end(); ++it) fl += (fl.empty() ? "" : ",") + hex(*it);
			uint nNull = 0, nAscii = 0, n8bit = 0, nEmpty = 0;
			for (size_t e = 0; e < p.TabS.size(); ++e)
			{
				if (p.TabSNull[e]) ++nNull;
				else if (p.TabS[e].empty()) ++nEmpty;
				else if (isAscii(p.TabS[e])) ++nAscii;
				else ++n8bit;
			}
			std::cout << "C strtab owner=" << owner << " complete=" << (p.TabComplete ? "y" : "n") << " count=" << p.TabCount
			          << " flags=" << tok(fl) << " null=" << nNull << " empty=" << nEmpty << " ascii=" << nAscii << " 8bit=" << n8bit << "\n";
			for (size_t e = 0; e < p.TabS.size(); ++e)
				if (!isAscii(p.TabS[e])) std::cout << "C str8bit owner=" << owner << " tab=y hex=" << hexBytes(asciiBytes(p.TabS[e]), 64) << "\n";
			continue;
		}
		if (!p.HasConstant || !p.Chunk || p.PayloadOff == 0)
		{
			std::cout << "C str owner=" << owner << " form=animated\n";
			continue;
		}
		// Canonical re-encode against the stored payload.
		const std::vector<uint8> &v = p.Chunk->Value;
		std::vector<uint8> canon(v.begin(), v.begin() + p.PayloadOff);
		uint32 len = p.StringNull ? 0xffffffffu : (uint32)(p.S.size() + 1);
		for (uint k = 0; k < 4; ++k) canon.push_back((uint8)(len >> (8 * k)));
		if (!p.StringNull)
		{
			canon.insert(canon.end(), p.S.begin(), p.S.end());
			canon.push_back(0);
		}
		std::string form = p.StringNull ? "null" : (p.S.empty() ? "empty" : "text");
		std::cout << "C str owner=" << owner << " form=" << form << " ascii=" << (isAscii(p.S) ? "y" : "n")
		          << " exact=" << (canon == v ? "y" : "n") << "\n";
		if (!isAscii(p.S)) std::cout << "C str8bit owner=" << owner << " hex=" << hexBytes(asciiBytes(p.S), 64) << "\n";
	}
}

void censusTabs(const CParamBlock2 *pb2)
{
	const std::vector<CParamBlock2::SParam> &ps = pb2->params();
	for (size_t i = 0; i < ps.size(); ++i)
	{
		const CParamBlock2::SParam &p = ps[i];
		if (!p.IsTab) continue;
		uint16 bt = p.baseType();
		if (bt == CParamBlock2::TYPE_STRING || bt == CParamBlock2::TYPE_FILENAME) continue;
		std::set<uint8> flags(p.TabFlags.begin(), p.TabFlags.end());
		std::string fl;
		for (std::set<uint8>::const_iterator it = flags.begin(); it != flags.end(); ++it) fl += (fl.empty() ? "" : ",") + hex(*it);
		std::cout << "C tab type=" << hex(p.Type) << " complete=" << (p.TabComplete ? "y" : "n") << " flags=" << tok(fl) << "\n";
	}
}

void censusKeyframer(const CControlKeyFramerBase *kf, const std::string &kind)
{
	std::string chunks;
	for (CStorageContainer::TStorageObjectConstIt it = kf->claimedChunks().begin(); it != kf->claimedChunks().end(); ++it)
		chunks += (chunks.empty() ? "" : ",") + hex(it->first);
	std::string orph;
	for (CStorageContainer::TStorageObjectConstIt it = kf->orphanedChunks().begin(); it != kf->orphanedChunks().end(); ++it)
		orph += (orph.empty() ? "" : ",") + hex(it->first);
	std::set<uint32> flags;
	sint32 t0 = 0, t1 = 0;
	uint n = kf->keyCount();
	if (const CControlFloatLinear *c = dynamic_cast<const CControlFloatLinear *>(kf))
	{
		for (uint k = 0; k < n; ++k) flags.insert(c->keys()[k].Flags);
		if (n)
		{
			t0 = c->keys()[0].Time;
			t1 = c->keys()[n - 1].Time;
		}
	}
	else if (const CControlFloatBezier *c = dynamic_cast<const CControlFloatBezier *>(kf))
	{
		for (uint k = 0; k < n; ++k) flags.insert(c->keys()[k].Flags);
		if (n)
		{
			t0 = c->keys()[0].Time;
			t1 = c->keys()[n - 1].Time;
		}
	}
	std::string fl;
	for (std::set<uint32>::const_iterator it = flags.begin(); it != flags.end(); ++it) fl += (fl.empty() ? "" : ",") + hex(*it);
	sint32 rs = 0, re = 0;
	std::string range = "none";
	if (kf->range(rs, re))
	{
		if (n && rs == t0 && re == t1) range = "keyspan";
		else range = "other:" + NLMISC::toString(rs) + ":" + NLMISC::toString(re) + "/" + NLMISC::toString(t0) + ":" + NLMISC::toString(t1);
	}
	uint dsz = 0;
	kf->defaultValue(dsz);
	std::cout << "C " << kind << " keys=" << n << " flags=" << tok(fl) << " range=" << range << " claimed=" << tok(chunks)
	          << " orphans=" << tok(orph) << " default=" << dsz << "\n";
	for (CStorageContainer::TStorageObjectConstIt it = kf->claimedChunks().begin(); it != kf->claimedChunks().end(); ++it)
	{
		if (it->first != 0x2500 && it->first != 0x3002 && it->first != 0x3005) continue;
		const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
		std::cout << "C " << kind << "-chunk id=" << hex(it->first) << " hex=" << (raw ? hexBytes(raw->Value) : std::string("container")) << "\n";
	}
}

void censusOnOff(const CSceneClass *ctrl)
{
	std::string seq;
	uint keys = 0;
	sint32 init = -1;
	sint32 count130 = -1;
	std::set<uint32> flags;
	uint16 last = 0;
	uint run = 0;
	const CStorageContainer::TStorageObjectContainer &orphans = ctrl->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
		if (it->first == 0x0100) ++keys;
		if (raw && raw->Value.size() == 4)
		{
			uint32 v;
			memcpy(&v, &raw->Value[0], 4);
			if (it->first == 0x0140) init = (sint32)v;
			if (it->first == 0x0110) flags.insert(v);
			if (it->first == 0x0130) count130 = (sint32)v;
		}
		if (it->first == last) ++run;
		else
		{
			if (last) seq += (seq.empty() ? "" : ",") + hex(last) + (run > 1 ? "x" + NLMISC::toString(run) : std::string());
			last = it->first;
			run = 1;
		}
	}
	if (last) seq += (seq.empty() ? "" : ",") + hex(last) + (run > 1 ? "x" + NLMISC::toString(run) : std::string());
	std::string fl;
	for (std::set<uint32>::const_iterator it = flags.begin(); it != flags.end(); ++it) fl += (fl.empty() ? "" : ",") + hex(*it);
	std::cout << "C onoff keys=" << keys << " init=" << init << " flags=" << tok(fl) << " chunks=" << tok(seq)
	          << " count=" << (count130 == (sint32)keys ? "match" : "differs") << "\n";
}

void censusBitmap(CSceneClass *bmtex)
{
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(bmtex);
	CParamBlock2 *pb2 = rm ? dynamic_cast<CParamBlock2 *>(rm->getReference(1)) : nullptr;
	if (!pb2)
	{
		std::cout << "C bitmap layout=no-pblock\n";
		return;
	}
	const CParamBlock2::SParam *p13 = pb2->findParam(13);
	if (!p13 || p13->baseType() != CParamBlock2::TYPE_BITMAP)
	{
		std::cout << "C bitmap layout=no-param13 blockid=" << pb2->blockId() << "\n";
		return;
	}
	std::string recPayload;
	if (p13->Chunk)
	{
		size_t off = p13->PayloadOff ? p13->PayloadOff : 15;
		off = std::min<size_t>(off, p13->Chunk->Value.size());
		recPayload = hexBytes(std::vector<uint8>(p13->Chunk->Value.begin() + off, p13->Chunk->Value.end()));
	}
	CStorageContainer *c = pb2->bitmapContainer(13);
	if (!c)
	{
		std::cout << "C bitmap layout=no-container payload=" << recPayload << "\n";
		return;
	}
	std::string children;
	std::vector<const IStorageObject *> kids;
	std::vector<uint16> ids;
	for (CStorageContainer::TStorageObjectConstIt it = c->chunks().begin(); it != c->chunks().end(); ++it)
	{
		const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
		children += (children.empty() ? "" : ",") + hex(it->first) + ":" + (raw ? NLMISC::toString((uint32)raw->Value.size()) : std::string("c"));
		kids.push_back(it->second);
		ids.push_back(it->first);
	}
	const CStorageRaw *pathRaw = kids.size() > 1 ? dynamic_cast<const CStorageRaw *>(kids[1]) : nullptr;
	const CStorageRaw *blob = kids.size() > 0 ? dynamic_cast<const CStorageRaw *>(kids[0]) : nullptr;
	std::string layout = "other";
	if (pathRaw && blob) layout = "inline";
	else if (kids.size() > 1 && !pathRaw) layout = "container-child1";
	std::string inBlob = "na";
	std::string pathAscii = "na";
	std::string pathTerm = "na";
	if (pathRaw && blob)
	{
		std::string path = utf16Text(pathRaw->Value);
		pathAscii = isAscii(path) ? "y" : "n";
		pathTerm = (pathRaw->Value.size() >= 2 && pathRaw->Value[pathRaw->Value.size() - 1] == 0 && pathRaw->Value[pathRaw->Value.size() - 2] == 0) ? "nul" : "none";
		std::string base = NLMISC::CFile::getFilename(path);
		std::string stem = NLMISC::CFile::getFilenameWithoutExtension(path);
		inBlob = "no";
		if (!path.empty() && containsBytes(blob->Value, asciiBytes(path))) inBlob = "path-ascii";
		else if (!path.empty() && containsBytes(blob->Value, utf16Bytes(path))) inBlob = "path-utf16";
		else if (stem.size() >= 3 && containsBytes(blob->Value, asciiBytes(stem))) inBlob = "stem-ascii";
		else if (stem.size() >= 3 && containsBytes(blob->Value, utf16Bytes(stem))) inBlob = "stem-utf16";
		if (path.empty()) inBlob = "empty-path";
		(void)base;
	}
	std::cout << "C bitmap layout=" << layout << " children=" << tok(children) << " in-blob=" << inBlob << " ascii=" << pathAscii
	          << " term=" << pathTerm << " payload=" << recPayload << "\n";
	if (blob) std::cout << "C bitmap-blob size=" << blob->Value.size() << " head=" << hexBytes(blob->Value, 24) << "\n";
	// The legacy filename parameter 16 against the PBBitmap path.
	const CParamBlock2::SParam *p16 = pb2->findParam(16);
	std::string leg = "none";
	if (p16 && pathRaw)
	{
		std::string path = utf16Text(pathRaw->Value);
		if (!p16->HasConstant) leg = "animated";
		else if (p16->StringNull) leg = "null";
		else if (p16->S.empty()) leg = "empty";
		else if (p16->S == path) leg = "eq";
		else if (NLMISC::nlstricmp(p16->S, path) == 0) leg = "eq-case";
		else if (NLMISC::nlstricmp(NLMISC::CFile::getFilename(p16->S), NLMISC::CFile::getFilename(path)) == 0) leg = "ne-same-file-name";
		else leg = "ne-other-file";
	}
	std::cout << "C bitmap-param16 " << leg << "\n";
	// Any other copy of the file name: every raw leaf of the texmap object and of its parameter
	// block, but the PBBitmap path child and the legacy file name record.
	if (pathRaw)
	{
		std::string path = utf16Text(pathRaw->Value);
		std::string stem = NLMISC::CFile::getFilenameWithoutExtension(path);
		std::set<std::string> where;
		if (stem.size() >= 3)
		{
			std::vector<uint8> a = asciiBytes(stem), u = utf16Bytes(stem);
			std::vector<std::pair<std::string, const CStorageContainer *>> todo;
			todo.push_back(std::make_pair(std::string("tex"), (const CStorageContainer *)bmtex));
			todo.push_back(std::make_pair(std::string("pb2"), (const CStorageContainer *)pb2));
			while (!todo.empty())
			{
				std::pair<std::string, const CStorageContainer *> cur = todo.back();
				todo.pop_back();
				const CSceneClass *owner = dynamic_cast<const CSceneClass *>(cur.second);
				const CStorageContainer::TStorageObjectContainer &ch = owner ? owner->orphanedChunks() : cur.second->chunks();
				for (CStorageContainer::TStorageObjectConstIt it = ch.begin(); it != ch.end(); ++it)
				{
					if (it->second == pathRaw || (p16 && it->second == p16->Chunk)) continue;
					if (const CStorageContainer *sub = dynamic_cast<const CStorageContainer *>(it->second))
						todo.push_back(std::make_pair(cur.first + "/" + hex(it->first), sub));
					else if (const CStorageRaw *r = dynamic_cast<const CStorageRaw *>(it->second))
					{
						if (containsBytes(r->Value, a) || containsBytes(r->Value, u)) where.insert(cur.first + "/" + hex(it->first));
					}
				}
			}
		}
		std::string w;
		for (std::set<std::string>::const_iterator it = where.begin(); it != where.end(); ++it) w += (w.empty() ? "" : ",") + *it;
		std::cout << "C bitmap-path-elsewhere " << (stem.size() >= 3 ? (w.empty() ? std::string("none") : w) : std::string("short-name")) << "\n";
	}
}

} /* anonymous namespace */

int mtlCensus(const std::string &maxFile, CStorageOleIn &in, CSceneClassRegistry *reg, bool verbose)
{
	CDllDirectory dll;
	CClassDirectory3 cd(&dll);
	CScene scene(reg, &dll, &cd);
	CConfig config;
	try
	{
		std::vector<uint8> b;
		if (!in.readStream("DllDirectory", b))
		{
			std::cout << "FAIL mtl-census: no DllDirectory\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			dll.serial(ss);
			dll.parse(VersionUnknown);
		}
		if (!in.readStream("ClassDirectory3", b))
		{
			std::cout << "FAIL mtl-census: no ClassDirectory3\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			cd.serial(ss);
			cd.parse(VersionUnknown);
		}
		if (!in.readStream("Scene", b))
		{
			std::cout << "FAIL mtl-census: no Scene\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			scene.serial(ss);
			scene.parse(VersionUnknown);
		}
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL mtl-census: " << e.what() << "\n";
		return 1;
	}
	std::cout << "C version " << hex(scene.version()) << "\n";
	std::cout << "C streams";
	for (size_t i = 0; i < in.streamNames().size(); ++i) std::cout << " " << tok(in.streamNames()[i]);
	std::cout << "\n";

	// Config and the stored scripted plugin definitions.
	std::vector<SScriptClassDef> defs;
	bool configOk = false;
	{
		std::vector<uint8> b;
		if (!in.readStream("Config", b)) std::cout << "C config absent\n";
		else
		{
			try
			{
				CStorageStream ss(b);
				config.serial(ss);
				config.parse(VersionUnknown);
				// Typed Config read must write back the same bytes (the document helper never
				// rebuilds Config, but a reader that loses bytes would be lying about the schema).
				config.clean();
				config.build(VersionUnknown);
				config.disown();
				CStorageStream out;
				config.serial(out);
				std::vector<uint8> rt;
				out.swapBuffer(rt);
				std::string err;
				if (rt != b) std::cout << "C config roundtrip-differs\n";
				std::string top;
				for (CStorageContainer::TStorageObjectConstIt it = config.chunks().begin(); it != config.chunks().end(); ++it)
				{
					const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
					top += (top.empty() ? "" : ",") + hex(it->first) + (it->second->isContainer() ? "c" : (raw ? ":" + NLMISC::toString((uint32)raw->Value.size()) : std::string("v")));
				}
				std::cout << "C config-top " << top << "\n";
				if (config.scriptClasses(defs, err))
				{
					configOk = true;
					std::cout << "C config ok defs=" << defs.size() << "\n";
				}
				else std::cout << "C config schema-fail " << tok(err) << "\n";
			}
			catch (const std::exception &e)
			{
				std::cout << "C config read-fail " << tok(e.what()) << "\n";
			}
		}
	}
	const SScriptClassDef *nelDef = nullptr;
	const SScriptClassDef *nelBmDef = nullptr;
	for (size_t i = 0; i < defs.size(); ++i)
	{
		std::cout << "C script-def sc=" << hex(defs[i].SuperClassId) << " class=" << tok(defs[i].ClassId.toString()) << " blocks=" << defs[i].Blocks.size() << "\n";
		if (defs[i].SuperClassId == s_SClassMtl && defs[i].ClassId == s_NelMtlClassId) nelDef = &defs[i];
		if (defs[i].SuperClassId == s_SClassTexmap && defs[i].ClassId == s_NelBitmapClassId) nelBmDef = &defs[i];
	}
	if (nelDef)
	{
		std::string sig;
		for (size_t b = 0; b < nelDef->Blocks.size(); ++b)
			sig += (sig.empty() ? "" : ",") + tok(nelDef->Blocks[b].Name) + ":" + NLMISC::toString(nelDef->Blocks[b].BlockId) + ":" + NLMISC::toString(nelDef->Blocks[b].RefIndex) + ":" + NLMISC::toString((uint32)nelDef->Blocks[b].Params.size());
		std::cout << "C nel-def " << sig << "\n";
		sint32 mb = nelDef->findBlock("main");
		if (mb >= 0)
		{
			sint32 cv = nelDef->Blocks[mb].findParam("bColorVertex");
			sint32 tm = nelDef->Blocks[mb].findParam("bExportTextureMatrix");
			std::cout << "C nel-def-main count=" << nelDef->Blocks[mb].Params.size() << " bColorVertex=" << cv << " bExportTextureMatrix=" << tm << "\n";
		}
	}

	CSceneClassContainer *ssc = scene.container();
	uint nNel = 0;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CSceneClass *sc = dynamic_cast<CSceneClass *>(it->second);
		if (!sc) continue;
		const NLMISC::CClassId cid = sc->classDesc()->classId();
		const TSClassId scid = sc->classDesc()->superClassId();

		// Names of every material and texmap.
		if (CMtlBase *mb = dynamic_cast<CMtlBase *>(sc))
		{
			bool bare = false, nested = false;
			const CStorageContainer::TStorageObjectContainer &orphans = sc->orphanedChunks();
			for (CStorageContainer::TStorageObjectConstIt ot = orphans.begin(); ot != orphans.end(); ++ot)
			{
				if (ot->first == 0x4001) bare = true;
				if (ot->first == 0x4000)
					if (CStorageContainer *base = dynamic_cast<CStorageContainer *>(ot->second))
						if (base->findStorageObject(0x4001)) nested = true;
			}
			std::string nm = mb->name();
			bool nul = nm.find('\0') != std::string::npos;
			std::cout << "C name sc=" << hex(scid) << " layout=" << (mb->hasName() ? (mb->nameIsBare() ? "bare" : "nested") : "none")
			          << " both=" << (bare && nested ? "y" : "n") << " nul=" << (nul ? "y" : "n") << " ascii=" << (isAscii(nm) ? "y" : "n")
			          << " empty=" << (nm.empty() ? "y" : "n") << "\n";
		}

		// Strings and tabs of every ParamBlock2, by the class of the block's owner (the last
		// dword of the 0x0009 header is the owner's storage index).
		if (CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(sc))
		{
			std::string owner = "unknown";
			CStorageRaw *hdr = orphanRaw(pb2, 0x0009);
			if (hdr && hdr->Value.size() >= 16)
			{
				uint32 oi;
				memcpy(&oi, &hdr->Value[12], 4);
				if (oi < ssc->storageObjectCount()) owner = className(ssc->getByStorageIndex(oi));
				else owner = "out-of-range";
			}
			censusStrings(pb2, owner);
			censusTabs(pb2);
		}

		if (scid == s_SClassTexmap && cid == s_BitmapTexClassId) censusBitmap(sc);

		if (const CControlKeyFramerBase *kf = dynamic_cast<const CControlKeyFramerBase *>(sc))
		{
			if (dynamic_cast<const CControlFloatLinear *>(kf)) censusKeyframer(kf, "linfloat");
			else if (dynamic_cast<const CControlFloatBezier *>(kf)) censusKeyframer(kf, "bezfloat");
		}
		if (cid.a() == s_OnOffClassIdA) censusOnOff(sc);

		// Texture placements: wrap and channel chunks, animated old ParamBlock entries.
		if (scid == s_SClassUVGen && cid == s_UVGenClassId)
		{
			CStorageRaw *w = orphanRaw(sc, 0x9002);
			CStorageRaw *ch = orphanRaw(sc, 0x900b);
			uint32 flags = 0, chan = 0;
			if (w && w->Value.size() == 4) memcpy(&flags, &w->Value[0], 4);
			if (ch && ch->Value.size() == 4) memcpy(&chan, &ch->Value[0], 4);
			CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(sc);
			CParamBlock *pb = rm ? dynamic_cast<CParamBlock *>(rm->getReference(0)) : nullptr;
			std::cout << "C uvgen 9002=" << (w ? NLMISC::toString((uint32)w->Value.size()) : std::string("none")) << " 900b="
			          << (ch ? NLMISC::toString((uint32)ch->Value.size()) : std::string("none")) << " flags=" << hex(flags) << " channel=" << chan
			          << " pblock=" << (pb ? "y" : "n") << " entries=" << (pb ? pb->params().size() : 0) << "\n";
			if (pb)
			{
				for (size_t i = 0; i < pb->params().size(); ++i)
				{
					const CParamBlock::SParam &p = pb->params()[i];
					if (!p.Animated) continue;
					CSceneClass *ctrl = dynamic_cast<CSceneClass *>(pb->controllerForParam(p.Index));
					std::cout << "C anim-uvgen index=" << p.Index << " ctrl=" << className(ctrl) << " class=" << classIdText(ctrl) << "\n";
				}
			}
		}

		if (scid != s_SClassMtl || cid != s_NelMtlClassId) continue;
		++nNel;
		CReferenceMaker *mtl = dynamic_cast<CReferenceMaker *>(sc);
		uint32 version = 0, blocks = 0;
		CStorageRaw *v10 = orphanRaw(sc, 0x0010);
		if (v10 && v10->Value.size() >= 8)
		{
			memcpy(&version, &v10->Value[0], 4);
			memcpy(&blocks, &v10->Value[4], 4);
		}
		std::string schema = nelDef ? schemaCheck(mtl, *nelDef) : std::string("none");
		std::cout << "C nel version=" << version << " pblocks=" << blocks << " refs=" << mtl->nbReferences() << " schema=" << schema << "\n";

		// Animated parameters (controller-backed records) on every block.
		for (uint r = 1; r < mtl->nbReferences(); ++r)
		{
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(mtl->getReference(r));
			if (!pb2) continue;
			sint32 bi = -1;
			std::string bname = "ref" + NLMISC::toString(r);
			if (nelDef)
				for (size_t b = 0; b < nelDef->Blocks.size(); ++b)
					if (nelDef->Blocks[b].RefIndex == (sint32)r)
					{
						bi = (sint32)b;
						bname = tok(nelDef->Blocks[b].Name);
					}
			for (size_t i = 0; i < pb2->params().size(); ++i)
			{
				const CParamBlock2::SParam &p = pb2->params()[i];
				if (!p.RefBacked || CParamBlock2::SParam::typeIsRefKind(p.baseType())) continue;
				CSceneClass *ctrl = dynamic_cast<CSceneClass *>(pb2->refValue(p));
				std::cout << "C anim-nel version=" << version << " block=" << bname << " param=" << paramName(nelDef, bi, p.Id) << " ctrl="
				          << className(ctrl) << " class=" << classIdText(ctrl) << "\n";
			}
		}

		// The textures block: reference chunk form, the slot rule, the texmaps in the slots.
		sint32 tb = nelDef ? nelDef->findBlock("textures") : -1;
		if (tb < 0 && version >= 12 && !nelDef) tb = 2; // v12+ declaration order when no schema
		if (tb < 0) continue;
		sint32 refIndex = nelDef ? nelDef->Blocks[tb].RefIndex : 3;
		CParamBlock2 *tex = dynamic_cast<CParamBlock2 *>(mtl->getReference((uint)refIndex));
		if (!tex)
		{
			std::cout << "C nel-texblock missing\n";
			continue;
		}
		uint refBacked = 0;
		for (size_t i = 0; i < tex->params().size(); ++i)
			if (tex->params()[i].RefBacked) ++refBacked;
		std::cout << "C nel-texblock refs=" << (tex->hasReferencesChunk() ? (tex->referencesAsMap() ? "map" : "array") : "none")
		          << " header=" << (tex->referencesAsMap() ? NLMISC::toString(tex->referencesMapHeader()) : std::string("-"))
		          << " refbacked=" << refBacked << " nrefs=" << tex->nbReferences() << " records=" << tex->params().size()
		          << " declared=" << tex->declaredParamCount() << "\n";
		CSceneClass *slotObj[8];
		for (uint s = 0; s < 8; ++s)
		{
			slotObj[s] = nullptr;
			std::string pname = "tTexture_" + NLMISC::toString(s + 1);
			sint32 pid = nelDef ? nelDef->Blocks[tb].findParam(pname) : (sint32)(0x10 + s);
			if (pid < 0) continue;
			const CParamBlock2::SParam *p = tex->findParam((uint16)pid);
			if (!p)
			{
				std::cout << "C nel-texslot slot=" << (s + 1) << " record=absent\n";
				continue;
			}
			if (p->baseType() != CParamBlock2::TYPE_TEXMAP || !p->RefBacked)
			{
				std::cout << "C nel-texslot slot=" << (s + 1) << " record=" << hex(p->Type) << (p->RefBacked ? "" : "-inline") << "\n";
				continue;
			}
			CSceneClass *t = dynamic_cast<CSceneClass *>(tex->refValue(*p));
			slotObj[s] = t;
			bool constFlag = p->Chunk && p->Chunk->Value.size() >= 15 && (p->Chunk->Value[14] & 0x40);
			std::cout << "C nel-texslot slot=" << (s + 1) << " record=texmap refslot=" << p->RefSlot << " len=" << (p->Chunk ? p->Chunk->Value.size() : 0)
			          << " flag40=" << (constFlag ? "y" : "n") << " set=" << (t ? "y" : "n") << "\n";
			if (t)
			{
				std::cout << "C nel-tex version=" << version << " slot=" << (s + 1) << " class=" << className(t) << " id=" << classIdText(t) << " sc=" << hex(t->classDesc()->superClassId()) << "\n";
				if (t->classDesc()->superClassId() != s_SClassTexmap) std::cout << "C nel-texrule bad slot-not-texmap\n";
			}
		}
		// Rule check: the slots are references in record order of the ref-backed records.
		{
			sint32 expect = 0;
			bool ok = true;
			for (size_t i = 0; i < tex->params().size(); ++i)
			{
				const CParamBlock2::SParam &p = tex->params()[i];
				if (!p.RefBacked) continue;
				if (p.RefSlot != expect) ok = false;
				++expect;
			}
			std::cout << "C nel-texrule " << (ok ? "ok" : "bad-order") << "\n";
		}
		// Cross-check slot 1 and 2 against the delegate Standard material's map table (std_maps
		// block 3: param 1 = maps, TEXMAP_TAB of storage indices; diffuse = 1, ambient = 0,
		// specular = 2) and its Texmaps container (reference 1, texmap of map i at 2i+1).
		CReferenceMaker *del = dynamic_cast<CReferenceMaker *>(mtl->getReference(0));
		if (del && dynamic_cast<CSceneClass *>(del)->classDesc()->classId() == s_StdMat2ClassId)
		{
			CParamBlock2 *maps = nullptr;
			for (uint r = 0; r < del->nbReferences(); ++r)
			{
				CParamBlock2 *pb = dynamic_cast<CParamBlock2 *>(del->getReference(r));
				if (pb && pb->hasHeader() && pb->blockId() == 3)
				{
					maps = pb;
					break;
				}
			}
			CReferenceMaker *texmaps = dynamic_cast<CReferenceMaker *>(del->getReference(1));
			const sint32 mapIdx[3] = { 1, 0, 2 }; // diffuse <- slot 1, ambient <- slot 1, specular <- slot 2
			const uint mapSlot[3] = { 0, 0, 1 };
			const char *mapName[3] = { "diffuse", "ambient", "specular" };
			for (uint m = 0; m < 3; ++m)
			{
				CSceneClass *want = slotObj[mapSlot[m]];
				std::string tabRes = "na", cntRes = "na", enRes = "na";
				if (maps)
				{
					const CParamBlock2::SParam *mp = maps->findParam(1);
					const CParamBlock2::SParam *ep = maps->findParam(0);
					if (mp && mp->IsTab && (size_t)mapIdx[m] < mp->TabI.size())
					{
						sint32 si = mp->TabI[mapIdx[m]];
						CSceneClass *got = si >= 0 ? ssc->getByStorageIndex((uint32)si) : nullptr;
						tabRes = got == want ? "eq" : "ne";
					}
					if (ep && ep->IsTab && (size_t)mapIdx[m] < ep->TabI.size())
						enRes = ep->TabI[mapIdx[m]] ? "on" : "off";
				}
				if (texmaps)
				{
					CSceneClass *got = dynamic_cast<CSceneClass *>(texmaps->getReference(2 * mapIdx[m] + 1));
					cntRes = got == want ? "eq" : "ne";
				}
				std::cout << "C nel-delegate map=" << mapName[m] << " slotset=" << (want ? "y" : "n") << " tab=" << tabRes << " container=" << cntRes << " enable=" << enRes << "\n";
			}
			if (texmaps)
			{
				CStorageRaw *mask = orphanRaw(dynamic_cast<CSceneClass *>(texmaps), 0x5003);
				uint32 mv = 0;
				if (mask && mask->Value.size() >= 4) memcpy(&mv, &mask->Value[0], 4);
				std::cout << "C nel-delegate-mask has=" << (mask ? "y" : "n") << " bit1=" << ((mv & 2) ? "y" : "n") << " slot1=" << (slotObj[0] ? "y" : "n") << "\n";
			}
		}
		else std::cout << "C nel-delegate class=" << className(dynamic_cast<CSceneClass *>(del)) << "\n";
	}
	(void)nelBmDef;
	(void)verbose;
	std::cout << "OK mtl-census: " << maxFile << " nel=" << nNel << " config=" << (configOk ? "ok" : "no") << "\n";
	return 0;
}

/* end of file */
