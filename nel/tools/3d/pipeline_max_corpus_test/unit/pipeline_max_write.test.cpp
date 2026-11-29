/**
 * \file pipeline_max_write.test.cpp
 * \brief Unit tests of the .max write foundations: chunk-level edits on synthetic objects, and
 * the document save helper on the in-repository sample file.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The synthetic tests build the chunk bytes of one object, read them through the library, edit
 * through the typed API, write the object back and compare with the bytes the edit must give.
 * The sample file tests (nel/samples/3d/cluster_viewer/max/street.max, a file of the oldest
 * gated version, scene 0x2004) save through PMAXDOC::CMaxDocument into a scratch folder with a
 * non-ASCII name. Edits that need a whole scene with texmaps (bitmap paths, texture slots) are
 * covered by the corpus tests (mtl_write_corpus.py, NEL_GRAPHICS_DIR).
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

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/app_context.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <cstring>
#include <string>
#include <vector>

#include "../../pipeline_max/storage_ole.h"
#include "../../pipeline_max/storage_stream.h"
#include "../../pipeline_max/storage_object.h"
#include "../../pipeline_max/class_directory_3.h"
#include "../../pipeline_max/config.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/scene_class_unknown.h"
#include "../../pipeline_max/builtin/mtl_base.h"
#include "../../pipeline_max/builtin/param_block.h"
#include "../../pipeline_max/builtin/param_block_2.h"
#include "../../pipeline_max/builtin/reference_target.h"
#include "../../pipeline_max/builtin/control_keyframer.h"
#include "../../pipeline_max_export_common/max_document.h"
#include "../../pipeline_max_export_common/max_material_edit.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

NLMISC::CApplicationContext s_AppContext;

typedef std::vector<uint8> TBytes;

void put16(TBytes &b, uint16 v)
{
	b.push_back((uint8)v);
	b.push_back((uint8)(v >> 8));
}

void put32(TBytes &b, uint32 v)
{
	for (int i = 0; i < 4; ++i) b.push_back((uint8)(v >> (8 * i)));
}

void putF(TBytes &b, float f)
{
	uint32 v;
	memcpy(&v, &f, 4);
	put32(b, v);
}

void putStr(TBytes &b, const std::string &s)
{
	b.insert(b.end(), s.begin(), s.end());
}

TBytes utf16(const std::string &ascii)
{
	TBytes b;
	for (size_t i = 0; i < ascii.size(); ++i) put16(b, (uint8)ascii[i]);
	return b;
}

TBytes leaf(uint16 id, const TBytes &payload)
{
	TBytes b;
	put16(b, id);
	put32(b, (uint32)(payload.size() + 6));
	b.insert(b.end(), payload.begin(), payload.end());
	return b;
}

TBytes cont(uint16 id, const std::vector<TBytes> &children)
{
	TBytes payload;
	for (size_t i = 0; i < children.size(); ++i) payload.insert(payload.end(), children[i].begin(), children[i].end());
	TBytes b;
	put16(b, id);
	put32(b, (uint32)(payload.size() + 6) | 0x80000000u);
	b.insert(b.end(), payload.begin(), payload.end());
	return b;
}

TBytes concat(const std::vector<TBytes> &parts)
{
	TBytes b;
	for (size_t i = 0; i < parts.size(); ++i) b.insert(b.end(), parts[i].begin(), parts[i].end());
	return b;
}

// A modern ParamBlock2 record: id, type, 10 opaque bytes, flag, payload.
TBytes record(uint16 id, uint16 type, uint8 flag, const TBytes &payload)
{
	TBytes b;
	put16(b, id);
	put16(b, type);
	for (int i = 0; i < 10; ++i) b.push_back((uint8)(0x10 + i));
	b.push_back(flag);
	b.insert(b.end(), payload.begin(), payload.end());
	return leaf(0x000e, b);
}

TBytes strPayload(const std::string &s)
{
	TBytes b;
	put32(b, (uint32)(s.size() + 1));
	putStr(b, s);
	b.push_back(0);
	return b;
}

TBytes nullStrPayload()
{
	TBytes b;
	put32(b, 0xffffffffu);
	return b;
}

TBytes pb2Header(uint16 blockId, uint16 count)
{
	TBytes b;
	put32(b, 1);
	put16(b, blockId);
	put16(b, 0x2100);
	put16(b, 0x2328);
	put16(b, count);
	put32(b, 0);
	return leaf(0x0009, b);
}

template <class T>
void readObject(T &obj, const TBytes &bytes)
{
	CStorageStream ss(bytes);
	obj.serial(ss);
	obj.parse(VersionUnknown);
}

template <class T>
TBytes writeObject(T &obj)
{
	obj.clean();
	obj.build(VersionUnknown);
	obj.disown();
	CStorageStream out;
	obj.serial(out);
	TBytes b;
	out.swapBuffer(b);
	return b;
}

} /* anonymous namespace */

