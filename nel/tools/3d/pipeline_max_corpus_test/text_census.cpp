/**
 * \file text_census.cpp
 * \brief --text-census: every string of a .max file that is not pure ASCII, by where it is stored.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * One line per string, for the corpus driver (nel_census.py --mode text) to gather:
 *
 *   X <storage> <kind> owner=<class> where=<chunk or parameter> hex=<the stored bytes> text=<as read>
 *
 * storage is "utf16" for the strings the file stores as UTF-16 (the names of nodes, materials and
 * maps, the path of a bitmap, the names of the directories) and "bytes" for the strings it stores
 * as 8-bit characters in a code page (the application data values of the scripts, the string and
 * file name parameters of a ParamBlock2, the names in the stored definitions of scripted plugins),
 * which the library reads as Windows-1252 (stored_text.h). "untyped" lines are candidates found in chunks the library does not read as
 * text: a whole chunk of printable characters with at least one outside ASCII. They are a net for
 * what the typed readers do not cover, and can hold chunks that only look like text.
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
#include "mtl_tests.h"

#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/storage_value.h"
#include "../pipeline_max/stored_text.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/config.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/builtin/animatable.h"
#include "../pipeline_max/builtin/storage/app_data.h"
#include "../pipeline_max/builtin/bitmap_tex.h"
#include "../pipeline_max/builtin/mtl_base.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/reference_maker.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

std::string hexOf(const uint8 *data, size_t size)
{
	static const char *digits = "0123456789abcdef";
	std::string r;
	r.reserve(size * 2);
	for (size_t i = 0; i < size; ++i)
	{
		r += digits[data[i] >> 4];
		r += digits[data[i] & 15];
	}
	return r.empty() ? "-" : r;
}

std::string hexOf(const std::string &s)
{
	return hexOf((const uint8 *)s.data(), s.size());
}

std::string hexOf(const ucstring &s)
{
	std::string bytes;
	for (ucstring::size_type i = 0; i < s.size(); ++i)
	{
		bytes += (char)(s[i] & 0xff);
		bytes += (char)(s[i] >> 8);
	}
	return hexOf(bytes);
}

// The text on one line: control characters and line ends as '?'.
std::string oneLine(const std::string &utf8)
{
	std::string r = utf8;
	for (std::string::size_type i = 0; i < r.size(); ++i)
		if ((uint8)r[i] < 0x20 || r[i] == 0x7f) r[i] = '?';
	return r;
}

std::string token(const std::string &s)
{
	std::string r = s.empty() ? "-" : s;
	for (std::string::size_type i = 0; i < r.size(); ++i)
		if (r[i] == ' ' || (uint8)r[i] < 0x20) r[i] = '_';
	return r;
}

bool isAscii(const ucstring &s)
{
	for (ucstring::size_type i = 0; i < s.size(); ++i)
		if (s[i] >= 0x80) return false;
	return true;
}

std::string className(CClassDirectory3 &cd, const CSceneClass *sc)
{
	if (!sc) return "null";
	uint16 index;
	if (cd.findIndex(sc->classDesc()->superClassId(), sc->classDesc()->classId(), index) && cd.get(index))
		return token(cd.get(index)->displayName().toUtf8());
	return token(ucstring(sc->classDesc()->displayName()).toUtf8());
}

struct SCensus
{
	uint Utf16;
	uint Bytes;
	uint Untyped;
	SCensus()
	    : Utf16(0)
	    , Bytes(0)
	    , Untyped(0)
	{
	}
	void utf16(const char *kind, const std::string &owner, const std::string &where, const ucstring &s)
	{
		++Utf16;
		std::cout << "X utf16 " << kind << " owner=" << owner << " where=" << where << " hex=" << hexOf(s) << " text=" << oneLine(s.toUtf8()) << "\n";
	}
	void bytes(const char *kind, const std::string &owner, const std::string &where, const std::string &b)
	{
		++Bytes;
		uint replaced = 0;
		const std::string text = storedTextToUtf8(b, &replaced);
		std::cout << "X bytes " << kind << " owner=" << owner << " where=" << where << " replaced=" << replaced << " hex=" << hexOf(b) << " text=" << oneLine(text) << "\n";
	}
	void untyped(const char *form, const std::string &owner, const std::string &where, const std::vector<uint8> &raw, const std::string &text)
	{
		++Untyped;
		std::cout << "X untyped " << form << " owner=" << owner << " where=" << where << " hex=" << hexOf(raw.empty() ? NULL : &raw[0], raw.size()) << " text=" << oneLine(text) << "\n";
	}
};

// A character a name or a path is made of: printable ASCII, or a letter or sign of Latin-1.
inline bool textUnit(uint32 c)
{
	return (c >= 0x20 && c < 0x7f) || (c >= 0xa0 && c <= 0xff) || c == 0x152 || c == 0x153 || c == 0x20ac;
}

// Whether a raw chunk looks like text with a character outside ASCII, whole: UTF-16 units, or
// 8-bit characters (with or without a terminator). UTF-16: at least four characters, three of them
// ASCII letters. 8-bit: at least eight characters, seven in ten of them ASCII letters and four of
// those in a row, so that blocks of numbers do not pass (a float is four bytes that are often
// letters).
bool looksLikeText(const std::vector<uint8> &raw, std::string &form, std::string &text)
{
	if (raw.size() < 4) return false;
	// UTF-16
	if ((raw.size() & 1) == 0)
	{
		size_t units = raw.size() / 2;
		if (units > 1 && raw[raw.size() - 1] == 0 && raw[raw.size() - 2] == 0) --units;
		uint letters = 0, high = 0;
		bool ok = units >= 4;
		ucstring us;
		for (size_t i = 0; ok && i < units; ++i)
		{
			const uint32 c = (uint32)raw[i * 2] | ((uint32)raw[i * 2 + 1] << 8);
			if (!textUnit(c))
				ok = false;
			else
			{
				us += (ucchar)c;
				if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) ++letters;
				if (c >= 0x80) ++high;
			}
		}
		if (ok && letters >= 3 && high >= 1)
		{
			form = "utf16";
			text = us.toUtf8();
			return true;
		}
	}
	// 8-bit
	{
		size_t size = raw.size();
		if (raw[size - 1] == 0) --size;
		uint letters = 0, high = 0, run = 0, longest = 0;
		bool ok = size >= 8;
		for (size_t i = 0; ok && i < size; ++i)
		{
			const uint8 c = raw[i];
			// letters and digits, the letters of Latin-1, and the signs a name or a path is written with
			const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c >= 0xc0;
			if (!letter && (c == 0 || !strchr(" _-.:\\/()[]'&,!#", c)))
				ok = false;
			else
			{
				if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
				{
					++letters;
					++run;
					if (run > longest) longest = run;
				}
				else
					run = 0;
				if (c >= 0x80) ++high;
			}
		}
		if (ok && high >= 1 && longest >= 4 && letters * 10 >= size * 7)
		{
			form = "bytes";
			text = storedTextToUtf8(std::string(raw.begin(), raw.begin() + size));
			return true;
		}
	}
	return false;
}

// Every chunk under a container: the strings the library types as UTF-16, and the raw chunks
// that look like text.
void walk(SCensus &census, const CStorageContainer *container, const std::string &owner, const std::string &path, bool ownerIsNode, bool typedLater)
{
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		const std::string where = path + NLMISC::toString("%s0x%04x", path.empty() ? "" : "/", (uint32)it->first);
		if (const CStorageValue<ucstring> *us = dynamic_cast<const CStorageValue<ucstring> *>(it->second))
		{
			if (!isAscii(us->Value))
				census.utf16(ownerIsNode && it->first == 0x0962 ? "node_name" : "typed", owner, where, us->Value);
		}
		else if (const CConfigScriptMetaString *meta = dynamic_cast<const CConfigScriptMetaString *>(it->second))
		{
			// the stored definition of a scripted plugin: the names of its blocks and parameters, 8-bit
			if (!storedTextIsAscii(meta->Value)) census.bytes("script_definition", owner, where, meta->Value);
		}
		else if (const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second))
		{
			// the name of a material or a map (0x4001) and the path of a bitmap (0x1230) are listed from their typed readers
			if ((typedLater && it->first == 0x4001) || it->first == 0x1230) continue;
			std::string form, text;
			if (looksLikeText(raw->Value, form, text))
				census.untyped(form.c_str(), owner, where, raw->Value, text);
		}
		else if (it->second->isContainer())
		{
			walk(census, static_cast<const CStorageContainer *>(it->second), owner, where, false, typedLater);
		}
	}
}

} /* anonymous namespace */

int textCensus(const std::string &maxFile, CStorageOleIn &in, CSceneClassRegistry *reg, bool verbose)
{
	(void)maxFile;
	(void)verbose;
	CDllDirectory dll;
	CClassDirectory3 cd(&dll);
	CScene scene(reg, &dll, &cd);
	SCensus census;
	try
	{
		std::vector<uint8> b;
		if (!in.readStream("DllDirectory", b))
		{
			std::cout << "FAIL text-census: no DllDirectory\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			dll.serial(ss);
			walk(census, &dll, "DllDirectory", "", false, false);
			dll.parse(VersionUnknown);
		}
		if (!in.readStream("ClassDirectory3", b))
		{
			std::cout << "FAIL text-census: no ClassDirectory3\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			cd.serial(ss);
			walk(census, &cd, "ClassDirectory3", "", false, false);
			cd.parse(VersionUnknown);
		}
		if (in.readStream("Config", b))
		{
			CConfig config;
			CStorageStream ss(b);
			config.serial(ss);
			walk(census, &config, "Config", "", false, false);
		}
		if (!in.readStream("Scene", b))
		{
			std::cout << "FAIL text-census: no Scene\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			scene.serial(ss);
		}
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL text-census: " << e.what() << "\n";
		return 1;
	}
	CSceneClassContainer *ssc = scene.container();

	// Before the parse: every chunk of every object as the file has it.
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CSceneClass *sc = static_cast<CSceneClass *>(it->second);
		const bool isNode = dynamic_cast<CNodeImpl *>(sc) != NULL;
		const bool typedLater = dynamic_cast<CMtlBase *>(sc) != NULL;
		walk(census, sc, className(cd, sc), "", isNode, typedLater);
	}

	try
	{
		scene.parse(VersionUnknown);
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL text-census: parse: " << e.what() << "\n";
		return 1;
	}

	// The object that holds each parameter block, to name the block by it.
	std::map<const CSceneClass *, const CSceneClass *> blockOwner;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(static_cast<CSceneClass *>(it->second));
		if (!rm || dynamic_cast<CParamBlock2 *>(rm)) continue;
		for (uint r = 0; r < rm->nbReferences(); ++r)
		{
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(rm->getReference(r));
			if (pb2 && !blockOwner.count(pb2)) blockOwner[pb2] = rm;
		}
	}

	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CSceneClass *sc = static_cast<CSceneClass *>(it->second);
		const std::string cls = className(cd, sc);

		// the names of materials and maps, the path of a bitmap: UTF-16
		if (CMtlBase *mtl = dynamic_cast<CMtlBase *>(sc))
		{
			if (mtl->hasName())
			{
				const ucstring name = ucstring::makeFromUtf8(mtl->name());
				if (!isAscii(name)) census.utf16(sc->classDesc()->superClassId() == 0xC00 ? "material_name" : "map_name", cls, "0x4001", name);
			}
		}
		if (CBitmapTex *bitmap = dynamic_cast<CBitmapTex *>(sc))
		{
			std::string path, err;
			if (bitmap->path(path, err))
			{
				const ucstring p = ucstring::makeFromUtf8(path);
				if (!isAscii(p)) census.utf16("bitmap_path", cls, "path", p);
			}
		}

		// the application data values of the scripts: 8-bit, read up to the terminator
		CAnimatable *anim = dynamic_cast<CAnimatable *>(sc);
		STORAGE::CAppData *ad = anim ? anim->existingAppData() : NULL;
		if (ad)
		{
			for (STORAGE::CAppData::TMap::const_iterator e = ad->entries().begin(); e != ad->entries().end(); ++e)
			{
				if (!(e->first.ClassId == STORAGE::CAppData::ScriptClassId && e->first.SuperClassId == STORAGE::CAppData::ScriptSuperClassId)) continue;
				CStorageRaw *raw = e->second->value<CStorageRaw>();
				if (!raw || raw->Value.empty()) continue;
				// the text is what stands before the first NUL; what follows it is not read as text
				size_t end = 0;
				while (end < raw->Value.size() && raw->Value[end] != 0) ++end;
				const std::string value(raw->Value.begin(), raw->Value.begin() + end);
				const std::string where = NLMISC::toString("entry_%u", e->first.SubId);
				if (!storedTextIsAscii(value)) census.bytes("appdata", cls, where, value);
				bool after = false;
				for (size_t k = end; k < raw->Value.size(); ++k)
					if (raw->Value[k] >= 0x80) after = true;
				if (after)
				{
					++census.Untyped;
					std::cout << "X after_terminator appdata owner=" << cls << " where=" << where << " hex=" << hexOf(&raw->Value[0], raw->Value.size()) << " text=" << oneLine(storedTextToUtf8(value)) << "\n";
				}
			}
		}

		// the string and file name parameters of a parameter block: 8-bit
		if (CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(sc))
		{
			std::map<const CSceneClass *, const CSceneClass *>::const_iterator o = blockOwner.find(pb2);
			const std::string owner = o != blockOwner.end() ? className(cd, o->second) : std::string("ParamBlock2");
			for (size_t p = 0; p < pb2->params().size(); ++p)
			{
				const CParamBlock2::SParam &sp = pb2->params()[p];
				const uint16 base = sp.baseType();
				if (base != CParamBlock2::TYPE_STRING && base != CParamBlock2::TYPE_FILENAME) continue;
				const char *kind = base == CParamBlock2::TYPE_FILENAME ? "pb2_filename" : "pb2_string";
				if (!sp.IsTab)
				{
					if (sp.HasConstant && !storedTextIsAscii(sp.S)) census.bytes(kind, owner, NLMISC::toString("param_%u", (uint32)sp.Id), sp.S);
				}
				else
				{
					for (size_t t = 0; t < sp.TabS.size(); ++t)
						if (!storedTextIsAscii(sp.TabS[t])) census.bytes(kind, owner, NLMISC::toString("param_%u[%u]", (uint32)sp.Id, (uint32)t), sp.TabS[t]);
				}
			}
		}
	}

	std::cout << "N text utf16=" << census.Utf16 << " bytes=" << census.Bytes << " untyped=" << census.Untyped << "\n";
	std::cout << "X done\n";
	return 0;
}

/* end of file */