// ---------------------------------------------------------------------------------------------

TEST(PipelineMaxWrite, ParamBlock2StringsAndTabs)
{
	TBytes strTab;
	put32(strTab, 3);
	strTab.push_back(0x40);
	put32(strTab, 4);
	putStr(strTab, "xyz");
	strTab.push_back(0);
	strTab.push_back(0x40);
	put32(strTab, 0xffffffffu);
	strTab.push_back(0x40);
	put32(strTab, 2);
	putStr(strTab, "q");
	strTab.push_back(0);
	TBytes boolTab;
	put32(boolTab, 2);
	boolTab.push_back(0x40);
	put32(boolTab, 1);
	boolTab.push_back(0x40);
	put32(boolTab, 0);
	TBytes bytes = concat({ pb2Header(0, 4), record(0, CParamBlock2::TYPE_STRING, 0x40, strPayload("abcd")),
	    record(1, CParamBlock2::TYPE_STRING | CParamBlock2::TYPE_TAB_FLAG, 0x40, strTab),
	    record(2, CParamBlock2::TYPE_BOOL | CParamBlock2::TYPE_TAB_FLAG, 0x40, boolTab),
	    record(3, CParamBlock2::TYPE_FILENAME, 0x40, nullStrPayload()) });

	CParamBlock2 pb(nullptr);
	readObject(pb, bytes);
	std::string s, err;
	ASSERT_TRUE(pb.getString(0, s));
	EXPECT_EQ(s, "abcd");
	const CParamBlock2::SParam *tab = pb.findParam(1);
	ASSERT_TRUE(tab);
	EXPECT_TRUE(tab->TabComplete);
	ASSERT_EQ(tab->TabS.size(), 3u);
	EXPECT_EQ(tab->TabS[0], "xyz");
	EXPECT_EQ(tab->TabSNull[1], 1);
	EXPECT_EQ(tab->TabS[2], "q");
	EXPECT_TRUE(tab->TabI.empty());
	EXPECT_TRUE(pb.findParam(3)->StringNull);
	EXPECT_TRUE(pb.selfTestReencode(err)) << err;

	// Refused edits change nothing.
	EXPECT_FALSE(pb.setString(0, "caf\xc3\xa9", err));
	EXPECT_FALSE(pb.setString(0, std::string("a\0b", 3), err));
	EXPECT_FALSE(pb.setString(1, "tab", err));
	EXPECT_FALSE(pb.setTabBool(2, 2, true));
	EXPECT_FALSE(pb.setTabInt(2, 0, 5)); // a bool tab takes setTabBool
	ASSERT_TRUE(pb.getString(0, s));
	EXPECT_EQ(s, "abcd");

	EXPECT_TRUE(pb.setString(0, "R:\\graphics\\a.tga", err)) << err;
	EXPECT_TRUE(pb.setTabBool(2, 1, true));
	EXPECT_TRUE(pb.setString(3, "", err)) << err; // stays null
	EXPECT_TRUE(pb.findParam(3)->StringNull);
	TBytes boolTab2;
	put32(boolTab2, 2);
	boolTab2.push_back(0x40);
	put32(boolTab2, 1);
	boolTab2.push_back(0x40);
	put32(boolTab2, 1);
	TBytes expect = concat({ pb2Header(0, 4), record(0, CParamBlock2::TYPE_STRING, 0x40, strPayload("R:\\graphics\\a.tga")),
	    record(1, CParamBlock2::TYPE_STRING | CParamBlock2::TYPE_TAB_FLAG, 0x40, strTab),
	    record(2, CParamBlock2::TYPE_BOOL | CParamBlock2::TYPE_TAB_FLAG, 0x40, boolTab2),
	    record(3, CParamBlock2::TYPE_FILENAME, 0x40, nullStrPayload()) });
	EXPECT_EQ(writeObject(pb), expect);

	// The null form back from a text value, and the canonical form of a set value.
	CParamBlock2 pb2(nullptr);
	readObject(pb2, expect);
	EXPECT_TRUE(pb2.setString(3, "x", err));
	EXPECT_TRUE(pb2.setStringRaw(0, "abcd", false, err));
	EXPECT_TRUE(pb2.setTabBool(2, 1, false));
	TBytes back = writeObject(pb2);
	CParamBlock2 pb3(nullptr);
	readObject(pb3, back);
	EXPECT_TRUE(pb3.setStringRaw(3, "", true, err));
	EXPECT_EQ(writeObject(pb3), bytes);
}

TEST(PipelineMaxWrite, ParamBlock2BitmapContainer)
{
	TBytes bytes = concat({ pb2Header(0, 14), record(13, CParamBlock2::TYPE_BITMAP, 0x40, TBytes(1, 0)),
	    cont(0x0003, { leaf(0x1201, TBytes(70, 0)), leaf(0x1230, utf16("C:\\a.tga")), leaf(0x1240, utf16("dev")) }) });
	CParamBlock2 pb(nullptr);
	readObject(pb, bytes);
	CStorageContainer *c = pb.bitmapContainer(13);
	ASSERT_TRUE(c);
	CStorageRaw *path = dynamic_cast<CStorageRaw *>(c->findStorageObject(0x1230));
	ASSERT_TRUE(path);
	EXPECT_EQ(path->Value, utf16("C:\\a.tga"));
	EXPECT_EQ(pb.bitmapContainer(12), nullptr);
}

TEST(PipelineMaxWrite, MtlBaseName)
{
	// Name inside the 0x4000 material base (Standard, Bitmap) and bare (scripted materials).
	TBytes nested = concat({ cont(0x4000, { leaf(0x4001, utf16("Map #0")), leaf(0x4002, TBytes(4, 1)) }), leaf(0x5300, TBytes(4, 13)) });
	CMtlBase m(nullptr);
	readObject(m, nested);
	ASSERT_TRUE(m.hasName());
	EXPECT_FALSE(m.nameIsBare());
	EXPECT_EQ(m.name(), "Map #0");
	std::string err;
	EXPECT_FALSE(m.setName("\xff", err));
	EXPECT_FALSE(m.setName(std::string("a\0", 2), err));
	EXPECT_TRUE(m.setName("M\xc3\xa4t", err)) << err; // "Mät"
	EXPECT_EQ(m.name(), "M\xc3\xa4t");
	TBytes name;
	put16(name, 'M');
	put16(name, 0xe4);
	put16(name, 't');
	EXPECT_EQ(writeObject(m), concat({ cont(0x4000, { leaf(0x4001, name), leaf(0x4002, TBytes(4, 1)) }), leaf(0x5300, TBytes(4, 13)) }));

	TBytes bare = concat({ leaf(0x0010, TBytes(8, 0)), leaf(0x4001, utf16("NeL")), leaf(0x4003, TBytes(4, 0)) });
	CMtlBase b(nullptr);
	readObject(b, bare);
	EXPECT_TRUE(b.nameIsBare());
	EXPECT_TRUE(b.setName("", err));
	EXPECT_EQ(writeObject(b), concat({ leaf(0x0010, TBytes(8, 0)), leaf(0x4001, TBytes()), leaf(0x4003, TBytes(4, 0)) }));

	CMtlBase none(nullptr);
	readObject(none, concat({ leaf(0x4003, TBytes(4, 0)) }));
	EXPECT_FALSE(none.setName("x", err));
}

namespace {

TBytes linearFloatObject(const std::vector<CStorageLinFloatKey> &keys, sint32 r0, sint32 r1)
{
	TBytes def, r, table, z8(8, 0), one, k3005;
	putF(def, 0.0f);
	put32(r, (uint32)r0);
	put32(r, (uint32)r1);
	put32(one, 1);
	put32(k3005, 0x186);
	for (size_t i = 0; i < keys.size(); ++i)
	{
		put32(table, (uint32)keys[i].Time);
		put32(table, keys[i].Flags);
		putF(table, keys[i].Val);
	}
	return concat({ leaf(0x2501, def), leaf(0x2500, z8), leaf(0x3002, one), leaf(0x3003, r), cont(0x2532, {}), cont(0x2533, {}), cont(0x2534, {}),
	    leaf(0x2511, table), leaf(0x3005, k3005) });
}

CStorageLinFloatKey lk(sint32 t, uint32 f, float v)
{
	CStorageLinFloatKey k;
	k.Time = t;
	k.Flags = f;
	k.Val = v;
	return k;
}

} /* anonymous namespace */

TEST(PipelineMaxWrite, LinearFloatKeys)
{
	std::vector<CStorageLinFloatKey> keys;
	keys.push_back(lk(0, 0, 1.0f));
	keys.push_back(lk(16000, 0xf, 2.0f));
	CControlFloatLinear c(nullptr);
	readObject(c, linearFloatObject(keys, 0, 16000));
	ASSERT_EQ(c.keyCount(), 2u);
	std::string err;
	std::vector<sint32> times;
	std::vector<float> values;
	times.push_back(160);
	times.push_back(0);
	values.push_back(0);
	values.push_back(0);
	EXPECT_FALSE(c.setKeys(times, values, err)); // not increasing
	EXPECT_FALSE(c.setKeys(std::vector<CStorageLinFloatKey>(), err)); // no key
	times.clear();
	values.clear();
	times.push_back(0);
	times.push_back(8000);
	times.push_back(24000);
	values.push_back(0.5f);
	values.push_back(1.5f);
	values.push_back(3.0f);
	EXPECT_TRUE(c.setKeys(times, values, err)) << err;
	std::vector<CStorageLinFloatKey> want;
	want.push_back(lk(0, 0, 0.5f));
	want.push_back(lk(8000, 0xf, 1.5f));
	want.push_back(lk(24000, 0, 3.0f)); // added key: flags of the last stored key without selection
	EXPECT_EQ(writeObject(c), linearFloatObject(want, 0, 24000));

	CControlFloatLinear back(nullptr);
	readObject(back, linearFloatObject(want, 0, 24000));
	EXPECT_TRUE(back.setKeys(keys, err));
	EXPECT_EQ(writeObject(back), linearFloatObject(keys, 0, 16000));
}

TEST(PipelineMaxWrite, BezierFloatKeys)
{
	TBytes def, r, table, z8(8, 0), one, k3005;
	putF(def, 0.0f);
	put32(r, 0);
	put32(r, 4800);
	put32(one, 0);
	put32(k3005, 0x186);
	for (int i = 0; i < 2; ++i)
	{
		put32(table, i * 4800);
		put32(table, 0);
		putF(table, (float)i);
		putF(table, 0.25f);
		putF(table, 0.5f);
		putF(table, 7.0f);
		putF(table, 8.0f);
	}
	TBytes bytes = concat({ leaf(0x2501, def), leaf(0x2500, z8), leaf(0x3002, one), leaf(0x3003, r), cont(0x2532, {}), cont(0x2533, {}), cont(0x2534, {}),
	    leaf(0x2525, table), leaf(0x3005, k3005) });
	CControlFloatBezier c(nullptr);
	readObject(c, bytes);
	ASSERT_EQ(c.keyCount(), 2u);
	std::string err;
	EXPECT_FALSE(c.setKeyTime(0, 4800, err));
	EXPECT_FALSE(c.setKeyValue(2, 1.0f, err));
	EXPECT_TRUE(c.setKeyTime(1, 9600, err));
	EXPECT_TRUE(c.setKeyValue(0, 5.0f, err));
	sint32 r0, r1;
	ASSERT_TRUE(c.range(r0, r1));
	EXPECT_EQ(r1, 9600);
	EXPECT_EQ(c.keys()[1].InTan, 0.25f);
	EXPECT_EQ(c.keys()[1].Extra[1], 8.0f);
	EXPECT_TRUE(c.setKeyTime(1, 4800, err));
	EXPECT_TRUE(c.setKeyValue(0, 0.0f, err));
	EXPECT_EQ(writeObject(c), bytes);
}

namespace {

TBytes onOffObject(uint32 initial, const std::vector<std::pair<uint32, uint32>> &keys)
{
	std::vector<TBytes> parts;
	TBytes n;
	put32(n, (uint32)keys.size());
	parts.push_back(leaf(0x0130, n));
	for (size_t i = 0; i < keys.size(); ++i)
	{
		TBytes t, f;
		put32(t, keys[i].first);
		put32(f, keys[i].second);
		parts.push_back(leaf(0x0100, t));
		parts.push_back(leaf(0x0110, f));
	}
	TBytes s;
	put32(s, initial);
	parts.push_back(leaf(0x0140, s));
	return concat(parts);
}

} /* anonymous namespace */

TEST(PipelineMaxWrite, OnOffController)
{
	std::vector<std::pair<uint32, uint32>> keys;
	keys.push_back(std::make_pair(4800u, 1u));
	TBytes bytes = onOffObject(1, keys);
	CSceneClassUnknown<CReferenceTarget> c(nullptr, NLMISC::CClassId(0x984b8d27, 0x938f3e43), 0x9003, ucstring("On/Off"), "OnOff", ucstring("test"), ucstring("test"));
	readObject(c, bytes);
	PMAXMTL::COnOffController oo(&c);
	ASSERT_TRUE(oo.valid());
	EXPECT_TRUE(oo.initialState());
	EXPECT_TRUE(oo.stateAt(0));
	EXPECT_FALSE(oo.stateAt(4800));
	std::string err;
	std::vector<sint32> t;
	t.push_back(160);
	t.push_back(9600);
	t.push_back(12000);
	EXPECT_TRUE(oo.setToggleTimes(t, err)) << err;
	EXPECT_TRUE(oo.setInitialState(false, err));
	EXPECT_EQ(oo.toggleTimes(), t);
	// Parse-time list and orphans stay in step: what is written is the edit.
	std::vector<std::pair<uint32, uint32>> want;
	want.push_back(std::make_pair(160u, 1u)); // first key keeps its flags
	want.push_back(std::make_pair(9600u, 0u));
	want.push_back(std::make_pair(12000u, 0u));
	TBytes edited = writeObject(c);
	EXPECT_EQ(edited, onOffObject(0, want));

	CSceneClassUnknown<CReferenceTarget> d(nullptr, NLMISC::CClassId(0x984b8d27, 0x938f3e43), 0x9003, ucstring("On/Off"), "OnOff", ucstring("test"), ucstring("test"));
	readObject(d, edited);
	PMAXMTL::COnOffController od(&d);
	EXPECT_TRUE(od.setToggleTimes(std::vector<sint32>(), err));
	EXPECT_TRUE(od.setInitialState(true, err));
	EXPECT_EQ(writeObject(d), onOffObject(1, std::vector<std::pair<uint32, uint32>>()));
}

TEST(PipelineMaxWrite, PlacementValues)
{
	// The old ParamBlock of a placement: entries 0 (U offset, constant) and 1 (V offset, animated).
	TBytes f0;
	putF(f0, 0.25f);
	TBytes idx0, idx1;
	put32(idx0, 0);
	put32(idx1, 1);
	TBytes pbBytes = concat({ leaf(0x0001, TBytes(4, 0)), leaf(0x0005, TBytes(2, 0)), cont(0x0002, { leaf(0x0003, idx0), leaf(0x0100, f0) }),
	    cont(0x0002, { leaf(0x0003, idx1), leaf(0x0200, TBytes()) }) });
	CParamBlock pb(nullptr);
	readObject(pb, pbBytes);
	TBytes flags, chan;
	put32(flags, 0x50000003);
	put32(chan, 1);
	TBytes uvBytes = concat({ leaf(0x9002, flags), leaf(0x900b, chan) });
	CSceneClassUnknown<CReferenceTarget> uv(nullptr, NLMISC::CClassId(0x100, 0), 0xc20, ucstring("Placement"), "UVGen", ucstring("test"), ucstring("test"));
	readObject(uv, uvBytes);
	uv.setReference(0, &pb);
	PMAXMTL::CUVGenPlacement pl(&uv);
	ASSERT_TRUE(pl.valid());
	EXPECT_TRUE(pl.wrapU());
	EXPECT_TRUE(pl.isAnimated(PMAXMTL::CUVGenPlacement::VOffset));
	std::string err;
	EXPECT_FALSE(pl.setValue(PMAXMTL::CUVGenPlacement::VOffset, 1.0f, err));
	EXPECT_FALSE(pl.setValue(PMAXMTL::CUVGenPlacement::WAngle, 1.0f, err));
	EXPECT_FALSE(pl.setMapChannel(100, err));
	EXPECT_TRUE(pl.setValue(PMAXMTL::CUVGenPlacement::UOffset, 0.75f, err));
	EXPECT_TRUE(pl.setWrap(false, true, err));
	EXPECT_TRUE(pl.setMapChannel(2, err));
	float v;
	ASSERT_TRUE(pl.value(PMAXMTL::CUVGenPlacement::UOffset, v));
	EXPECT_EQ(v, 0.75f);
	// The placement's own chunks (its reference would need a scene to be written back).
	TBytes flags2, chan2, f1;
	put32(flags2, 0x50000002);
	put32(chan2, 2);
	putF(f1, 0.75f);
	const CStorageContainer::TStorageObjectContainer &orphans = uv.orphanedChunks();
	ASSERT_EQ(orphans.size(), 2u);
	EXPECT_EQ(dynamic_cast<CStorageRaw *>(orphans.front().second)->Value, flags2);
	EXPECT_EQ(dynamic_cast<CStorageRaw *>(orphans.back().second)->Value, chan2);
	EXPECT_EQ(writeObject(pb), concat({ leaf(0x0001, TBytes(4, 0)), leaf(0x0005, TBytes(2, 0)), cont(0x0002, { leaf(0x0003, idx0), leaf(0x0100, f1) }), cont(0x0002, { leaf(0x0003, idx1), leaf(0x0200, TBytes()) }) }));
	uv.setReference(0, nullptr);
}

namespace {

TBytes metaString(uint16 id, const std::string &s)
{
	TBytes b;
	put32(b, (uint32)(s.size() + 1));
	putStr(b, s);
	b.push_back(0);
	return leaf(id, b);
}

TBytes metaCount(uint32 n)
{
	TBytes b;
	put32(b, n);
	return leaf(0x0060, b);
}

TBytes metaInt(sint32 v)
{
	TBytes b;
	put32(b, (uint32)v);
	return leaf(0x0003, b);
}

TBytes metaParam(const std::string &name, const std::string &type)
{
	return cont(0x0007, { metaCount(2), metaString(0x0006, name), cont(0x0007, { metaCount(2), metaString(0x0006, "type"), metaString(0x0006, type) }) });
}

} /* anonymous namespace */

TEST(PipelineMaxWrite, ConfigScriptSchema)
{
	CConfigScriptHeader h;
	h.SuperClassID = 0xc00;
	h.ClassID = NLMISC::CClassId(0x64c75fec, 0x222b9eb9);
	CStorageStream hs;
	h.serial(hs);
	TBytes block = cont(0x0007, { metaCount(6), metaString(0x0006, "main"), metaInt(1), metaInt(2), cont(0x0007, { metaCount(2), metaString(0x0006, "rollout"), metaString(0x0006, "NelParams") }), metaParam("bLightMap", "boolean"), metaParam("fZBias", "float") });
	TBytes bytes = concat({ cont(0x2180, { cont(0x0040, { leaf(0x0050, hs.buffer()), cont(0x0007, { metaCount(1), block }) }) }) });
	CConfig config;
	readObject(config, bytes);
	SScriptClassDef def;
	std::string err;
	ASSERT_TRUE(PMAXMTL::nelMaterialDefinition(config, def, err)) << err;
	ASSERT_EQ(def.Blocks.size(), 1u);
	EXPECT_EQ(def.Blocks[0].Name, "main");
	EXPECT_EQ(def.Blocks[0].BlockId, 1);
	EXPECT_EQ(def.Blocks[0].RefIndex, 2);
	ASSERT_EQ(def.Blocks[0].Keywords.size(), 1u);
	EXPECT_EQ(def.Blocks[0].Keywords[0].second, "NelParams");
	uint bi = 9;
	uint16 id = 9;
	EXPECT_TRUE(def.findParam("fzbias", bi, id));
	EXPECT_EQ(bi, 0u);
	EXPECT_EQ(id, 1);
	EXPECT_EQ(def.Blocks[0].Params[0].Type, "boolean");
	EXPECT_FALSE(def.findParam("bColorVertex", bi, id));
	EXPECT_FALSE(config.findScriptClass(0xc10, NLMISC::CClassId(0x64c75fec, 0x222b9eb9), def, err));
	EXPECT_TRUE(err.empty());

	// A file without scripted plugin instances: an empty 0x2180 leaf, no definition, no error.
	CConfig empty;
	readObject(empty, concat({ leaf(0x2180, TBytes()) }));
	std::vector<SScriptClassDef> all;
	EXPECT_TRUE(empty.scriptClasses(all, err));
	EXPECT_TRUE(all.empty());
	EXPECT_FALSE(PMAXMTL::nelMaterialDefinition(empty, def, err));
	EXPECT_FALSE(err.empty());
}

TEST(PipelineMaxWrite, ClassDirectoryKeysOnSuperclass)
{
	// "Placement" and "Output" share class id (0x100, 0) under superclasses 0xc20 and 0xc40.
	std::vector<TBytes> entries;
	const uint32 sclass[2] = { 0xc20, 0xc40 };
	const char *names[2] = { "Placement", "Output" };
	for (int i = 0; i < 2; ++i)
	{
		CClassEntryHeader h;
		h.DllIndex = -1;
		h.ClassId = NLMISC::CClassId(0x100, 0);
		h.SuperClassId = sclass[i];
		CStorageStream hs;
		h.serial(hs);
		entries.push_back(cont(0x2040, { leaf(0x2060, hs.buffer()), leaf(0x2042, utf16(names[i])) }));
	}
	CClassDirectory3 cd(nullptr);
	readObject(cd, concat(entries));
	uint16 index = 99;
	ASSERT_TRUE(cd.findIndex(0xc20, NLMISC::CClassId(0x100, 0), index));
	EXPECT_EQ(index, 0);
	ASSERT_TRUE(cd.findIndex(0xc40, NLMISC::CClassId(0x100, 0), index));
	EXPECT_EQ(index, 1);
	EXPECT_FALSE(cd.findIndex(0xc30, NLMISC::CClassId(0x100, 0), index));
	EXPECT_EQ(writeObject(cd), concat(entries));
}

TEST(PipelineMaxWrite, StorageIndexOfUnknownObjectThrows)
{
	CSceneClassContainer c(nullptr, nullptr, nullptr, nullptr);
	CMtlBase m(nullptr);
	EXPECT_THROW(c.getOrCreateStorageIndex(&m), EStorage);
	uint32 index;
	EXPECT_FALSE(c.findStorageIndex(&m, index));
}

// ---------------------------------------------------------------------------------------------
// The document helper on the sample file

namespace {

struct SStreams
{
	std::vector<std::pair<std::string, TBytes>> S;
	bool operator==(const SStreams &o) const { return S == o.S; }
};

SStreams readStreams(const std::string &path)
{
	SStreams r;
	CStorageOleIn in;
	EXPECT_TRUE(in.open(path)) << path;
	for (size_t i = 0; i < in.streamNames().size(); ++i)
	{
		r.S.push_back(std::make_pair(in.streamNames()[i], TBytes()));
		in.readStream(in.streamNames()[i], r.S.back().second);
	}
	return r;
}

class CSampleFile : public ::testing::Test
{
protected:
	void SetUp() override
	{
		m_Sample = PIPELINE_MAX_TEST_SAMPLE;
		// A folder name outside ASCII: the reader, the writer and the replace take UTF-8 paths.
		m_Dir = std::string(PIPELINE_MAX_TEST_SCRATCH) + "/\xc3\xa9"
		                                                 "dit\xc3\xa9_"
		    + ::testing::UnitTest::GetInstance()->current_test_info()->name() + "/";
		NLMISC::CFile::createDirectoryTree(m_Dir);
		m_File = m_Dir + "street.max";
		if (NLMISC::CFile::fileExists(m_File)) NLMISC::CFile::deleteFile(m_File);
		if (NLMISC::CFile::fileExists(m_File + ".bak")) NLMISC::CFile::deleteFile(m_File + ".bak");
		ASSERT_TRUE(NLMISC::CFile::copyFile(m_File, m_Sample));
		m_Orig = readStreams(m_Sample);
	}
	void TearDown() override
	{
		std::vector<std::string> files;
		NLMISC::CPath::getPathContent(m_Dir, false, false, true, files);
		for (size_t i = 0; i < files.size(); ++i) NLMISC::CFile::deleteFile(files[i]);
		NLMISC::CFile::deleteDirectory(m_Dir);
	}
	std::string m_Sample, m_Dir, m_File;
	SStreams m_Orig;
};

} /* anonymous namespace */

TEST_F(CSampleFile, NullSaveIsIdentical)
{
	PMAXDOC::CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	EXPECT_EQ(doc.sceneVersion(), 0x2004);
	ASSERT_TRUE(doc.isWritable(err)) << err;
	EXPECT_TRUE(doc.config() != nullptr) << doc.configError();
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_TRUE(readStreams(m_File) == m_Orig);
	// The first save keeps the file as it was.
	ASSERT_TRUE(NLMISC::CFile::fileExists(m_File + ".bak"));
	EXPECT_TRUE(readStreams(m_File + ".bak") == m_Orig);
	std::string why;
	EXPECT_FALSE(doc.changedOnDisk(why)) << why;
	// A second save still writes the same streams, and the backup is not replaced.
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_TRUE(readStreams(m_File) == m_Orig);
	ASSERT_TRUE(doc.saveCopy(m_Dir + "copy.max", err)) << err;
	EXPECT_TRUE(readStreams(m_Dir + "copy.max") == m_Orig);
}

TEST_F(CSampleFile, ChangedOnDiskIsNotOverwritten)
{
	PMAXDOC::CMaxDocument doc;
	std::string err, why;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	// Another program writes the file.
	{
		FILE *f = NLMISC::nlfopen(m_File, "ab");
		ASSERT_TRUE(f);
		fputc(0, f);
		fclose(f);
	}
	EXPECT_TRUE(doc.changedOnDisk(why));
	EXPECT_FALSE(doc.save(err));
	EXPECT_NE(err.find("changed on disk"), std::string::npos) << err;
	EXPECT_EQ(NLMISC::CFile::getFileSize(m_File), NLMISC::CFile::getFileSize(m_Sample) + 1);
	PMAXDOC::CMaxDocument::SSaveOptions opt;
	opt.OverwriteChanged = true;
	ASSERT_TRUE(doc.save(err, opt)) << err;
	EXPECT_TRUE(readStreams(m_File) == m_Orig);
}

TEST_F(CSampleFile, UnknownStreamIsCarried)
{
	// The same file with one more root-level stream.
	{
		CStorageOleIn in;
		ASSERT_TRUE(in.open(m_Sample));
		CStorageOleOut out;
		for (size_t i = 0; i < m_Orig.S.size(); ++i) out.addStream(m_Orig.S[i].first, m_Orig.S[i].second);
		out.addStream("NelTestExtra", TBytes(5000, 0x5a));
		uint8 id[16];
		if (in.getClassId(id)) out.setClassId(id);
		ASSERT_TRUE(out.write(m_File));
	}
	SStreams before = readStreams(m_File);
	PMAXDOC::CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_TRUE(readStreams(m_File) == before);
}

TEST_F(CSampleFile, NameAndStringEdits)
{
	std::string err;
	uint32 mtlIndex = 0, pbIndex = 0;
	uint16 strId = 0;
	std::string oldName;
	{
		PMAXDOC::CMaxDocument doc;
		ASSERT_TRUE(doc.load(m_File, err)) << err;
		CSceneClassContainer *c = doc.scene()->container();
		bool haveName = false, haveStr = false;
		for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		{
			CMtlBase *mb = dynamic_cast<CMtlBase *>(c->getByStorageIndex(i));
			if (!haveName && mb && mb->hasName() && !mb->name().empty())
			{
				mtlIndex = i;
				oldName = mb->name();
				haveName = true;
				EXPECT_TRUE(mb->setName(oldName + " \xc3\xa9", err)) << err;
			}
			CParamBlock2 *pb = dynamic_cast<CParamBlock2 *>(c->getByStorageIndex(i));
			if (!haveStr && pb)
				for (size_t k = 0; k < pb->params().size() && !haveStr; ++k)
				{
					const CParamBlock2::SParam &p = pb->params()[k];
					if (!p.IsTab && p.HasConstant && p.StringNull)
					{
						pbIndex = i;
						strId = p.Id;
						haveStr = true;
						EXPECT_TRUE(pb->setString(strId, "R:\\graphics\\test.tga", err)) << err;
					}
				}
		}
		ASSERT_TRUE(haveName && haveStr);
		ASSERT_TRUE(doc.save(err)) << err;
		// The document is usable after the save.
		CMtlBase *mb = dynamic_cast<CMtlBase *>(doc.scene()->container()->getByStorageIndex(mtlIndex));
		EXPECT_EQ(mb->name(), oldName + " \xc3\xa9");
	}
	SStreams edited = readStreams(m_File);
	for (size_t i = 0; i < m_Orig.S.size(); ++i)
	{
		if (m_Orig.S[i].first == "Scene") EXPECT_NE(edited.S[i].second, m_Orig.S[i].second);
		else EXPECT_EQ(edited.S[i].second, m_Orig.S[i].second) << m_Orig.S[i].first;
	}
	{
		PMAXDOC::CMaxDocument doc;
		ASSERT_TRUE(doc.load(m_File, err)) << err;
		CMtlBase *mb = dynamic_cast<CMtlBase *>(doc.scene()->container()->getByStorageIndex(mtlIndex));
		CParamBlock2 *pb = dynamic_cast<CParamBlock2 *>(doc.scene()->container()->getByStorageIndex(pbIndex));
		ASSERT_TRUE(mb && pb);
		EXPECT_EQ(mb->name(), oldName + " \xc3\xa9");
		std::string s;
		EXPECT_TRUE(pb->getString(strId, s));
		EXPECT_EQ(s, "R:\\graphics\\test.tga");
		EXPECT_TRUE(mb->setName(oldName, err));
		EXPECT_TRUE(pb->setStringRaw(strId, "", true, err));
		ASSERT_TRUE(doc.save(err)) << err;
	}
	EXPECT_TRUE(readStreams(m_File) == m_Orig);
}

/* end of file */
