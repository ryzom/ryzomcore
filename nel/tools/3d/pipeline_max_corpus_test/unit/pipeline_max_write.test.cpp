/**
 * \file pipeline_max_write.test.cpp
 * \brief Unit tests of the .max write foundations: chunk-level edits on synthetic objects, and
 * the document save helper on the in-repository sample file.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The synthetic tests build the chunk bytes of one object, read them through the library, edit
 * through the typed API, write the object back and compare with the bytes the edit must give.
 * The sample file tests (nel/samples/3d/cluster_viewer/max/street.max, a file of the Scene version
 * 0x2004, with names and null strings and no material of the edited kinds) save through
 * PIPELINE::MAX::CMaxDocument into a scratch folder with a non-ASCII name: the saves, with changes
 * made to the raw bytes of a name, and the refusal of every typed edit on that version. The edits
 * refuse files other than 0x200e and 0x2012 (CSceneClass::layoutVersionKnown); they are covered by
 * the synthetic tests and by the corpus tests (mtl_write_corpus.py, NEL_GRAPHICS_DIR), whose files
 * are all of those versions. One test renames a node of a file of the corpus when NEL_GRAPHICS_DIR
 * names its graphics folder (skipped otherwise): the saved file loaded again, every other stream,
 * object and chunk compared, the old name giving the file back.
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
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "../../pipeline_max/storage_ole.h"
#include "../../pipeline_max/storage_stream.h"
#include "../../pipeline_max/storage_object.h"
#include "../../pipeline_max/class_directory_3.h"
#include "../../pipeline_max/config.h"
#include "../../pipeline_max/dll_directory.h"
#include "../../pipeline_max/full_registry.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/scene_class_unknown.h"
#include "../../pipeline_max/builtin/mtl_base.h"
#include "../../pipeline_max/builtin/param_block.h"
#include "../../pipeline_max/builtin/param_block_2.h"
#include "../../pipeline_max/builtin/reference_target.h"
#include "../../pipeline_max/builtin/control_keyframer.h"
#include "../../pipeline_max/builtin/control_on_off.h"
#include "../../pipeline_max/builtin/control_transform.h"
#include "../../pipeline_max/builtin/std_uv_gen.h"
#include "../../pipeline_max/builtin/nel_mtl.h"
#include "../../pipeline_max/builtin/geom_object.h"
#include "../../pipeline_max/builtin/node_impl.h"
#include "../../pipeline_max/builtin/storage/app_data.h"
#include "../../pipeline_max/builtin/storage/geom_buffers.h"
#include "../../pipeline_max/max_document.h"
#include "../../pipeline_max/tool_stamp.h"
#include "../../pipeline_max/test_scene/unordered_keys.h"
#include "../../pipeline_max_export_common/max_scene.h"

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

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

	// A text outside ASCII is stored in the Windows-1252 code page; a character that code page cannot
	// hold is stored as the replacement character, which the write counts. The text reads back as stored.
	uint replaced = 7;
	EXPECT_TRUE(pb.setString(0, "caf\xc3\xa9", err, &replaced)) << err;
	EXPECT_EQ(replaced, 0u);
	ASSERT_TRUE(pb.getString(0, s));
	EXPECT_EQ(s, "caf\xe9");
	ASSERT_TRUE(pb.getText(0, s));
	EXPECT_EQ(s, "caf\xc3\xa9");
	EXPECT_TRUE(pb.setString(0, "\xc5\x82\xc3\xb3"
	                            "d\xc5\xba",
	    err, &replaced))
	    << err;
	EXPECT_EQ(replaced, 2u);
	ASSERT_TRUE(pb.getText(0, s));
	EXPECT_EQ(s, "_\xc3\xb3"
	             "d_");
	ASSERT_TRUE(pb.tabText(1, 0, s));
	EXPECT_EQ(s, "xyz");
	EXPECT_FALSE(pb.tabText(1, 3, s));
	EXPECT_FALSE(pb.tabText(0, 0, s));
	EXPECT_TRUE(pb.setString(0, "abcd", err)) << err;

	// Refused edits change nothing.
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
	EXPECT_EQ(c.keys()[1].OutLen, 8.0f);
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
	COnOffController c(nullptr);
	readObject(c, bytes);
	COnOffController &oo = c;
	ASSERT_TRUE(oo.valid());
	EXPECT_TRUE(oo.initialState());
	EXPECT_TRUE(oo.stateAt(0));
	// (the probe P_key_eval: the state is another from the very tick of a key)
	EXPECT_TRUE(oo.stateAt(4799));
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

	COnOffController d(nullptr);
	readObject(d, edited);
	COnOffController &od = d;
	EXPECT_TRUE(od.setToggleTimes(std::vector<sint32>(), err));
	EXPECT_TRUE(od.setInitialState(true, err));
	EXPECT_EQ(writeObject(d), onOffObject(1, std::vector<std::pair<uint32, uint32>>()));

	// The keys put back with their flags give the bytes back
	COnOffController e(nullptr);
	readObject(e, bytes);
	const std::vector<sint32> times = e.toggleTimes();
	const std::vector<uint32> flags = e.keyFlags();
	ASSERT_EQ(flags.size(), 1u);
	EXPECT_EQ(flags[0], 1u);
	EXPECT_TRUE(e.setToggleTimes(t, err));
	EXPECT_TRUE(e.setToggleKeys(times, flags, err)) << err;
	EXPECT_FALSE(e.setToggleKeys(times, std::vector<uint32>(), err));
	EXPECT_EQ(writeObject(e), bytes);

	// Chunks of another layout are not read, and say why
	TBytes broken = concat({ leaf(0x0130, TBytes(4, 1)), leaf(0x0140, TBytes(4, 0)) });
	COnOffController b(nullptr);
	readObject(b, broken);
	EXPECT_FALSE(b.valid());
	EXPECT_FALSE(b.layoutError().empty());
	bool state;
	EXPECT_FALSE(b.stateAt(0, state));
	EXPECT_FALSE(b.setStateAtFileTime(true, err));
	EXPECT_EQ(writeObject(b), broken);
}

// An On/Off controller of the test scene in the scene read at another time than tick 0: its state is that of its toggle (at
// frame 10) there, and an edit of the state gives it there. In a file that does not store its time a controller with keys has
// no state, and takes none
TEST(PipelineMaxWrite, OnOffControllerAtATime)
{
	CMaxDocument doc(fullSceneClassRegistry());
	std::string err;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err, false)) << err;
	CScene *scene = doc.scene();
	COnOffController *c = nullptr;
	for (uint32 i = 0; i < scene->container()->storageObjectCount() && !c; ++i)
	{
		c = dynamic_cast<COnOffController *>(scene->container()->getByStorageIndex(i));
		if (c && (!c->valid() || c->keyCount() != 1)) c = nullptr;
	}
	ASSERT_TRUE(c != nullptr);
	ASSERT_EQ(1600, c->toggleTimes()[0]);
	const bool initial = c->initialState();
	const uint32 frames[] = { 0, 9, 10, 25 };
	bool state;
	for (size_t i = 0; i < sizeof(frames) / sizeof(frames[0]); ++i)
	{
		ASSERT_TRUE(scene->setGivenFrame(frames[i], err)) << err;
		ASSERT_TRUE(c->stateAtFileTime(state));
		EXPECT_EQ(frames[i] < 10 ? initial : !initial, state) << frames[i];
	}
	EXPECT_TRUE(c->setStateAtFileTime(!initial, err)) << err;
	EXPECT_EQ(initial, c->initialState()) << "it has that state there already";
	EXPECT_TRUE(c->setStateAtFileTime(initial, err)) << err;
	EXPECT_EQ(!initial, c->initialState());
	ASSERT_TRUE(c->stateAtFileTime(state));
	EXPECT_EQ(initial, state);

	scene->clearGivenFrame();
	scene->readFileTime(static_cast<const std::vector<uint8> *>(NULL));
	try
	{
		c->stateAtFileTime(state);
		ADD_FAILURE() << "a state at a time that is not known";
	}
	catch (const EValueAtTime &e)
	{
		EXPECT_FALSE(e.TimeKnown);
		EXPECT_NE(std::string::npos, e.text().find("has no value at the time of its file that the tools read: the file has no Config stream, which stores the "
		                                           "time it was saved at. Read the file at frame 0, or save it again, which stores its time"))
		    << e.text();
	}
	EXPECT_FALSE(c->setStateAtFileTime(true, err));
	EXPECT_EQ("the state of the On/Off controller at the time of the file is not known: the file has no Config stream, which stores the time it was "
	          "saved at",
	    err);
	ASSERT_TRUE(scene->setGivenFrame(0, err)) << err;
	EXPECT_TRUE(c->stateAtFileTime(state));
	EXPECT_EQ(!initial, state);
}

namespace {

/// The chunks of a Look At controller (without its references) as the probe P_lookat's file A_axes.max holds them: 0x2045 and
/// 0x2047 of every reference maker, 0x7230 and 0x7231, the axis (0x0100), the target as the up node (0x0201), the empty chunk
/// 0x0110 when the axis is flipped, then the chunks given
TBytes lookAtObject(uint32 axis, bool flip, uint8 upNode, const TBytes &after)
{
	TBytes zero4(4, 0), k0, k1, c0, a, u;
	put32(k0, 4);
	put32(k0, 0);
	put32(k1, 4);
	put32(k1, 0xf);
	put32(c0, 0x1c0);
	put32(a, axis);
	u.push_back(upNode);
	std::vector<TBytes> parts;
	parts.push_back(leaf(0x2045, zero4));
	parts.push_back(cont(0x2047, { cont(0x2048, { leaf(0x2700, k0) }), cont(0x2049, { leaf(0x2700, k1) }), leaf(0x204a, TBytes()) }));
	parts.push_back(leaf(0x7230, c0));
	parts.push_back(leaf(0x7231, c0));
	parts.push_back(leaf(0x0100, a));
	parts.push_back(leaf(0x0201, u));
	if (flip)
		parts.push_back(leaf(0x0110, TBytes()));
	parts.push_back(after);
	return concat(parts);
}

} /* anonymous namespace */

// The settings of a Look At controller for each setting the probe P_lookat gave one (the axis X, Y and Z, the flipped X and Z,
// the target as the up node) are read, and the controller is written back byte for byte. A flip chunk that is not empty, an up
// node setting other than 0 and 1, or a chunk of its own the class does not know after them leaves the settings unread, and the
// bytes still come back. Before, the claim stopped at the flip chunk, which was left unread: a flipped axis read as unflipped.
TEST(PipelineMaxWrite, LookAtSettings)
{
	struct SCase
	{
		const char *Node;
		uint32 Axis;
		bool Flip;
		uint8 UpNode;
	};
	const SCase cases[] = { { "A_default", 2, false, 0 }, { "A_x", 0, false, 0 }, { "A_y", 1, false, 0 }, { "A_z", 2, false, 0 }, { "A_xFlip", 0, true, 0 },
		{ "A_zFlip", 2, true, 0 }, { "A_upNode", 2, false, 1 } };
	for (const SCase &c : cases)
	{
		const TBytes bytes = lookAtObject(c.Axis, c.Flip, c.UpNode, TBytes());
		CControlLookAt la(nullptr);
		readObject(la, bytes);
		uint32 axis = 99;
		bool flip = !c.Flip, upNode = c.UpNode == 0;
		ASSERT_TRUE(la.axisSettings(axis, flip, upNode)) << c.Node;
		EXPECT_EQ(axis, c.Axis) << c.Node;
		EXPECT_EQ(flip, c.Flip) << c.Node;
		EXPECT_EQ(upNode, c.UpNode != 0) << c.Node;
		EXPECT_TRUE(la.orphanedChunks().empty()) << c.Node;
		EXPECT_EQ(writeObject(la), bytes) << c.Node;
	}
	struct SUnknown
	{
		const char *What;
		TBytes Bytes;
	};
	const SUnknown unknown[] = { { "a flip chunk with a byte", lookAtObject(2, false, 0, leaf(0x0110, TBytes(1, 0))) },
		{ "the up node setting 2", lookAtObject(2, false, 2, TBytes()) }, { "a chunk of its own after the settings", lookAtObject(2, true, 0, leaf(0x0120, TBytes(4, 0))) } };
	for (const SUnknown &u : unknown)
	{
		CControlLookAt la(nullptr);
		readObject(la, u.Bytes);
		uint32 axis = 0;
		bool flip = false, upNode = false;
		EXPECT_FALSE(la.axisSettings(axis, flip, upNode)) << u.What;
		EXPECT_EQ(writeObject(la), u.Bytes) << u.What;
	}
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
	CStdUVGen uv(nullptr);
	readObject(uv, uvBytes);
	uv.setReference(0, &pb);
	CStdUVGen &pl = uv;
	ASSERT_TRUE(pl.valid());
	EXPECT_TRUE(pl.wrapU());
	EXPECT_TRUE(pl.isAnimated(CStdUVGen::VOffset));
	std::string err;
	EXPECT_FALSE(pl.setValue(CStdUVGen::VOffset, 1.0f, err));
	EXPECT_FALSE(pl.setValue(CStdUVGen::WAngle, 1.0f, err));
	EXPECT_FALSE(pl.setMapChannel(100, err));
	EXPECT_TRUE(pl.setValue(CStdUVGen::UOffset, 0.75f, err));
	EXPECT_TRUE(pl.setWrap(false, true, err));
	EXPECT_TRUE(pl.setMapChannel(2, err));
	float v;
	ASSERT_TRUE(pl.value(CStdUVGen::UOffset, v));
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

TEST(PipelineMaxWrite, PlacementSettingsBesideTheCoordinates)
{
	// A placement as nearly all are: nothing to say of it
	TBytes flags, chan, zero, four;
	put32(flags, 0x50000003);
	put32(chan, 1);
	put32(zero, 0);
	put32(four, 4);
	const TBytes usualBytes = concat({ leaf(0x9002, flags), leaf(0x9003, zero), leaf(0x9009, four), leaf(0x9005, zero), leaf(0x9006, zero), leaf(0x900b, chan) });
	CStdUVGen usual(nullptr);
	readObject(usual, usualBytes);
	// (every setting the placement stores away from what a map has as it is made)
	const auto settingsOf = [](const CStdUVGen &uv) {
		std::vector<std::string> said;
		for (uint s = 0; s < CStdUVGen::NumSettings; ++s)
		{
			std::string text;
			if (uv.setting((CStdUVGen::TSetting)s, text))
				said.push_back(text);
		}
		return said;
	};
	std::vector<std::string> said = settingsOf(usual);
	EXPECT_TRUE(said.empty());
	EXPECT_FALSE(usual.mirrorU());
	EXPECT_FALSE(usual.mirrorV());
	uint32 v = 99;
	ASSERT_TRUE(usual.storedSetting(0x9009, v));
	EXPECT_EQ(v, 4u);
	ASSERT_TRUE(usual.storedSetting(0x9003, v));
	EXPECT_EQ(v, 0u);
	EXPECT_FALSE(usual.storedSetting(0x900b, v)); // the map channel has its own reader
	EXPECT_EQ(CStdUVGen::usualSetting(0x9009), 4u);
	EXPECT_EQ(CStdUVGen::usualSetting(0x9005), 0u);

	// The two placements of the corpus with flags 0x50000006 (U mirror: bit 2 beside the V tile bit), and the 73 with
	// 0x9003 = 2 and 0x9005 = 1 (an Environ map with the WU axes): each is named, and the bytes stay as they were read
	TBytes mirrored, two, one;
	put32(mirrored, 0x50000006);
	put32(two, 2);
	put32(one, 1);
	const TBytes oddBytes = concat({ leaf(0x9002, mirrored), leaf(0x9003, two), leaf(0x9009, four), leaf(0x9005, one), leaf(0x9006, zero), leaf(0x900b, chan) });
	CStdUVGen odd(nullptr);
	readObject(odd, oddBytes);
	EXPECT_TRUE(odd.mirrorU());
	EXPECT_FALSE(odd.mirrorV());
	EXPECT_FALSE(odd.wrapU());
	EXPECT_TRUE(odd.wrapV());
	said = settingsOf(odd);
	ASSERT_EQ(said.size(), 3u);
	EXPECT_EQ(said[0], "U mirror");
	EXPECT_EQ(said[1], "UVW axes WU");
	EXPECT_EQ(said[2], "Environ mapping (screen)");
	EXPECT_EQ(writeObject(odd), oddBytes);

	// The other settings, as a file saved with each one set stores them: V mirror (bit 3), noise on and animated (bits
	// 4 and 5), real-world scale (bit 27), the VW axes, a spherical Environ map, a Texture map on the vertex colour
	// channel, show map on back off (an empty chunk), and bit 29, which no setting sets
	TBytes every, three;
	put32(every, 0x68000039);
	put32(three, 3);
	CStdUVGen all(nullptr);
	readObject(all, concat({ leaf(0x9002, every), leaf(0x9003, one), leaf(0x9009, one), leaf(0x9005, one), leaf(0x9006, two), leaf(0x9008, TBytes()), leaf(0x900b, chan) }));
	EXPECT_TRUE(all.mirrorV());
	EXPECT_FALSE(all.mirrorU());
	said = settingsOf(all);
	ASSERT_EQ(said.size(), 8u);
	EXPECT_EQ(said[0], "V mirror");
	EXPECT_EQ(said[1], "noise, animated");
	EXPECT_EQ(said[2], "real-world scale");
	EXPECT_EQ(said[3], "UVW axes VW");
	EXPECT_EQ(said[4], "Environ mapping (spherical)");
	EXPECT_EQ(said[5], "Texture mapping vertex colour channel");
	EXPECT_EQ(said[6], "show map on back off");
	EXPECT_EQ(said[7], "flags bit 29");
	// Noise on alone is noise; noise animated alone (bit 5, as the file saved with that switch alone stores it) changes
	// nothing while noise is off, and is no setting
	TBytes noiseOn, noiseAnimatedOnly;
	put32(noiseOn, 0x50000013);
	put32(noiseAnimatedOnly, 0x50000023);
	CStdUVGen noisy(nullptr);
	readObject(noisy, concat({ leaf(0x9002, noiseOn), leaf(0x900b, chan) }));
	said = settingsOf(noisy);
	ASSERT_EQ(said.size(), 1u);
	EXPECT_EQ(said[0], "noise");
	CStdUVGen still(nullptr);
	readObject(still, concat({ leaf(0x9002, noiseAnimatedOnly), leaf(0x900b, chan) }));
	EXPECT_TRUE(settingsOf(still).empty());
	// (a Texture map keeps an Environ mapping it does not use: 74 placements of the corpus have 0x9009 = 1 so)
	CStdUVGen kept(nullptr);
	readObject(kept, concat({ leaf(0x9002, flags), leaf(0x9003, zero), leaf(0x9009, one), leaf(0x9005, zero), leaf(0x9006, three), leaf(0x900b, chan) }));
	said = settingsOf(kept);
	ASSERT_EQ(said.size(), 1u);
	EXPECT_EQ(said[0], "Texture mapping planar from world XYZ");

	// A placement that stores none of the four chunks (the layout of the placement test above): no setting is read
	CStdUVGen bare(nullptr);
	readObject(bare, concat({ leaf(0x9002, flags), leaf(0x900b, chan) }));
	EXPECT_FALSE(bare.storedSetting(0x9003, v));
	EXPECT_TRUE(settingsOf(bare).empty());
}

namespace {

// The buffers of a poly mesh: a quad on the vertices 3 0 4 1 (cut from its corner 0 to its corner 2), a triangle on
// the vertices 2 4 0 and, with withEmpty, a face without a vertex; then the channel count (0x0120) and the chunks
// given
TBytes polyBuffers(const std::vector<TBytes> &chunks, bool withEmpty = false, const TBytes &count = TBytes())
{
	TBytes verts;
	put32(verts, 5);
	for (uint32 i = 0; i < 5; ++i)
	{
		put32(verts, 0);
		putF(verts, (float)i);
		putF(verts, (float)(i * i));
		putF(verts, 0.f);
	}
	TBytes faces;
	put32(faces, withEmpty ? 3 : 2);
	for (uint32 v : { 4u, 3u, 0u, 4u, 1u })
		put32(faces, v);
	put16(faces, 0x0020);
	put32(faces, 0);
	put32(faces, 2);
	for (uint32 v : { 3u, 2u, 4u, 0u })
		put32(faces, v);
	put16(faces, 0x0000);
	if (withEmpty)
	{
		put32(faces, 0);
		put16(faces, 0x0000);
	}
	TBytes two;
	put32(two, 2);
	std::vector<TBytes> parts;
	parts.push_back(leaf(0x0100, verts));
	parts.push_back(leaf(0x011a, faces));
	parts.push_back(count.empty() ? leaf(0x0120, two) : count);
	parts.insert(parts.end(), chunks.begin(), chunks.end());
	return concat(parts);
}

TBytes u32Leaf(uint16 id, uint32 v)
{
	TBytes b;
	put32(b, v);
	return leaf(id, b);
}

// The map vertices: a count, then the vertices (vertex i at (base + i / 8, 1 - i / 8, 0))
TBytes mapVertsLeaf(uint32 count, float base = 0.f, uint32 stored = ~0u)
{
	TBytes b;
	put32(b, count);
	for (uint32 i = 0; i < (stored == ~0u ? count : stored); ++i)
	{
		putF(b, base + 0.125f * (float)i);
		putF(b, 1.f - 0.125f * (float)i);
		putF(b, 0.f);
	}
	return leaf(0x0128, b);
}

TBytes mapFacesLeaf(const std::vector<uint32> &words)
{
	TBytes b;
	for (size_t i = 0; i < words.size(); ++i)
		put32(b, words[i]);
	return leaf(0x012b, b);
}

// The map faces of a channel that fits polyBuffers: the quad, then the triangle
const std::vector<uint32> s_GoodFaces = { 4, 5, 1, 0, 2, 3, 0, 4, 2 };

TBytes polyChannel(uint32 index, uint32 mapVerts, const std::vector<uint32> &faces = s_GoodFaces, float base = 0.f)
{
	return concat({ u32Leaf(0x0124, index), mapVertsLeaf(mapVerts, base), mapFacesLeaf(faces) });
}

// The map channels of buffers read from bytes, then the check that the buffers write back as read
struct CPolyRead
{
	explicit CPolyRead(const TBytes &bytes)
	    : Bytes(bytes)
	{
		readObject(Buffers, bytes);
		Buffers.polyMapChannels(Channels);
	}
	~CPolyRead() { EXPECT_EQ(writeObject(Buffers), Bytes) << "the buffers are not written back as read"; }
	TBytes Bytes;
	STORAGE::CGeomBuffers Buffers;
	std::vector<STORAGE::CGeomBuffers::CPolyMapChannelView> Channels;
};

// The problem of the one map channel of buffers
std::string polyProblem(const std::vector<TBytes> &chunks, bool withEmpty = false, const TBytes &count = TBytes())
{
	CPolyRead r(polyBuffers(chunks, withEmpty, count));
	EXPECT_EQ(r.Channels.size(), 1u);
	return r.Channels.empty() ? std::string("no channel") : r.Channels[0].Problem;
}

std::vector<uint32> flat(const std::vector<STORAGE::CGeomTriIndex> &tris)
{
	std::vector<uint32> r;
	for (size_t i = 0; i < tris.size(); ++i)
	{
		r.push_back(tris[i].a);
		r.push_back(tris[i].b);
		r.push_back(tris[i].c);
	}
	return r;
}

} /* anonymous namespace */

TEST(PipelineMaxWrite, PolyMapChannels)
{
	// Two channels: each group takes the map vertices and faces that follow its index
	{
		CPolyRead r(polyBuffers({ polyChannel(0, 3, { 4, 0, 1, 2, 0, 3, 2, 1, 0 }, 0.5f), polyChannel(2, 6) }));
		ASSERT_EQ(r.Channels.size(), 2u);
		const STORAGE::CGeomBuffers::CPolyMapChannelView &c0 = r.Channels[0], &c2 = r.Channels[1];
		EXPECT_TRUE(c0.HasIndex && c2.HasIndex);
		EXPECT_EQ(c0.Channel, 0);
		EXPECT_EQ(c2.Channel, 2);
		EXPECT_EQ(c0.Problem, std::string());
		EXPECT_EQ(c2.Problem, std::string());
		ASSERT_TRUE(c0.Verts && c0.Faces && c2.Verts && c2.Faces);
		ASSERT_EQ(c0.Verts->size(), 3u);
		EXPECT_EQ((*c0.Verts)[2], NLMISC::CVector(0.75f, 0.75f, 0.f));
		ASSERT_EQ(c2.Verts->size(), 6u);
		EXPECT_EQ((*c2.Verts)[5], NLMISC::CVector(0.625f, 0.375f, 0.f));
		ASSERT_EQ(c0.Faces->size(), 2u);
		EXPECT_EQ((*c0.Faces)[0], (std::vector<uint32> { 0, 1, 2, 0 }));
		EXPECT_EQ((*c0.Faces)[1], (std::vector<uint32> { 2, 1, 0 }));
		ASSERT_EQ(c2.Faces->size(), 2u);
		EXPECT_EQ((*c2.Faces)[0], (std::vector<uint32> { 5, 1, 0, 2 }));
		EXPECT_EQ((*c2.Faces)[1], (std::vector<uint32> { 0, 4, 2 }));

		// The triangles by corner, and by vertex through the corners: the quad 3 0 4 1 cut from its corner 0 to its
		// corner 2 gives the corners (0 1 2) and (2 3 0), the triangle 2 4 0 its corners in their order (0 1 2), as the
		// modelling program gives them (PolyFaceTriangles)
		const std::vector<STORAGE::CGeomPolyFaceInfo> *faces = r.Buffers.polyFaces();
		ASSERT_TRUE(faces && faces->size() == 2);
		std::vector<STORAGE::CGeomTriIndex> tris, corners;
		CGeomObject::triangulatePolyFaceCorners(corners, (*faces)[0]);
		CGeomObject::triangulatePolyFace(tris, (*faces)[0]);
		EXPECT_EQ(flat(corners), (std::vector<uint32> { 0, 1, 2, 2, 3, 0 }));
		EXPECT_EQ(flat(tris), (std::vector<uint32> { 3, 0, 4, 4, 1, 3 }));
		corners.clear();
		tris.clear();
		CGeomObject::triangulatePolyFaceCorners(corners, (*faces)[1]);
		CGeomObject::triangulatePolyFace(tris, (*faces)[1]);
		EXPECT_EQ(flat(corners), (std::vector<uint32> { 0, 1, 2 }));
		EXPECT_EQ(flat(tris), (std::vector<uint32> { 2, 4, 0 }));
	}

	// A negative index is a hidden channel: read as such, without a problem
	{
		CPolyRead r(polyBuffers({ polyChannel(0xffffffffu, 6) }));
		ASSERT_EQ(r.Channels.size(), 1u);
		EXPECT_TRUE(r.Channels[0].HasIndex);
		EXPECT_EQ(r.Channels[0].Channel, -1);
		EXPECT_EQ(r.Channels[0].Problem, std::string());
	}

	// A face without a vertex has a map face of degree 0
	{
		std::vector<uint32> words = s_GoodFaces;
		words.push_back(0);
		CPolyRead r(polyBuffers({ polyChannel(1, 6, words) }, true));
		ASSERT_EQ(r.Channels.size(), 1u);
		EXPECT_EQ(r.Channels[0].Problem, std::string());
		ASSERT_TRUE(r.Channels[0].Faces && r.Channels[0].Faces->size() == 3);
		EXPECT_TRUE((*r.Channels[0].Faces)[2].empty());
		words.back() = 1;
		words.push_back(0);
		EXPECT_EQ(polyProblem({ polyChannel(1, 6, words) }, true), "has a map face of 1 corners for face 2 of 0 corners");
	}

	// Chunks of another form load and save as read; the channel says what is wrong with it
	{
		TBytes shortIndex;
		put16(shortIndex, 1);
		EXPECT_EQ(polyProblem({ leaf(0x0124, shortIndex), mapVertsLeaf(6), mapFacesLeaf(s_GoodFaces) }), "has an index that is not readable");
		EXPECT_EQ(polyProblem({ cont(0x0124, { leaf(0x0001, TBytes(4, 0)) }), mapVertsLeaf(6), mapFacesLeaf(s_GoodFaces) }),
		    "has an index that is not readable");
		EXPECT_EQ(polyProblem({ u32Leaf(0x0124, 1), mapVertsLeaf(6, 0.f, 5), mapFacesLeaf(s_GoodFaces) }), "has map vertices that are not readable");
		EXPECT_EQ(polyProblem({ u32Leaf(0x0124, 1), leaf(0x0128, TBytes()), mapFacesLeaf(s_GoodFaces) }), "has map vertices that are not readable");
		EXPECT_EQ(polyProblem({ u32Leaf(0x0124, 1), cont(0x0128, { leaf(0x0001, TBytes(4, 0)) }), mapFacesLeaf(s_GoodFaces) }),
		    "has map vertices that are not readable");
		EXPECT_EQ(polyProblem({ polyChannel(1, 6, { 4, 5, 1, 0, 2, 9, 0 }) }), "has map faces that are not readable");
		EXPECT_EQ(polyProblem({ u32Leaf(0x0124, 1), mapVertsLeaf(6), leaf(0x012b, TBytes(6, 0)) }), "has map faces that are not readable");
		EXPECT_EQ(polyProblem({ u32Leaf(0x0124, 1), mapVertsLeaf(6), cont(0x012b, { leaf(0x0001, TBytes(4, 0)) }) }),
		    "has map faces that are not readable");
		// the channel count is not read: another form of it changes nothing
		EXPECT_EQ(polyProblem({ polyChannel(1, 6) }, false, leaf(0x0120, shortIndex)), std::string());
		EXPECT_EQ(polyProblem({ polyChannel(1, 6) }, false, cont(0x0120, { leaf(0x0001, TBytes(4, 0)) })), std::string());
	}

	// What does not fit
	{
		EXPECT_EQ(polyProblem({ mapVertsLeaf(6), mapFacesLeaf(s_GoodFaces) }), "is stored without its index");
		EXPECT_EQ(polyProblem({ u32Leaf(0x0124, 1), mapFacesLeaf(s_GoodFaces) }), "is stored without its map vertices");
		EXPECT_EQ(polyProblem({ u32Leaf(0x0124, 1), mapVertsLeaf(6) }), "is stored without its map faces");
		EXPECT_EQ(polyProblem({ u32Leaf(0x0124, 1), mapVertsLeaf(6), mapVertsLeaf(6), mapFacesLeaf(s_GoodFaces) }), "stores its map vertices twice");
		EXPECT_EQ(polyProblem({ u32Leaf(0x0124, 1), mapVertsLeaf(6), mapFacesLeaf(s_GoodFaces), mapFacesLeaf(s_GoodFaces) }),
		    "stores its map faces twice");
		EXPECT_EQ(polyProblem({ polyChannel(1, 6, { 4, 5, 1, 0, 2, 3, 0, 4, 2, 3, 0, 1, 2 }) }), "has 3 map faces for 2 faces");
		EXPECT_EQ(polyProblem({ polyChannel(1, 6, { 3, 5, 1, 0, 3, 0, 4, 2 }) }), "has a map face of 3 corners for face 0 of 4 corners");
		EXPECT_EQ(polyProblem({ polyChannel(1, 6, { 4, 5, 1, 0, 6, 3, 0, 4, 2 }) }), "uses map vertex 6 of 6 on face 0");
	}

	// An index stored more than once: no copy is used, whichever fits
	{
		CPolyRead r(polyBuffers({ polyChannel(1, 6), polyChannel(2, 6), polyChannel(1, 6, { 4, 5, 1, 0, 9, 3, 0, 4, 2 }) }));
		ASSERT_EQ(r.Channels.size(), 3u);
		EXPECT_EQ(r.Channels[0].Problem, "is stored 2 times");
		EXPECT_EQ(r.Channels[1].Problem, std::string());
		EXPECT_EQ(r.Channels[2].Problem, "is stored 2 times");
	}
}

namespace {

typedef std::pair<uint32, uint32> TCut;

// The corners of the triangles of a poly face of a degree, cut as given
std::vector<uint32> polyFaceCorners(uint32 degree, const std::vector<TCut> &cuts)
{
	STORAGE::CGeomPolyFaceInfo face;
	for (uint32 i = 0; i < degree; ++i)
		face.Vertices.push_back(10 + i);
	face.Triangulation = cuts;
	std::vector<STORAGE::CGeomTriIndex> corners;
	CGeomObject::triangulatePolyFaceCorners(corners, face);
	return flat(corners);
}

} /* anonymous namespace */

TEST(PipelineMaxWrite, PolyFaceTriangles)
{
	// The triangles of a poly face by its corners, in their order and each from its first corner, as the modelling
	// program gives them to the export plugin: the forms of the faces of 4 and 5 corners of the graphics folder
	// (fy_hof_underwear.max, ge_fy_wea_trib_grand_bouclier.max), whose shapes the plugin's reference export holds
	EXPECT_EQ(polyFaceCorners(3, std::vector<TCut>()), (std::vector<uint32> { 0, 1, 2 }));

	// A quad: from the first end of the cut along the edges to the second end, then from the second end back
	EXPECT_EQ(polyFaceCorners(4, { TCut(0, 2) }), (std::vector<uint32> { 0, 1, 2, 2, 3, 0 }));
	EXPECT_EQ(polyFaceCorners(4, { TCut(2, 0) }), (std::vector<uint32> { 2, 3, 0, 0, 1, 2 }));
	EXPECT_EQ(polyFaceCorners(4, { TCut(1, 3) }), (std::vector<uint32> { 1, 2, 3, 3, 0, 1 }));

	// More corners: each cut takes the corners between its ends out of the part that holds them, the rest follows; each
	// triangle has its corners in their order in the face
	EXPECT_EQ(polyFaceCorners(5, { TCut(0, 2), TCut(0, 3) }), (std::vector<uint32> { 0, 1, 2, 0, 2, 3, 0, 3, 4 }));
	EXPECT_EQ(polyFaceCorners(5, { TCut(0, 2), TCut(2, 4) }), (std::vector<uint32> { 0, 1, 2, 2, 3, 4, 0, 2, 4 }));
	EXPECT_EQ(polyFaceCorners(5, { TCut(1, 3), TCut(1, 4) }), (std::vector<uint32> { 1, 2, 3, 1, 3, 4, 0, 1, 4 }));

	// By vertex, through the corners
	STORAGE::CGeomPolyFaceInfo quad;
	quad.Vertices = { 7, 3, 9, 5 };
	quad.Triangulation.push_back(TCut(1, 3));
	std::vector<STORAGE::CGeomTriIndex> tris;
	CGeomObject::triangulatePolyFace(tris, quad);
	EXPECT_EQ(flat(tris), (std::vector<uint32> { 3, 9, 5, 5, 7, 3 }));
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
	ASSERT_TRUE(CNelMaterial::definition(config, def, err)) << err;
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
	EXPECT_FALSE(CNelMaterial::definition(empty, def, err));
	EXPECT_FALSE(err.empty());
}

// The time a file was saved at, which its load gives its scene: the file of the probe P_keyed_default saved with the
// time slider at frame 50 (30 frames a second, a range of 0 to 100 frames), the test scene saved at frame 0, a scene
// not read from a file, and Config streams that do not hold the time
TEST(PipelineMaxWrite, TheTimeAFileWasSavedAt)
{
	std::string err, why;
	sint32 ticks = -1;
	{
		// read by the load, with or without the Config stream parsed for the document
		for (int withConfig = 0; withConfig < 2; ++withConfig)
		{
			CMaxDocument doc(fullSceneClassRegistry());
			ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_KEYED_50, err, withConfig != 0)) << err;
			ASSERT_TRUE(doc.scene()->fileTime(ticks, why)) << why;
			EXPECT_EQ(8000, ticks);
			EXPECT_EQ(30, doc.scene()->frameRate());
			EXPECT_EQ("frame 50", doc.scene()->timeText(ticks));
			EXPECT_EQ("tick 8010 (frame 50.06)", doc.scene()->timeText(8010));
		}
	}
	{
		// the time configuration as a class of the Config stream, which writes the stream back as it is stored
		CStorageOleIn in;
		ASSERT_TRUE(in.open(PIPELINE_MAX_TEST_KEYED_50));
		TBytes stored;
		ASSERT_TRUE(in.readStream("Config", stored));
		CConfig config;
		readObject(config, stored);
		const CConfigTime *time = config.timeConfiguration();
		ASSERT_TRUE(time != NULL);
		sint32 rate = 0, start = -1, end = -1;
		EXPECT_TRUE(time->frameRate(rate));
		EXPECT_EQ(30, rate);
		EXPECT_TRUE(time->animationRange(start, end));
		EXPECT_EQ(0, start);
		EXPECT_EQ(16000, end);
		EXPECT_TRUE(time->currentTime(ticks));
		EXPECT_EQ(8000, ticks);
		EXPECT_TRUE(config.storedTime(ticks, why)) << why;
		EXPECT_EQ(8000, ticks);
		EXPECT_EQ(stored, writeObject(config));
	}
	{
		CMaxDocument doc(fullSceneClassRegistry());
		ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err, false)) << err;
		ASSERT_TRUE(doc.scene()->fileTime(ticks, why)) << why;
		EXPECT_EQ(0, ticks);
	}
	{
		// a scene not read from a file is at tick 0; a file without a Config stream, or whose Config stream holds no
		// time configuration or no time in it, gives no time and says why
		CDllDirectory dll;
		CClassDirectory3 cd(&dll);
		CScene scene(fullSceneClassRegistry(), &dll, &cd);
		ticks = -1;
		ASSERT_TRUE(scene.fileTime(ticks, why)) << why;
		EXPECT_EQ(0, ticks);
		scene.readFileTime(NULL);
		EXPECT_FALSE(scene.fileTime(ticks, why));
		EXPECT_NE(std::string::npos, why.find("no Config stream")) << why;
		const TBytes noTimeConfiguration = concat({ leaf(0x2090, TBytes(4, 0)), leaf(0x2180, TBytes()) });
		scene.readFileTime(&noTimeConfiguration);
		EXPECT_FALSE(scene.fileTime(ticks, why));
		EXPECT_NE(std::string::npos, why.find("0x20b0")) << why;
		TBytes rateOnly;
		put32(rateOnly, 30);
		const TBytes noTime = concat({ cont(0x20b0, { leaf(0x0010, rateOnly) }) });
		scene.readFileTime(&noTime);
		EXPECT_FALSE(scene.fileTime(ticks, why));
		EXPECT_NE(std::string::npos, why.find("0x0070")) << why;
		TBytes at36;
		put32(at36, 36 * 160);
		const TBytes withTime = concat({ cont(0x20b0, { leaf(0x0010, rateOnly), leaf(0x0070, at36) }) });
		scene.readFileTime(&withTime);
		ASSERT_TRUE(scene.fileTime(ticks, why)) << why;
		EXPECT_EQ(36 * 160, ticks);
		EXPECT_EQ("frame 36", scene.timeText(ticks));
	}
}

TEST(PipelineMaxWrite, ParamBlock2TabSetters)
{
	TBytes intTab, floatTab, colorTab, refTab;
	put32(intTab, 2);
	intTab.push_back(0x40);
	put32(intTab, 7);
	intTab.push_back(0x00); // not stored as a constant
	put32(intTab, 8);
	put32(floatTab, 1);
	floatTab.push_back(0x40);
	putF(floatTab, 0.5f);
	put32(colorTab, 1);
	colorTab.push_back(0x40);
	putF(colorTab, 0.1f);
	putF(colorTab, 0.2f);
	putF(colorTab, 0.3f);
	put32(refTab, 1);
	refTab.push_back(0x40);
	put32(refTab, 0xffffffffu);
	TBytes bytes = concat({ pb2Header(0, 4), record(0, CParamBlock2::TYPE_INT | CParamBlock2::TYPE_TAB_FLAG, 0x40, intTab),
	    record(1, CParamBlock2::TYPE_FLOAT | CParamBlock2::TYPE_TAB_FLAG, 0x40, floatTab), record(2, CParamBlock2::TYPE_RGBA | CParamBlock2::TYPE_TAB_FLAG, 0x40, colorTab),
	    record(3, CParamBlock2::TYPE_TEXMAP | CParamBlock2::TYPE_TAB_FLAG, 0x40, refTab) });
	CParamBlock2 pb(nullptr);
	readObject(pb, bytes);
	EXPECT_TRUE(pb.setTabInt(0, 0, 9));
	EXPECT_FALSE(pb.setTabInt(0, 1, 9)); // not an inline constant element
	EXPECT_FALSE(pb.setTabInt(0, 2, 9)); // no such element
	EXPECT_FALSE(pb.setTabInt(1, 0, 9)); // a float tab
	EXPECT_TRUE(pb.setTabFloat(1, 0, 1.5f));
	EXPECT_FALSE(pb.setTabFloat(0, 0, 1.5f));
	const float c[3] = { 0.7f, 0.8f, 0.9f };
	EXPECT_TRUE(pb.setTabColor(2, 0, c));
	EXPECT_FALSE(pb.setTabColor(1, 0, c));
	// A storage index needs a scene that holds the object; -1 (none) is always taken
	EXPECT_FALSE(pb.setTabRefIndex(3, 0, 5));
	EXPECT_FALSE(pb.setTabRefIndex(3, 0, -2));
	EXPECT_TRUE(pb.setTabRefIndex(3, 0, -1));
	EXPECT_EQ(pb.tabReference(3, 0), nullptr);
	TBytes intTab2 = intTab, floatTab2, colorTab2;
	intTab2[5] = 9;
	put32(floatTab2, 1);
	floatTab2.push_back(0x40);
	putF(floatTab2, 1.5f);
	put32(colorTab2, 1);
	colorTab2.push_back(0x40);
	putF(colorTab2, 0.7f);
	putF(colorTab2, 0.8f);
	putF(colorTab2, 0.9f);
	EXPECT_EQ(writeObject(pb), concat({ pb2Header(0, 4), record(0, CParamBlock2::TYPE_INT | CParamBlock2::TYPE_TAB_FLAG, 0x40, intTab2),
	                               record(1, CParamBlock2::TYPE_FLOAT | CParamBlock2::TYPE_TAB_FLAG, 0x40, floatTab2),
	                               record(2, CParamBlock2::TYPE_RGBA | CParamBlock2::TYPE_TAB_FLAG, 0x40, colorTab2),
	                               record(3, CParamBlock2::TYPE_TEXMAP | CParamBlock2::TYPE_TAB_FLAG, 0x40, refTab) }));
}

TEST(PipelineMaxWrite, LinearKeysOfAnUnknownLayoutAreRefused)
{
	std::vector<CStorageLinFloatKey> keys;
	keys.push_back(lk(0, 0, 1.0f));
	TBytes bytes = linearFloatObject(keys, 0, 0);
	// One byte more in the key table (chunk 0x2511 is the 8th chunk)
	TBytes table;
	put32(table, 0);
	put32(table, 0);
	putF(table, 1.0f);
	table.push_back(0);
	TBytes def, r, z8(8, 0), one, k3005;
	putF(def, 0.0f);
	put32(r, 0);
	put32(r, 0);
	put32(one, 1);
	put32(k3005, 0x186);
	TBytes odd = concat({ leaf(0x2501, def), leaf(0x2500, z8), leaf(0x3002, one), leaf(0x3003, r), cont(0x2532, {}), cont(0x2533, {}), cont(0x2534, {}),
	    leaf(0x2511, table), leaf(0x3005, k3005) });
	CControlFloatLinear c(nullptr);
	readObject(c, odd);
	EXPECT_EQ(c.keyCount(), 0u);
	std::string err;
	EXPECT_FALSE(c.setKeys(keys, err));
	EXPECT_NE(err.find("not a whole number of keys"), std::string::npos) << err;
	EXPECT_EQ(writeObject(c), odd);
	// One key at tick 0 holds the value at tick 0
	CControlFloatLinear k(nullptr);
	readObject(k, bytes);
	EXPECT_TRUE(k.canSetValueAt0(err)) << err;
	EXPECT_TRUE(k.setValueAt0(2.0f, err)) << err;
	float v;
	ASSERT_TRUE(k.floatValue(v));
	EXPECT_EQ(v, 2.0f);
}

TEST(PipelineMaxWrite, MtlBaseNameRaw)
{
	TBytes odd = utf16("Map");
	odd.push_back(0x41); // an odd byte
	TBytes bare = concat({ leaf(0x4001, odd) });
	CMtlBase m(nullptr);
	readObject(m, bare);
	ASSERT_TRUE(m.nameBytes());
	const TBytes stored = *m.nameBytes();
	std::string err;
	// the reader drops the odd byte, which an edit would not write back
	EXPECT_FALSE(m.setName("X", err));
	EXPECT_NE(err.find("not whole UTF-16 characters"), std::string::npos) << err;
	TBytes one = utf16("X");
	EXPECT_TRUE(m.setNameRaw(one, err)) << err;
	EXPECT_TRUE(m.setNameRaw(stored, err)) << err;
	EXPECT_EQ(writeObject(m), bare);
	// A NUL in the stored name, at its end or inside, is not written over either
	TBytes trailing = utf16("Map");
	put16(trailing, 0);
	CMtlBase t(nullptr);
	readObject(t, concat({ leaf(0x4001, trailing) }));
	EXPECT_FALSE(t.setName("Map", err));
	EXPECT_NE(err.find("has a NUL at character 3 of 4"), std::string::npos) << err;
	EXPECT_EQ(writeObject(t), concat({ leaf(0x4001, trailing) }));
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

namespace {

/// A block of one string record of this payload, read; the setters on it must refuse and change nothing
void expectStringRefused(const TBytes &payload, const char *reason)
{
	SCOPED_TRACE(reason);
	const TBytes bytes = concat({ pb2Header(0, 1), record(0, CParamBlock2::TYPE_STRING, 0x40, payload) });
	CParamBlock2 pb(nullptr);
	readObject(pb, bytes);
	std::string err;
	EXPECT_FALSE(pb.canWrite(0, err));
	EXPECT_NE(err.find("parameter 0 (type 0x8) of block 0"), std::string::npos) << err;
	EXPECT_NE(err.find(reason), std::string::npos) << err;
	EXPECT_FALSE(pb.setString(0, "abc", err));
	EXPECT_NE(err.find(reason), std::string::npos) << err;
	EXPECT_FALSE(pb.setStringRaw(0, "abc", false, err));
	EXPECT_EQ(writeObject(pb), bytes);
}

} /* anonymous namespace */

TEST(PipelineMaxWrite, StringRecordsOfAnotherFormAreRefused)
{
	// The canonical form takes the edit
	{
		const TBytes bytes = concat({ pb2Header(0, 1), record(0, CParamBlock2::TYPE_STRING, 0x40, strPayload("abc")) });
		CParamBlock2 pb(nullptr);
		readObject(pb, bytes);
		std::string err;
		EXPECT_TRUE(pb.canWrite(0, err)) << err;
		EXPECT_TRUE(pb.setString(0, "xyz", err)) << err;
		EXPECT_EQ(writeObject(pb), concat({ pb2Header(0, 1), record(0, CParamBlock2::TYPE_STRING, 0x40, strPayload("xyz")) }));
	}
	TBytes after = strPayload("abc");
	after.push_back(0x5a);
	after.push_back(0x5b);
	expectStringRefused(after, "the length of the string says 4 bytes and 6 follow it");
	TBytes twoNuls;
	put32(twoNuls, 5);
	putStr(twoNuls, "abc");
	twoNuls.push_back(0);
	twoNuls.push_back(0);
	expectStringRefused(twoNuls, "has a NUL at character 3 of 4");
	TBytes longer;
	put32(longer, 10);
	putStr(longer, "abc");
	longer.push_back(0);
	expectStringRefused(longer, "the length of the string says 10 bytes and 4 follow it");
	TBytes inside;
	put32(inside, 5);
	putStr(inside, "a");
	inside.push_back(0);
	putStr(inside, "bc");
	inside.push_back(0);
	expectStringRefused(inside, "has a NUL at character 1 of 4");
	TBytes unterminated;
	put32(unterminated, 3);
	putStr(unterminated, "abc");
	expectStringRefused(unterminated, "has no terminating NUL");
	TBytes nullAndMore = nullStrPayload();
	nullAndMore.push_back(0);
	expectStringRefused(nullAndMore, "the null string is followed by 1 bytes");
	TBytes cut;
	put16(cut, 3);
	expectStringRefused(cut, "the record ends inside the length of its string");
}

TEST(PipelineMaxWrite, ValueRecordsOfAnotherFormAreRefused)
{
	// a float record with bytes after its value, a colour record of 16 bytes
	TBytes f;
	putF(f, 1.0f);
	put32(f, 7);
	TBytes c;
	for (int i = 0; i < 4; ++i) putF(c, 0.5f);
	const TBytes bytes = concat({ pb2Header(0, 2), record(0, CParamBlock2::TYPE_FLOAT, 0x40, f), record(1, CParamBlock2::TYPE_RGBA, 0x40, c) });
	CParamBlock2 pb(nullptr);
	readObject(pb, bytes);
	std::string err;
	EXPECT_FALSE(pb.canWrite(0, err));
	EXPECT_NE(err.find("holds 8 bytes after its header where its value takes 4"), std::string::npos) << err;
	EXPECT_FALSE(pb.setFloat(0, 2.0f));
	EXPECT_FALSE(pb.canWrite(1, err));
	EXPECT_NE(err.find("holds 16 bytes after its header where its value takes 12"), std::string::npos) << err;
	const float rgb[3] = { 1.f, 0.f, 0.f };
	EXPECT_FALSE(pb.setColor(1, rgb));
	EXPECT_EQ(writeObject(pb), bytes);

	// the value leaf of an old ParamBlock entry of 8 bytes: the reader takes no value of it, the setters
	// write none
	TBytes f8;
	putF(f8, 0.25f);
	put32(f8, 0);
	TBytes idx0;
	put32(idx0, 0);
	const TBytes old = concat({ leaf(0x0001, TBytes(4, 0)), leaf(0x0005, TBytes(2, 0)), cont(0x0002, { leaf(0x0003, idx0), leaf(0x0100, f8) }) });
	CParamBlock opb(nullptr);
	readObject(opb, old);
	EXPECT_FALSE(opb.canWrite(0, err));
	EXPECT_NE(err.find("entry 0 of the parameter block"), std::string::npos) << err;
	EXPECT_FALSE(opb.setFloat(0, 0.5f));
	EXPECT_EQ(writeObject(opb), old);
}

namespace {

/// An AppData chunk stream of one script entry
TBytes scriptAppData(uint32 subId, const TBytes &value)
{
	TBytes key;
	put32(key, STORAGE::CAppData::ScriptClassId.a());
	put32(key, STORAGE::CAppData::ScriptClassId.b());
	put32(key, STORAGE::CAppData::ScriptSuperClassId);
	put32(key, subId);
	put32(key, (uint32)value.size());
	TBytes one;
	put32(one, 1);
	return concat({ leaf(0x0100, one), cont(0x0110, { leaf(0x0120, key), leaf(0x0130, value) }) });
}

} /* anonymous namespace */

// An entry the reference dialog wrote from its buffer (the text, a NUL and what the buffer held behind it, or the
// buffer without a terminator) is replaced or taken out like any other, and its bytes put it back as it was
TEST(PipelineMaxWrite, ScriptAppDataOfAnotherFormIsReplacedAndPutBack)
{
	const uint32 id = 1423062700;
	std::string s, why;
	{
		TBytes value;
		putStr(value, "C:\\interfaces\\a.max");
		value.push_back(0);
		STORAGE::CAppData ad;
		readObject(ad, scriptAppData(id, value));
		ASSERT_TRUE(ad.getScriptString(id, s));
		EXPECT_TRUE(ad.scriptStringWritable(id, why)) << why;
		EXPECT_FALSE(ad.setScriptString(id, std::string("a\0b", 3)));
		EXPECT_TRUE(ad.setScriptString(id, "b"));
		TBytes b;
		putStr(b, "b");
		b.push_back(0);
		EXPECT_EQ(writeObject(ad), scriptAppData(id, b));
	}
	// a NUL inside: the text is what is before it, the write replaces the whole value, and the bytes read before the
	// write put the entry back as the file had it
	{
		TBytes inside;
		putStr(inside, "a");
		inside.push_back(0);
		putStr(inside, "z");
		inside.push_back(0);
		const TBytes bytes = scriptAppData(id, inside);
		STORAGE::CAppData ad;
		readObject(ad, bytes);
		ASSERT_TRUE(ad.getScriptString(id, s));
		EXPECT_EQ(s, "a");
		ASSERT_TRUE(ad.getScriptText(id, s));
		EXPECT_EQ(s, "a");
		EXPECT_TRUE(ad.scriptStringWritable(id, why)) << why;
		std::vector<uint8> before;
		uint32 position = 99;
		ASSERT_TRUE(ad.getScriptBytes(id, before, &position));
		EXPECT_EQ(before, inside);
		EXPECT_EQ(position, 0u);
		ASSERT_TRUE(ad.setScriptString(id, "b"));
		ASSERT_TRUE(ad.getScriptString(id, s));
		EXPECT_EQ(s, "b");
		ASSERT_TRUE(ad.setScriptBytes(id, before, position, why)) << why;
		ASSERT_TRUE(ad.getScriptString(id, s));
		EXPECT_EQ(s, "a");
		ASSERT_TRUE(ad.getScriptBytes(id, before));
		EXPECT_EQ(before, inside);
		// taken out, and put back
		ASSERT_TRUE(ad.eraseScriptString(id, why)) << why;
		EXPECT_FALSE(ad.hasScriptEntry(id));
		ASSERT_TRUE(ad.setScriptBytes(id, before, position, why)) << why;
		EXPECT_EQ(writeObject(ad), bytes);
		// written with the new text, the entry is in the form of any written one
		STORAGE::CAppData changed;
		readObject(changed, bytes);
		ASSERT_TRUE(changed.setScriptString(id, "b"));
		TBytes b;
		putStr(b, "b");
		b.push_back(0);
		EXPECT_EQ(writeObject(changed), scriptAppData(id, b));
	}
	// no terminator: the readers see the whole bytes as the text, the write gives it one
	{
		TBytes open;
		putStr(open, "abc");
		const TBytes bytes = scriptAppData(id, open);
		STORAGE::CAppData ad;
		readObject(ad, bytes);
		ASSERT_TRUE(ad.getScriptString(id, s));
		EXPECT_EQ(s, "abc");
		EXPECT_TRUE(ad.hasScriptEntry(id));
		EXPECT_TRUE(ad.scriptStringWritable(id, why)) << why;
		std::vector<uint8> before;
		ASSERT_TRUE(ad.getScriptBytes(id, before));
		EXPECT_EQ(before, open);
		ASSERT_TRUE(ad.setScriptString(id, "b"));
		ASSERT_TRUE(ad.getScriptString(id, s));
		EXPECT_EQ(s, "b");
		ASSERT_TRUE(ad.setScriptBytes(id, before, 0, why)) << why;
		EXPECT_EQ(writeObject(ad), bytes);
	}
}

namespace {

/// The script entry of one id read from the given bytes
void readScriptEntry(STORAGE::CAppData &ad, uint32 subId, const char *bytes, size_t size)
{
	readObject(ad, scriptAppData(subId, TBytes((const uint8 *)bytes, (const uint8 *)bytes + size)));
}

/// An AppData chunk stream of two script entries, in this order
TBytes scriptAppDataTwo(uint32 firstId, const TBytes &first, uint32 secondId, const TBytes &second)
{
	TBytes entries[2];
	const uint32 ids[2] = { firstId, secondId };
	const TBytes *values[2] = { &first, &second };
	for (uint i = 0; i < 2; ++i)
	{
		TBytes key;
		put32(key, STORAGE::CAppData::ScriptClassId.a());
		put32(key, STORAGE::CAppData::ScriptClassId.b());
		put32(key, STORAGE::CAppData::ScriptSuperClassId);
		put32(key, ids[i]);
		put32(key, (uint32)values[i]->size());
		entries[i] = cont(0x0110, { leaf(0x0120, key), leaf(0x0130, *values[i]) });
	}
	TBytes two;
	put32(two, 2);
	return concat({ leaf(0x0100, two), entries[0], entries[1] });
}

} /* anonymous namespace */

// The value of a script entry is the text from its start to its first NUL, or to its end where it holds none, as the
// export plugin reads it: an entry whose text ends the chunk, one stored from a buffer with what the buffer held behind
// the NUL (the last byte 0 or not), one whose text filled its buffer without a NUL, as text, integer, float and color.
// An empty entry reads as absent.
TEST(PipelineMaxWrite, TheValueOfAScriptEntryIsTheTextBeforeItsFirstNul)
{
	const uint32 id = 1423062700;
	std::string s;
	const char *const path = "R:\\graphics\\a.max";
	// the text ends the chunk; then the forms of the buffer, its last byte 0 and not; then the text without a NUL
	const char ended[] = "R:\\graphics\\a.max";
	const char bufferZero[] = "R:\\graphics\\a.max\0\xf0\xdc\x9d\0";
	const char bufferNotZero[] = "R:\\graphics\\a.max\0\x00\x00\xf0\xdc\x9d\x1a\xf0\xdc";
	const char *const forms[] = { ended, bufferZero, bufferNotZero, ended };
	const size_t sizes[] = { sizeof(ended), sizeof(bufferZero) - 1, sizeof(bufferNotZero) - 1, sizeof(ended) - 1 };
	for (uint f = 0; f < 4; ++f)
	{
		STORAGE::CAppData ad;
		readScriptEntry(ad, id, forms[f], sizes[f]);
		ASSERT_TRUE(ad.getScriptString(id, s)) << "form " << f;
		EXPECT_EQ(s, path) << "form " << f;
		ASSERT_TRUE(ad.getScriptText(id, s)) << "form " << f;
		EXPECT_EQ(s, path) << "form " << f;
	}
	// numbers and a color stored from the buffer, the last byte not 0
	{
		STORAGE::CAppData ad;
		readScriptEntry(ad, id, "12\0\xcd\xcd", 5);
		EXPECT_EQ(ad.getScriptInt(id, -1), 12);
	}
	{
		STORAGE::CAppData ad;
		readScriptEntry(ad, id, "0.25\0\xcd\xcd", 7);
		EXPECT_EQ(ad.getScriptFloat(id, -1.f), 0.25f);
	}
	{
		STORAGE::CAppData ad;
		readScriptEntry(ad, id, "1 2 3 4\0\xcd", 9);
		uint8 rgba[4] = { 0, 0, 0, 0 };
		ASSERT_TRUE(ad.getScriptColor(id, rgba));
		EXPECT_EQ(rgba[0], 1);
		EXPECT_EQ(rgba[1], 2);
		EXPECT_EQ(rgba[2], 3);
		EXPECT_EQ(rgba[3], 4);
	}
	// no NUL in the chunk: its whole bytes, and not one more, whatever follows the chunk in the stream (here the bytes of
	// another entry, which have no NUL before their end)
	{
		STORAGE::CAppData ad;
		readScriptEntry(ad, id, "12", 2);
		EXPECT_EQ(ad.getScriptInt(id, -1), 12);
	}
	{
		TBytes filled, guard;
		putStr(filled, path);
		putStr(guard, "GUARD");
		STORAGE::CAppData ad;
		readObject(ad, scriptAppDataTwo(id, filled, id + 1, guard));
		ASSERT_TRUE(ad.getScriptString(id, s));
		EXPECT_EQ(s, path);
		ASSERT_TRUE(ad.getScriptString(id + 1, s));
		EXPECT_EQ(s, "GUARD");
		std::vector<uint8> stored;
		ASSERT_TRUE(ad.getScriptBytes(id, stored));
		EXPECT_EQ(stored, filled);
	}
	// an empty chunk: absent, the defaults
	{
		STORAGE::CAppData ad;
		readScriptEntry(ad, id, "", 0);
		EXPECT_TRUE(ad.hasScriptEntry(id));
		EXPECT_FALSE(ad.getScriptString(id, s));
		EXPECT_EQ(ad.getScriptFloat(id, -1.f), -1.f);
	}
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

// A change of the document for the tests of the saves: the stored bytes of the first material name
// get one more character. The typed edits refuse the Scene version of the sample (0x2004).
bool changeAName(CMaxDocument &doc, char c)
{
	CSceneClassContainer *container = doc.scene()->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		CMtlBase *mb = dynamic_cast<CMtlBase *>(container->getByStorageIndex(i));
		if (!mb || !mb->hasName() || mb->name().empty()) continue;
		std::vector<uint8> &bytes = const_cast<std::vector<uint8> &>(*mb->nameBytes());
		bytes.push_back((uint8)c);
		bytes.push_back(0);
		return true;
	}
	return false;
}

} /* anonymous namespace */

TEST_F(CSampleFile, NullSaveIsIdentical)
{
	CMaxDocument doc;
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
	// A second save still writes the same streams.
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_TRUE(readStreams(m_File) == m_Orig);
	ASSERT_TRUE(doc.saveCopy(m_Dir + "copy.max", err)) << err;
	EXPECT_TRUE(readStreams(m_Dir + "copy.max") == m_Orig);
	// A save of an edit keeps the backup of the file as it was before the first save
	ASSERT_TRUE(changeAName(doc, 'b'));
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_FALSE(readStreams(m_File) == m_Orig);
	EXPECT_TRUE(readStreams(m_File + ".bak") == m_Orig);
	EXPECT_EQ(doc.lastSaveReport().Backup, CMaxDocument::SSaveReport::BackupNone);
	// The same file under another spelling is not a copy
	std::string other = m_File;
	for (size_t i = 0; i < other.size(); ++i)
		if (other[i] >= 'a' && other[i] <= 'z') other[i] = (char)(other[i] - 'a' + 'A');
#ifdef NL_OS_WINDOWS
	EXPECT_FALSE(doc.saveCopy(other, err));
	// and with letters outside ASCII in another case (the folder's "\xc3\xa9" as "\xc3\x89")
	std::string upper = m_File;
	for (size_t at = upper.find("\xc3\xa9"); at != std::string::npos; at = upper.find("\xc3\xa9"))
		upper.replace(at, 2, "\xc3\x89");
	EXPECT_TRUE(CMaxDocument::samePath(m_File, upper));
	EXPECT_FALSE(doc.saveCopy(upper, err));
#endif
	EXPECT_FALSE(doc.saveCopy(m_Dir + "./street.max", err));
}

TEST_F(CSampleFile, ChangedOnDiskIsNotOverwritten)
{
	CMaxDocument doc;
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
	CMaxDocument::SSaveOptions opt;
	opt.OverwriteChanged = true;
	ASSERT_TRUE(doc.save(err, opt)) << err;
	EXPECT_TRUE(readStreams(m_File) == m_Orig);
}

namespace {

std::vector<uint8> s_OtherVersion;

// Another program saves the file while the document writes it
void writeOtherVersion(const std::string &target)
{
	FILE *f = NLMISC::nlfopen(target, "wb");
	if (!f) return;
	fwrite(&s_OtherVersion[0], 1, s_OtherVersion.size(), f);
	fclose(f);
}

} /* anonymous namespace */

TEST_F(CSampleFile, ChangedWhileItIsSavedIsNotReplaced)
{
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	ASSERT_TRUE(changeAName(doc, 'c'));
	std::vector<uint8> loaded, now;
	ASSERT_TRUE(readFileBytes(m_File, loaded, err)) << err;
	s_OtherVersion = loaded;
	s_OtherVersion.push_back(0);

	// The document's own comparison with the file as it loaded it
	CMaxDocument::setBeforeReplaceHookForTests(&writeOtherVersion);
	EXPECT_FALSE(doc.save(err));
	CMaxDocument::setBeforeReplaceHookForTests(nullptr);
	EXPECT_NE(err.find("changed on disk while it was saved"), std::string::npos) << err;
	EXPECT_FALSE(doc.lastSaveReport().Replaced);
	ASSERT_TRUE(readFileBytes(m_File, now, err)) << err;
	EXPECT_TRUE(now == s_OtherVersion) << "the other program's version stays";
	EXPECT_TRUE(readStreams(m_File + ".bak") == m_Orig) << "the backup holds the file as it was loaded";

	// The comparison with the bytes the caller gives
	CMaxDocument::SSaveOptions opt;
	opt.ExpectedBytes = &loaded;
	ASSERT_TRUE(replaceFileBytes(m_File, loaded, err)) << err;
	CMaxDocument::setBeforeReplaceHookForTests(&writeOtherVersion);
	EXPECT_FALSE(doc.save(err, opt));
	CMaxDocument::setBeforeReplaceHookForTests(nullptr);
	EXPECT_FALSE(doc.lastSaveReport().Replaced);
	ASSERT_TRUE(readFileBytes(m_File, now, err)) << err;
	EXPECT_TRUE(now == s_OtherVersion);

	// Without the other program the save goes through; the backup, which no failed save took, is
	// the one there
	ASSERT_TRUE(replaceFileBytes(m_File, loaded, err)) << err;
	ASSERT_TRUE(doc.save(err, opt)) << err;
	EXPECT_TRUE(doc.lastSaveReport().Replaced);
	EXPECT_EQ(doc.lastSaveReport().Backup, CMaxDocument::SSaveReport::BackupKept);
	EXPECT_TRUE(readStreams(m_File + ".bak") == m_Orig);
	EXPECT_FALSE(readStreams(m_File) == m_Orig);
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
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_TRUE(readStreams(m_File) == before);
}

TEST_F(CSampleFile, TypedEditsRefuseTheVersionOfTheFile)
{
	std::string err;
	{
		CMaxDocument doc;
		ASSERT_TRUE(doc.load(m_File, err)) << err;
		ASSERT_EQ(doc.sceneVersion(), 0x2004);
		CSceneClassContainer *c = doc.scene()->container();
		bool haveName = false, haveStr = false;
		for (uint32 i = 0; i < c->storageObjectCount(); ++i)
		{
			CMtlBase *mb = dynamic_cast<CMtlBase *>(c->getByStorageIndex(i));
			if (!haveName && mb && mb->hasName() && !mb->name().empty())
			{
				haveName = true;
				EXPECT_FALSE(mb->setName(mb->name() + " \xc3\xa9", err));
				EXPECT_NE(err.find("this file is 0x2004"), std::string::npos) << err;
				EXPECT_FALSE(mb->setNameRaw(*mb->nameBytes(), err));
			}
			CParamBlock2 *pb = dynamic_cast<CParamBlock2 *>(c->getByStorageIndex(i));
			if (!haveStr && pb)
				for (size_t k = 0; k < pb->params().size() && !haveStr; ++k)
				{
					const CParamBlock2::SParam &p = pb->params()[k];
					if (!p.IsTab && p.HasConstant && p.StringNull)
					{
						haveStr = true;
						EXPECT_FALSE(pb->setString(p.Id, "R:\\graphics\\test.tga", err));
						EXPECT_NE(err.find("this file is 0x2004"), std::string::npos) << err;
						EXPECT_FALSE(pb->setStringRaw(p.Id, "", true, err));
						EXPECT_FALSE(pb->canWrite(p.Id, err));
					}
				}
		}
		ASSERT_TRUE(haveName && haveStr);
		ASSERT_TRUE(doc.save(err)) << err;
	}
	EXPECT_TRUE(readStreams(m_File) == m_Orig) << "nothing was written";
}

namespace {

// The first leaf with this id and at least minSize bytes in a chunk stream (walking containers), its
// payload offset and size
bool findLeaf(const TBytes &b, size_t pos, size_t end, uint16 id, size_t minSize, size_t &off, size_t &size)
{
	while (pos + 6 <= end)
	{
		uint16 cid = (uint16)(b[pos] | (b[pos + 1] << 8));
		uint32 s = (uint32)b[pos + 2] | ((uint32)b[pos + 3] << 8) | ((uint32)b[pos + 4] << 16) | ((uint32)b[pos + 5] << 24);
		size_t hdr = 6;
		bool container = (s & 0x80000000u) != 0;
		uint64 total = s & 0x7fffffffu;
		if (s == 0)
		{
			uint64 s64 = 0;
			for (int i = 0; i < 8; ++i) s64 |= (uint64)b[pos + 6 + i] << (8 * i);
			hdr = 14;
			container = (s64 >> 63) != 0;
			total = s64 & 0x7fffffffffffffffull;
		}
		if (total < hdr || pos + total > end) return false;
		if (container)
		{
			if (findLeaf(b, pos + hdr, pos + (size_t)total, id, minSize, off, size)) return true;
		}
		else if (cid == id && (size_t)total - hdr >= minSize)
		{
			off = pos + hdr;
			size = (size_t)total - hdr;
			return true;
		}
		pos += (size_t)total;
	}
	return false;
}

void setReadOnly(const std::string &path, bool readOnly)
{
#ifdef NL_OS_WINDOWS
	const std::wstring w = NLMISC::utf8ToWide(path);
	const DWORD a = GetFileAttributesW(w.c_str());
	SetFileAttributesW(w.c_str(), readOnly ? (a | FILE_ATTRIBUTE_READONLY) : (a & ~(DWORD)FILE_ATTRIBUTE_READONLY));
#else
	chmod(path.c_str(), readOnly ? 0444 : 0644);
#endif
}

void writeStreams(const std::string &path, const SStreams &s, const std::string &classIdFrom)
{
	CStorageOleIn in;
	ASSERT_TRUE(in.open(classIdFrom));
	CStorageOleOut out;
	for (size_t i = 0; i < s.S.size(); ++i) out.addStream(s.S[i].first, s.S[i].second);
	uint8 id[16];
	if (in.getClassId(id)) out.setClassId(id);
	ASSERT_TRUE(out.write(path));
}

} /* anonymous namespace */

TEST_F(CSampleFile, AFileWhoseSceneDoesNotRebuildIsNotWritable)
{
	// The pairs of the first 0x2035 reference chunk swapped: the same references once parsed, other
	// bytes once rebuilt (the rebuild writes the pairs in slot order)
	SStreams s = m_Orig;
	TBytes *scene = nullptr;
	for (size_t i = 0; i < s.S.size(); ++i)
		if (s.S[i].first == "Scene") scene = &s.S[i].second;
	ASSERT_TRUE(scene);
	size_t off = 0, size = 0;
	ASSERT_TRUE(findLeaf(*scene, 0, scene->size(), 0x2035, 4 + 16, off, size));
	ASSERT_GE(size, 4u + 16u);
	TBytes first(scene->begin() + off + 4, scene->begin() + off + 12);
	std::copy(scene->begin() + off + 12, scene->begin() + off + 20, scene->begin() + off + 4);
	std::copy(first.begin(), first.end(), scene->begin() + off + 12);
	writeStreams(m_File, s, m_Sample);
	CMaxDocument doc;
	std::string err, why;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	EXPECT_FALSE(doc.isWritable(why));
	EXPECT_NE(why.find("differs from byte"), std::string::npos) << why;
	const SStreams before = readStreams(m_File);
	EXPECT_FALSE(doc.save(err));
	EXPECT_FALSE(doc.saveCopy(m_Dir + "copy.max", err));
	EXPECT_TRUE(readStreams(m_File) == before);
	EXPECT_FALSE(NLMISC::CFile::fileExists(m_Dir + "copy.max"));
}

TEST_F(CSampleFile, AReadOnlyFileIsNotReplaced)
{
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	setReadOnly(m_File, true);
	EXPECT_FALSE(doc.save(err));
	EXPECT_NE(err.find("read-only"), std::string::npos) << err;
	EXPECT_FALSE(NLMISC::CFile::fileExists(m_File + ".bak"));
	std::vector<uint8> bytes, back;
	ASSERT_TRUE(readFileBytes(m_Sample, bytes, err));
	EXPECT_FALSE(replaceFileBytes(m_File, bytes, err));
	setReadOnly(m_File, false);
	ASSERT_TRUE(doc.save(err)) << err;
}

TEST_F(CSampleFile, AnIncompleteBackupIsWrittenAgain)
{
	std::vector<uint8> bytes;
	std::string err;
	ASSERT_TRUE(readFileBytes(m_Sample, bytes, err));
	// A backup cut short (a copy that failed part-way)
	std::vector<uint8> partial(bytes.begin(), bytes.begin() + bytes.size() / 3);
	{
		FILE *f = NLMISC::nlfopen(m_File + ".bak", "wb");
		ASSERT_TRUE(f);
		fwrite(&partial[0], 1, partial.size(), f);
		fclose(f);
	}
	CMaxDocument doc;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_EQ(doc.lastSaveReport().Backup, CMaxDocument::SSaveReport::BackupReplaced);
	std::vector<uint8> bak;
	ASSERT_TRUE(readFileBytes(m_File + ".bak", bak, err));
	EXPECT_TRUE(bak == bytes);
	// A complete one is kept, whatever version it holds
	CMaxDocument other;
	ASSERT_TRUE(other.load(m_File, err)) << err;
	ASSERT_TRUE(other.save(err)) << err;
	EXPECT_EQ(other.lastSaveReport().Backup, CMaxDocument::SSaveReport::BackupKept);
	// No temporary file is left beside the file
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(m_Dir, false, false, true, files);
	for (size_t i = 0; i < files.size(); ++i)
		EXPECT_FALSE(NLMISC::CFile::isTemporaryOutputFilename(files[i])) << files[i];
}

TEST_F(CSampleFile, AssembledSavesAndAReplacedStream)
{
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	CMaxDocument::SSaveOptions opt;
	opt.Assemble = true;
	ASSERT_TRUE(doc.saveCopy(m_Dir + "a.max", err, opt)) << err;
	EXPECT_TRUE(doc.lastSaveReport().Assembled);
	EXPECT_TRUE(readStreams(m_Dir + "a.max") == m_Orig);
	// The same save again: the same bytes (this library's layout)
	ASSERT_TRUE(doc.saveCopy(m_Dir + "b.max", err, opt)) << err;
	std::vector<uint8> a, b;
	ASSERT_TRUE(readFileBytes(m_Dir + "a.max", a, err));
	ASSERT_TRUE(readFileBytes(m_Dir + "b.max", b, err));
	EXPECT_TRUE(a == b);
	// A stream given for the save takes the place of the stored one; one the file has not is added
	opt.ReplaceStreams.push_back(CMaxDocument::TStream("\05SummaryInformation", TBytes(100, 7)));
	opt.ReplaceStreams.push_back(CMaxDocument::TStream("NelTestExtra", TBytes(10, 1)));
	ASSERT_TRUE(doc.save(err, opt)) << err;
	SStreams now = readStreams(m_File);
	ASSERT_EQ(now.S.size(), m_Orig.S.size() + 1);
	for (size_t i = 0; i < now.S.size(); ++i)
	{
		if (now.S[i].first == "\05SummaryInformation") EXPECT_EQ(now.S[i].second, TBytes(100, 7));
		else if (now.S[i].first == "NelTestExtra") EXPECT_EQ(now.S[i].second, TBytes(10, 1));
	}
	// The document's streams are the ones written: a save without them writes them again
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_TRUE(readStreams(m_File) == now);
	// The parsed streams cannot be replaced
	CMaxDocument::SSaveOptions bad;
	bad.ReplaceStreams.push_back(CMaxDocument::TStream("Scene", TBytes(10, 0)));
	EXPECT_FALSE(doc.save(err, bad));
}

TEST_F(CSampleFile, AStreamNameThisLibraryCannotKeepIsRefused)
{
	// A stream named "Nel" with a last code unit above 0xff
	SStreams s = m_Orig;
	s.S.push_back(std::make_pair(std::string("Nel"), TBytes(10, 3)));
	writeStreams(m_File, s, m_Sample);
	std::vector<uint8> bytes;
	std::string err;
	ASSERT_TRUE(readFileBytes(m_File, bytes, err));
	const uint8 name[8] = { 'N', 0, 'e', 0, 'l', 0, 0, 0 };
	size_t at = 0;
	for (; at + 8 <= bytes.size(); ++at)
		if (memcmp(&bytes[at], name, 8) == 0) break;
	ASSERT_LT(at + 8, bytes.size());
	bytes[at + 5] = 0x01; // 'l' becomes U+016C
	{
		FILE *f = NLMISC::nlfopen(m_File, "wb");
		ASSERT_TRUE(f);
		fwrite(&bytes[0], 1, bytes.size(), f);
		fclose(f);
	}
	CMaxDocument doc;
	EXPECT_FALSE(doc.load(m_File, err));
	EXPECT_NE(err.find("8-bit names"), std::string::npos) << err;
}

// ---------------------------------------------------------------------------------------------
// The name of a node in a file of the corpus

namespace {

/// One chunk of a chunk stream: its id, where it starts, the size of its header and its whole size
struct SChunk
{
	uint16 Id;
	size_t Pos, Header, Size;
};

/// The chunks directly in a part of a chunk stream; false when it does not read as chunks
bool chunksOf(const TBytes &b, size_t pos, size_t end, std::vector<SChunk> &out)
{
	out.clear();
	while (pos < end)
	{
		if (pos + 6 > end)
			return false;
		SChunk c;
		c.Id = (uint16)(b[pos] | (b[pos + 1] << 8));
		const uint32 s = (uint32)b[pos + 2] | ((uint32)b[pos + 3] << 8) | ((uint32)b[pos + 4] << 16) | ((uint32)b[pos + 5] << 24);
		c.Header = 6;
		uint64 total = s & 0x7fffffffu;
		if (s == 0)
		{
			if (pos + 14 > end)
				return false;
			uint64 s64 = 0;
			for (int i = 0; i < 8; ++i)
				s64 |= (uint64)b[pos + 6 + i] << (8 * i);
			c.Header = 14;
			total = s64 & 0x7fffffffffffffffull;
		}
		if (total < c.Header || pos + total > end)
			return false;
		c.Pos = pos;
		c.Size = (size_t)total;
		out.push_back(c);
		pos += (size_t)total;
	}
	return true;
}

TBytes chunkBytes(const TBytes &b, const SChunk &c)
{
	return TBytes(b.begin() + c.Pos, b.begin() + c.Pos + c.Size);
}

const TBytes *streamOf(const SStreams &s, const std::string &name)
{
	for (size_t i = 0; i < s.S.size(); ++i)
		if (s.S[i].first == name)
			return &s.S[i].second;
	return nullptr;
}

CNodeImpl *nodeNamed(CMaxDocument &doc, const std::string &name, uint32 &index)
{
	CSceneClassContainer *container = doc.scene()->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(container->getByStorageIndex(i));
		if (node && ucstring(node->userName()).toUtf8() == name)
		{
			index = i;
			return node;
		}
	}
	return nullptr;
}

} /* anonymous namespace */

// A node of a file of the corpus renamed (the graphics folder that NEL_GRAPHICS_DIR names; skipped without it) and saved: a
// load of its own of the saved file gives the node the new name; every stream but the Scene is as it was, the summary of
// the file among them; in the Scene every object but the node is as it was, and every chunk of the node but its name; the
// name the node had gives the file back byte for byte
TEST(PipelineMaxWriteCorpus, ANodeOfAFileOfTheCorpusIsRenamed)
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	if (!graphics || !graphics[0])
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: there is no file of the corpus to rename a node of";
	const std::string source = NLMISC::CPath::standardizePath(graphics) + "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max";
	if (!NLMISC::CFile::fileExists(source))
		GTEST_SKIP() << source << " is not in the graphics folder";
	const std::string dir = std::string(PIPELINE_MAX_TEST_SCRATCH) + "/node_rename/";
	NLMISC::CFile::createDirectoryTree(dir);
	const std::string copy = dir + "fy_s2_palmtree_a.max";
	const std::string renamed = dir + "renamed.max";
	const std::string back = dir + "back.max";
	for (const std::string &f : { copy, renamed, back })
		if (NLMISC::CFile::fileExists(f))
			NLMISC::CFile::deleteFile(f);
	ASSERT_TRUE(NLMISC::CFile::copyFile(copy, source));
	std::string err;
	TBytes original;
	ASSERT_TRUE(readFileBytes(copy, original, err)) << err;
	const SStreams before = readStreams(copy);

	const std::string oldName = "FY_S2_palmtreeA_X";
	const std::string newName = std::string(70, 'n') + "_tr\xc3\xa8s_\xe6\x97\xa5_\xf0\x9f\x8c\xb2";
	CMaxDocument doc;
	ASSERT_TRUE(doc.load(copy, err)) << err;
	ASSERT_EQ(doc.sceneVersion(), Version9);
	uint32 index = 0;
	CNodeImpl *node = nodeNamed(doc, oldName, index);
	ASSERT_TRUE(node) << "no node " << oldName << " in " << source;
	ASSERT_TRUE(node->setUserName(newName, err)) << err;
	ASSERT_TRUE(doc.saveCopy(renamed, err)) << err;

	// a load of its own: the node of the same place has the new name
	{
		CMaxDocument fresh;
		ASSERT_TRUE(fresh.load(renamed, err)) << err;
		CNodeImpl *read = dynamic_cast<CNodeImpl *>(fresh.scene()->container()->getByStorageIndex(index));
		ASSERT_TRUE(read);
		EXPECT_EQ(ucstring(read->userName()).toUtf8(), newName);
		uint32 again = 0;
		EXPECT_FALSE(nodeNamed(fresh, oldName, again)) << "a node still has the old name";
	}
	// the streams: all but the Scene as they were, in their order, with the tool written as the last saver (the save is
	// a tool's)
	std::vector<std::pair<std::string, TBytes> > stamped(before.S.begin(), before.S.end());
	SToolStampReport stampReport;
	ASSERT_TRUE(stampToolSave(stamped, stampReport, err)) << err;
	EXPECT_EQ(stampReport.SaverRecord, SaverRecordWritten);
	EXPECT_TRUE(doc.lastSaveReport().SaverWritten);
	const SStreams after = readStreams(renamed);
	ASSERT_EQ(after.S.size(), before.S.size());
	bool summary = false;
	for (size_t i = 0; i < before.S.size(); ++i)
	{
		EXPECT_EQ(after.S[i].first, before.S[i].first);
		summary = summary || before.S[i].first == "\05DocumentSummaryInformation";
		if (before.S[i].first != "Scene")
			EXPECT_TRUE(after.S[i].second == stamped[i].second) << "the stream " << before.S[i].first << " changed";
	}
	EXPECT_TRUE(summary) << "the file has no summary stream";
	// the Scene: the root chunk, its objects in storage order; the node's chunks
	const TBytes *was = streamOf(before, "Scene");
	const TBytes *now = streamOf(after, "Scene");
	ASSERT_TRUE(was && now);
	std::vector<SChunk> rootWas, rootNow, objectsWas, objectsNow;
	ASSERT_TRUE(chunksOf(*was, 0, was->size(), rootWas) && rootWas.size() == 1);
	ASSERT_TRUE(chunksOf(*now, 0, now->size(), rootNow) && rootNow.size() == 1);
	ASSERT_TRUE(chunksOf(*was, rootWas[0].Pos + rootWas[0].Header, rootWas[0].Pos + rootWas[0].Size, objectsWas));
	ASSERT_TRUE(chunksOf(*now, rootNow[0].Pos + rootNow[0].Header, rootNow[0].Pos + rootNow[0].Size, objectsNow));
	ASSERT_EQ(objectsNow.size(), objectsWas.size());
	ASSERT_LT(index, (uint32)objectsWas.size());
	uint changed = 0;
	for (size_t i = 0; i < objectsWas.size(); ++i)
	{
		if (i != index)
		{
			changed += chunkBytes(*was, objectsWas[i]) == chunkBytes(*now, objectsNow[i]) ? 0 : 1;
			continue;
		}
		std::vector<SChunk> partsWas, partsNow;
		ASSERT_TRUE(chunksOf(*was, objectsWas[i].Pos + objectsWas[i].Header, objectsWas[i].Pos + objectsWas[i].Size, partsWas));
		ASSERT_TRUE(chunksOf(*now, objectsNow[i].Pos + objectsNow[i].Header, objectsNow[i].Pos + objectsNow[i].Size, partsNow));
		ASSERT_EQ(partsNow.size(), partsWas.size());
		uint names = 0;
		for (size_t k = 0; k < partsWas.size(); ++k)
		{
			ASSERT_EQ(partsNow[k].Id, partsWas[k].Id);
			if (partsWas[k].Id != 0x0962)
			{
				EXPECT_TRUE(chunkBytes(*was, partsWas[k]) == chunkBytes(*now, partsNow[k])) << "chunk 0x" << std::hex << partsWas[k].Id << " of the node changed";
				continue;
			}
			++names;
			// UTF-16 without a terminator, every character as given: 80 code units, the last character as two
			const ucstring units = NLMISC::CUtfStringView(newName).toUtf16();
			ASSERT_EQ(partsNow[k].Size - partsNow[k].Header, units.size() * 2);
			EXPECT_EQ(units.size(), 80u);
			EXPECT_EQ(0, memcmp(&(*now)[partsNow[k].Pos + partsNow[k].Header], units.c_str(), units.size() * 2));
		}
		EXPECT_EQ(1u, names);
	}
	EXPECT_EQ(0u, changed) << "objects other than the node changed";

	// the name it had: the streams of the file as they were, but for the tool written as the last saver (the container is
	// this library's, without the time of a save)
	node = dynamic_cast<CNodeImpl *>(doc.scene()->container()->getByStorageIndex(index));
	ASSERT_TRUE(node);
	ASSERT_TRUE(node->setUserName(oldName, err)) << err;
	ASSERT_TRUE(doc.saveCopy(back, err)) << err;
	const SStreams backStreams = readStreams(back);
	ASSERT_EQ(backStreams.S.size(), stamped.size());
	for (size_t i = 0; i < stamped.size(); ++i)
		EXPECT_TRUE(backStreams.S[i] == stamped[i]) << "the old name does not give the stream " << stamped[i].first << " back";
	{
		CStorageOleIn written;
		ASSERT_TRUE(written.open(back));
		EXPECT_FALSE(written.hasEntryTimes());
	}
	EXPECT_FALSE(original.empty());
	for (const std::string &f : { copy, renamed, back })
		NLMISC::CFile::deleteFile(f);
}

// Whether a node is hidden, against what the modelling program reported of the same nodes (the probe listings of the
// material editor work: H_check_written for fy_s1_baobab_a.max, D_unread_materials for chutea.max): a helper that the
// program shows and a mesh and a PACS primitive it hides, whatever the category of their objects says
TEST(PipelineMaxWriteCorpus, ANodeIsHiddenAsTheProgramReportsIt)
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	if (!graphics || !graphics[0])
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the files of the corpus are needed";
	struct SCase
	{
		const char *File;
		const char *Node;
		bool Hidden;
		uint32 Category;
	};
	const SCase cases[] = {
		{ "stuff/fyros/decors/vegetations/fy_s1_baobab_a.max", "FY_S1_baobab_A", false, 0x10 },
		{ "stuff/fyros/decors/vegetations/fy_s1_baobab_a.max", "FY_S1_baobab_A_X", true, 0x10 },
		{ "stuff/fyros/decors/vegetations/fy_s1_baobab_a.max", "Dummy01", false, 0x50 },
		{ "stuff/fyros/decors/vegetations/fy_s1_baobab_a.max", "PACS Cyl01", true, 0x10 },
		{ "landscape/water/datasreusable/chute/chutea.max", "Box02", true, 0x10 },
		{ "landscape/water/datasreusable/chute/chutea.max", "ChuteA", false, 0x10 },
	};
	for (const SCase &c : cases)
	{
		const std::string source = NLMISC::CPath::standardizePath(graphics) + c.File;
		if (!NLMISC::CFile::fileExists(source))
			GTEST_SKIP() << source << " is not in the graphics folder";
		CMaxDocument doc;
		std::string err;
		ASSERT_TRUE(doc.load(source, err)) << err;
		uint32 index = 0;
		CNodeImpl *node = nodeNamed(doc, c.Node, index);
		ASSERT_TRUE(node) << "no node " << c.Node << " in " << source;
		EXPECT_EQ(c.Hidden, node->isHidden()) << c.File << ": " << c.Node;
		EXPECT_EQ(c.Hidden, (node->parentFlags() & 0x00100000) != 0) << c.Node;
		uint32 category = 0;
		ASSERT_TRUE(node->objectCategory(category)) << c.Node;
		EXPECT_EQ(c.Category, category) << c.Node;
	}
}

// Whether a node is frozen (CNodeImpl::isFrozen, the frozen bit of the flags its parent chunk stores): the script of the test
// scene froze the patches 2_AA and 3_AA (the second under an XForm) and no other node. The empty chunk 0x0976, which the zone
// and instance group exports read before, is on the same nodes.
TEST(PipelineMaxWriteSample, ANodeIsFrozenAsTheTestSceneFrozeIt)
{
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
	CSceneClassContainer *container = doc.scene()->container();
	std::vector<std::string> frozen;
	uint nodes = 0;
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(container->getByStorageIndex(i));
		if (!node)
			continue;
		++nodes;
		const std::string name = ucstring(node->userName()).toUtf8();
		bool chunk = false;
		const CStorageContainer::TStorageObjectContainer &orphans = node->orphanedChunks();
		for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
			chunk = chunk || it->first == 0x0976;
		EXPECT_EQ(chunk, node->isFrozen()) << name;
		if (node->isFrozen())
			frozen.push_back(name);
	}
	EXPECT_GT(nodes, 200u);
	EXPECT_EQ(frozen, std::vector<std::string>({ "2_AA", "3_AA" }));
}

// The patches of a ligo brick the zone export builds its bricks from and the instance group export places on the transition
// scheme (MAXSCENE::ligoSelectsPatch, as the ligo export script selects them): of the four patches of the test scene, the
// brick 1_AA; not the frozen 2_AA and 3_AA, nor the debug marker while it is a child of the root node. Of
// zonematerial-converted-202_dy.max, 202_DY; not its copy 202_DY01 under an Edit Mesh, which the reference export does not
// take (its zone of the brick is that of 202_DY), nor a frozen neighbour.
TEST(PipelineMaxWriteCorpus, ThePatchesOfALigoBrickAreThoseTheExportScriptSelects)
{
	struct SCase
	{
		const char *Node;
		bool Selected;
	};
	{
		CMaxDocument doc;
		std::string err;
		ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
		const SCase cases[] = { { "1_AA", true }, { "2_AA", false }, { "[NELLIGO] Left help zone", false }, { "3_AA", false } };
		for (const SCase &c : cases)
		{
			uint32 index = 0;
			CNodeImpl *node = nodeNamed(doc, c.Node, index);
			ASSERT_TRUE(node) << c.Node;
			EXPECT_EQ(c.Selected, MAXSCENE::ligoSelectsPatch(*node)) << c.Node;
			EXPECT_FALSE(MAXSCENE::stackGivesMesh(*node)) << c.Node;
		}
		// the script deletes the markers among the children of the root node alone: the marker linked to another node is
		// kept, and selected as any other patch
		uint32 index = 0;
		CNodeImpl *marker = nodeNamed(doc, "[NELLIGO] Left help zone", index);
		CNodeImpl *dummy = nodeNamed(doc, "dflt_dummy", index);
		ASSERT_TRUE(marker && dummy);
		EXPECT_TRUE(MAXSCENE::isLigoDebugMarker(*marker));
		marker->setParent(dummy);
		EXPECT_FALSE(MAXSCENE::isLigoDebugMarker(*marker));
		EXPECT_TRUE(MAXSCENE::ligoSelectsPatch(*marker));
	}
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	if (!graphics || !graphics[0])
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the brick with a patch under an Edit Mesh is a file of the corpus";
	const std::string source = NLMISC::CPath::standardizePath(graphics) + "landscape/ligo/lacustre/max/zonematerial-converted-202_dy.max";
	if (!NLMISC::CFile::fileExists(source))
		GTEST_SKIP() << source << " is not in the graphics folder";
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(source, err)) << err;
	const SCase cases[] = { { "202_DY", true }, { "202_DY01", false }, { "201_DX", false } };
	for (const SCase &c : cases)
	{
		uint32 index = 0;
		CNodeImpl *node = nodeNamed(doc, c.Node, index);
		ASSERT_TRUE(node) << c.Node;
		EXPECT_EQ(c.Selected, MAXSCENE::ligoSelectsPatch(*node)) << c.Node;
	}
	uint32 index = 0;
	EXPECT_TRUE(MAXSCENE::stackGivesMesh(*nodeNamed(doc, "202_DY01", index)));
}

TEST_F(CSampleFile, AClassEntryAndADefinitionAddedAreSavedAndTakenOutGiveTheFileBack)
{
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(m_File, err)) << err;
	ASSERT_TRUE(doc.config() != nullptr) << doc.configError();
	// the sample holds no NeL Material: no class entry, no definition
	uint16 index = 0;
	ASSERT_FALSE(doc.classDirectory()->findIndex(CNelMaterial::SuperClassId, CNelMaterial::ClassId, index));
	const uint16 entries = doc.classDirectory()->entryCount();
	ASSERT_EQ(doc.config()->scriptClassCount(), 0u);
	// the two streams the edit makes a save write come back as stored when they are written from their parse
	EXPECT_TRUE(doc.directoriesWriteBack(err)) << err;
	EXPECT_EQ(doc.classDirectory()->entryCount(), entries);
	EXPECT_EQ(doc.classDirectory()->getOrCreateIndex(&NelMaterialClassDesc), entries);
	SScriptValue definition;
	CNelMaterial::definitionOfVersion14(definition);
	ASSERT_TRUE(doc.config()->addScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, err)) << err;
	ASSERT_TRUE(doc.save(err)) << err;
	// the two streams are written from the parsed objects, every other stream is the stored one
	const SStreams saved = readStreams(m_File);
	ASSERT_EQ(saved.S.size(), m_Orig.S.size());
	for (size_t i = 0; i < saved.S.size(); ++i)
	{
		const TBytes *before = nullptr;
		for (size_t k = 0; k < m_Orig.S.size(); ++k)
			if (m_Orig.S[k].first == saved.S[i].first) before = &m_Orig.S[k].second;
		ASSERT_TRUE(before) << saved.S[i].first;
		if (saved.S[i].first == "ClassDirectory3" || saved.S[i].first == "Config")
			EXPECT_GT(saved.S[i].second.size(), before->size()) << saved.S[i].first;
		else
			EXPECT_TRUE(saved.S[i].second == *before) << saved.S[i].first;
	}
	// a second save of the document writes the same streams: what it wrote is its reference
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_TRUE(readStreams(m_File) == saved);
	{
		// read again, the entry and the definition are there, and a save without an edit keeps them
		CMaxDocument again;
		ASSERT_TRUE(again.load(m_File, err)) << err;
		EXPECT_EQ(again.classDirectory()->entryCount(), entries + 1);
		ASSERT_TRUE(again.classDirectory()->findIndex(CNelMaterial::SuperClassId, CNelMaterial::ClassId, index));
		EXPECT_EQ(index, entries);
		EXPECT_EQ(again.classDirectory()->get(index)->dllIndex(), -2);
		ASSERT_TRUE(again.config() != nullptr) << again.configError();
		EXPECT_EQ(again.config()->scriptClassCount(), 1u);
		SScriptClassDef def;
		ASSERT_TRUE(CNelMaterial::definition(*again.config(), def, err)) << err;
		EXPECT_EQ(def.Blocks.size(), 9u);
		ASSERT_TRUE(again.saveCopy(m_Dir + "again.max", err)) << err;
		EXPECT_TRUE(readStreams(m_Dir + "again.max") == saved);
	}
	// taken out again, a save writes the streams the file was loaded with
	ASSERT_TRUE(doc.config()->removeLastScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, err)) << err;
	ASSERT_TRUE(doc.classDirectory()->removeLastEntry(CNelMaterial::SuperClassId, CNelMaterial::ClassId, entries, err)) << err;
	ASSERT_TRUE(doc.save(err)) << err;
	EXPECT_TRUE(readStreams(m_File) == m_Orig);
}

// ---------------------------------------------------------------------------------------------
// Values at a time

namespace {

// The position, rotation and scale controllers of a node of the file of the probe P_keyed_default
struct SKeyedNode
{
	CControlKeyFramerBase *Pos, *Rot, *Scale;
};

bool keyedNode(CMaxDocument &doc, const std::string &name, SKeyedNode &out)
{
	uint32 index;
	CNodeImpl *node = nodeNamed(doc, name, index);
	CControlPRS *prs = node ? dynamic_cast<CControlPRS *>(node->getReference(0)) : NULL;
	if (!prs) return false;
	out.Pos = dynamic_cast<CControlKeyFramerBase *>(prs->positionController());
	out.Rot = dynamic_cast<CControlKeyFramerBase *>(prs->rotationController());
	out.Scale = dynamic_cast<CControlKeyFramerBase *>(prs->scaleController());
	return out.Pos && out.Rot && out.Scale;
}

// The bits of the floats, in hex as the program printed them
std::string bitsOf(const float *v, uint n)
{
	std::string s;
	for (uint i = 0; i < n; ++i)
	{
		uint32 u;
		memcpy(&u, &v[i], 4);
		s += NLMISC::toString(i ? " %x" : "%x", u);
	}
	return s;
}

} /* anonymous namespace */

namespace {

// The keys of a controller as a file stores them, and the values the modelling program gave of it (key_values.txt)
struct SKeyValues
{
	std::string Label;
	uint32 KeyChunk, Width, Before, After, Within;
	TBytes Table, AutoIn, AutoOut;
	std::vector<std::pair<sint32, std::vector<uint32>>> Values;
};

void readKeyValues(std::vector<SKeyValues> &out)
{
	std::ifstream file(PIPELINE_MAX_TEST_KEY_VALUES);
	ASSERT_TRUE(file.is_open()) << PIPELINE_MAX_TEST_KEY_VALUES;
	std::string line;
	while (std::getline(file, line))
	{
		if (!line.empty() && line[line.size() - 1] == '\r') line.resize(line.size() - 1);
		if (line.empty() || line[0] == '#') continue;
		std::istringstream in(line);
		char kind = 0;
		in >> kind;
		if (kind == 'C')
		{
			SKeyValues c;
			in >> std::hex >> c.KeyChunk >> std::dec >> c.Width >> c.Before >> c.After >> c.Within;
			std::getline(in >> std::ws, c.Label);
			out.push_back(c);
			continue;
		}
		ASSERT_FALSE(out.empty()) << line;
		SKeyValues &c = out.back();
		std::pair<sint32, std::vector<uint32>> value;
		if (kind == 'V') in >> std::dec >> value.first;
		uint32 dword;
		while (in >> std::hex >> dword)
		{
			if (kind == 'V')
				value.second.push_back(dword);
			else if (kind == 'K')
				put32(c.Table, dword);
			else
				put32(kind == 'I' ? c.AutoIn : c.AutoOut, dword);
		}
		if (kind == 'V') c.Values.push_back(value);
	}
}

CControlKeyFramerBase *newKeyFramer(uint32 keyChunk)
{
	switch (keyChunk)
	{
	case 0x2511: return new CControlFloatLinear(nullptr);
	case 0x2513: return new CControlPosLinear(nullptr);
	case 0x2514: return new CControlRotLinear(nullptr);
	case 0x2515: return new CControlScaleLinear(nullptr);
	case 0x2521: return new CControlPosTCB(nullptr);
	case 0x2522: return new CControlRotTCB(nullptr);
	case 0x2523: return new CControlScaleTCB(nullptr);
	case 0x2525: return new CControlFloatBezier(nullptr);
	case 0x2526: return new CControlPosBezier(nullptr);
	case 0x2528: return new CControlScaleBezier(nullptr);
	default: return nullptr;
	}
}

// The controller made of its chunks, as a file holds them
CControlKeyFramerBase *keyFramerOf(const SKeyValues &c)
{
	CControlKeyFramerBase *controller = newKeyFramer(c.KeyChunk);
	if (!controller) return nullptr;
	std::vector<TBytes> chunks;
	if (c.Before != 1 || c.After != 1)
	{
		TBytes before, after;
		put32(before, c.Before);
		put32(after, c.After);
		chunks.push_back(cont(0x8499, { leaf(0x3000, before), leaf(0x3001, after) }));
	}
	chunks.push_back(cont(0x2532, {}));
	chunks.push_back(c.AutoIn.empty() ? cont(0x2533, {}) : cont(0x2533, { leaf(0x2700, c.AutoIn) }));
	chunks.push_back(c.AutoOut.empty() ? cont(0x2534, {}) : cont(0x2534, { leaf(0x2700, c.AutoOut) }));
	chunks.push_back(leaf((uint16)c.KeyChunk, c.Table));
	readObject(*controller, concat(chunks));
	return controller;
}

float floatOfBits(uint32 bits)
{
	float f;
	memcpy(&f, &bits, 4);
	return f;
}

} /* anonymous namespace */

// The values of keys at the times of the probe P_key_eval: between the keys, at them and out of their range, of every class of
// key controller and every tangent and out-of-range type the library evaluates. The values are those the modelling program
// gave: to the bit where the file of the values says 0, else within that many units in the last place of the greatest value
// of the keys (of 1 for a rotation and for the scales)
TEST(PipelineMaxWrite, KeysGiveTheValuesTheProgramGave)
{
	std::vector<SKeyValues> controllers;
	readKeyValues(controllers);
	EXPECT_GE(controllers.size(), 70u);
	std::set<uint32> classes;
	for (size_t i = 0; i < controllers.size(); ++i)
	{
		const SKeyValues &c = controllers[i];
		SCOPED_TRACE(c.Label);
		std::unique_ptr<CControlKeyFramerBase> controller(keyFramerOf(c));
		ASSERT_TRUE(controller.get() != nullptr);
		ASSERT_GT(controller->keyCount(), 0u);
		classes.insert(c.KeyChunk);
		EXPECT_FALSE(c.Values.empty());
		double greatest = c.Width == 4 || c.Width == 7 ? 1.0 : 0.0;
		const size_t keySize = c.Table.size() / controller->keyCount();
		for (size_t k = 0; c.Width != 4 && k < controller->keyCount(); ++k)
		{
			for (uint32 v = 0; v < std::min(c.Width, (uint32)3); ++v)
			{
				float f;
				memcpy(&f, &c.Table[k * keySize + 8 + v * 4], 4);
				greatest = std::max(greatest, fabs((double)f));
			}
		}
		const double unit = ldexp(1.0, ilogb(greatest) - 23);
		for (size_t v = 0; v < c.Values.size(); ++v)
		{
			SCOPED_TRACE(c.Values[v].first);
			float out[7];
			std::string why;
			ASSERT_TRUE(controller->keysValueAt(c.Values[v].first, out, why)) << why;
			// (the scales the program printed are their factors)
			for (size_t n = 0; n < c.Values[v].second.size(); ++n)
			{
				const float wanted = floatOfBits(c.Values[v].second[n]);
				if (c.Within)
					EXPECT_LE(fabs((double)out[n] - wanted), c.Within * unit) << n << ": " << out[n] << " not " << wanted;
				else
					EXPECT_EQ(wanted, out[n]) << n;
			}
		}
	}
	EXPECT_EQ(10u, classes.size());
}

// What of keys is not evaluated has no value, and why is said: keys of other handles or speeds than the graphics data has,
// keys that are not in the order of their times, the out-of-range types whose value is not known, more than a full turn
TEST(PipelineMaxWrite, KeysThatAreNotEvaluatedSayWhy)
{
	std::vector<SKeyValues> controllers;
	readKeyValues(controllers);
	const SKeyValues *bezier = nullptr, *rotation = nullptr;
	for (size_t i = 0; i < controllers.size(); ++i)
	{
		if (controllers[i].Label.find("fp_custom_custom") != std::string::npos) bezier = &controllers[i];
		if (controllers[i].Label.find("full turn") != std::string::npos) rotation = &controllers[i];
	}
	ASSERT_TRUE(bezier && rotation);
	const auto whyNot = [](const SKeyValues &c, sint32 ticks) {
		std::unique_ptr<CControlKeyFramerBase> controller(keyFramerOf(c));
		float out[7];
		std::string why;
		return controller->keysValueAt(ticks, out, why) ? std::string("a value") : why;
	};
	// (the span with a custom tangent on both sides is the second of its three)
	sint32 first, second;
	memcpy(&first, &bezier->Table[28], 4);
	memcpy(&second, &bezier->Table[56], 4);
	const sint32 between = (first + second) / 2;
	EXPECT_EQ("a value", whyNot(*bezier, between));
	SKeyValues c = *bezier;
	c.Table[28 + 4 + 1] |= 0x80; // 0x00008000
	EXPECT_EQ("a key beside it is passed at a constant speed", whyNot(c, between));
	c = *bezier;
	c.Table[28 + 4 + 2] |= 0x10; // 0x00100000
	EXPECT_EQ("the handles of a key beside it are set free of their times", whyNot(c, between));
	c = *bezier;
	const float half = 0.5f;
	memcpy(&c.Table[28 + 24], &half, 4);
	EXPECT_EQ("a custom handle of a key beside it is 0.5 of the span long, not a third", whyNot(c, between));
	c = *bezier;
	c.Table[28 + 4] |= 0x80;
	c.Table[28 + 4 + 1] |= 0x1f;
	EXPECT_EQ("a key beside it has the tangent type 7, which the tools do not know", whyNot(c, between));
	c = *bezier;
	std::swap_ranges(c.Table.begin() + 28, c.Table.begin() + 32, c.Table.begin() + 56);
	EXPECT_EQ("its keys are not in the order of their times", whyNot(c, between));
	EXPECT_EQ("its keys are not in the order of their times", whyNot(c, first));
	c = *bezier;
	c.Before = c.After = 6;
	memcpy(&first, &c.Table[0], 4);
	EXPECT_EQ("it goes on before its first key with the out-of-range type 'identity', which the tools do not reproduce", whyNot(c, first - 1));
	EXPECT_EQ("a value", whyNot(c, first));

	memcpy(&first, &rotation->Table[0], 4);
	memcpy(&second, &rotation->Table[92], 4);
	EXPECT_EQ("a value", whyNot(*rotation, (first + second) / 2));
	c = *rotation;
	const float turns = 9.f;
	memcpy(&c.Table[92 + 8 + 48], &turns, 4);
	EXPECT_EQ("it turns by more than one full turn between the keys beside it", whyNot(c, (first + second) / 2));
	EXPECT_EQ("a value", whyNot(c, second));
	c = *rotation;
	c.Before = c.After = 5;
	EXPECT_EQ("it goes on after its last key with the out-of-range type 'linear', which the tools do not reproduce for a rotation", whyNot(c, second + 1));
}

// A TCB Rotation key that stores another rotation than its axis and angle give (the one key of ma_wea_epee1m.max has neither):
// the value the file stores decides while it holds, as the export plugin exports it, and nothing is read elsewhere
TEST(PipelineMaxWrite, AKeyWithoutItsAxisHasTheStoredRotationWhileItHolds)
{
	SKeyValues c;
	c.KeyChunk = 0x2522;
	c.Before = c.After = 1;
	const float turned[4] = { -0.70710689f, 0.f, 0.f, -0.70710671f };
	put32(c.Table, 0);
	put32(c.Table, 0x10);
	for (int i = 0; i < 4; ++i)
		putF(c.Table, turned[i]);
	for (int i = 0; i < 9; ++i) // the parameters, the axis and the angle
		putF(c.Table, 0.f);
	for (int i = 0; i < 8; ++i) // the inner rotations
		putF(c.Table, i % 4 == 3 ? 1.f : 0.f);
	ASSERT_EQ(92u, c.Table.size());
	const sint32 from[2] = { (sint32)0x80000000, 160 };
	for (int f = 0; f < 2; ++f)
	{
		SCOPED_TRACE(f);
		TBytes value, interval;
		for (int i = 0; i < 4; ++i)
			putF(value, turned[i]);
		put32(interval, (uint32)from[f]);
		put32(interval, 0x7fffffff);
		CControlRotTCB controller(nullptr);
		readObject(controller, concat({ leaf(0x2504, value), leaf(0x2500, interval), leaf(0x2522, c.Table) }));
		float q[4];
		std::string why;
		EXPECT_FALSE(controller.keysValueAt(0, q, why));
		EXPECT_EQ("its first key stores another rotation than its axis and angle give", why);
		if (f)
		{
			EXPECT_THROW(controller.rotValueAt(0, q), EValueAtTime);
			continue;
		}
		ASSERT_TRUE(controller.rotValueAt(0, q));
		EXPECT_EQ(turned[0], q[0]);
		EXPECT_EQ(turned[3], q[3]);
	}
}

// The values of key controllers at a time, read from the file of the probe P_keyed_default saved at frame 50 and
// compared with what the program printed of them (the README of the test scene): the stored value where the interval
// it holds over holds the time, the stored value of a controller without keys at every time, and the value of the keys
// anywhere else, which at frame 50 is the stored one
TEST(PipelineMaxWrite, ValuesOfKeyControllersAtATime)
{
	CMaxDocument doc(fullSceneClassRegistry());
	std::string err;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_KEYED_50, err, false)) << err;
	float p[3], q[4], s[7];

	// two keys, at frames 0 and 100
	SKeyedNode k2;
	ASSERT_TRUE(keyedNode(doc, "K2_twokeys", k2));
	sint32 start = -1, end = -1;
	ASSERT_TRUE(k2.Pos->storedInterval(start, end));
	EXPECT_EQ(8000, start);
	EXPECT_EQ(8000, end);
	// at the time of the file, frame 50: the values the program evaluated there
	ASSERT_TRUE(k2.Pos->posValue(p));
	EXPECT_EQ("40000000 0 0", bitsOf(p, 3));
	ASSERT_TRUE(k2.Rot->rotValue(q));
	EXPECT_EQ("0 0 bed8616c 3f6803c9", bitsOf(q, 4));
	ASSERT_TRUE(k2.Scale->scaleValue(s));
	EXPECT_EQ("3fc00000 3fc00000 3fc00000 0 0 0 3f800000", bitsOf(s, 7));
	// at the times of the keys, frames 0 and 100
	ASSERT_TRUE(k2.Pos->posValueAt(0, p));
	EXPECT_EQ("3f800000 0 0", bitsOf(p, 3));
	ASSERT_TRUE(k2.Pos->posValueAt(16000, p));
	EXPECT_EQ("40400000 0 0", bitsOf(p, 3));
	ASSERT_TRUE(k2.Rot->rotValueAt(0, q));
	EXPECT_EQ("0 0 bdb27eb5 3f7f069e", bitsOf(q, 4));
	ASSERT_TRUE(k2.Rot->rotValueAt(16000, q));
	EXPECT_EQ("0 0 bf3504f4 3f3504f3", bitsOf(q, 4));
	ASSERT_TRUE(k2.Scale->scaleValueAt(0, s));
	EXPECT_EQ("3f800000 3f800000 3f800000 0 0 0 3f800000", bitsOf(s, 7));
	ASSERT_TRUE(k2.Scale->scaleValueAt(16000, s));
	EXPECT_EQ("40000000 40000000 40000000 0 0 0 3f800000", bitsOf(s, 7));
	// the keys give at frame 50 what the program evaluated there
	std::string why;
	float v[7];
	ASSERT_TRUE(k2.Pos->keysValueAt(8000, v, why)) << why;
	EXPECT_EQ("40000000 0 0", bitsOf(v, 3));
	ASSERT_TRUE(k2.Rot->keysValueAt(8000, v, why)) << why;
	EXPECT_EQ("0 0 bed8616c 3f6803c9", bitsOf(v, 4));
	ASSERT_TRUE(k2.Scale->keysValueAt(8000, v, why)) << why;
	EXPECT_EQ("3fc00000 3fc00000 3fc00000 0 0 0 3f800000", bitsOf(v, 7));
	// between the keys, at frame 25: the position and the scale have auto tangents, level at both keys, and are 5/32 of the way
	// at a quarter of the time; the turn from 10 to 90 degrees goes evenly, and is at 30
	ASSERT_TRUE(k2.Pos->posValueAt(4000, p));
	EXPECT_EQ("3fa80000 0 0", bitsOf(p, 3));
	ASSERT_TRUE(k2.Rot->rotValueAt(4000, q));
	EXPECT_NEAR(-0.25881905, q[2], 1e-6);
	EXPECT_NEAR(0.96592583, q[3], 1e-6);
	ASSERT_TRUE(k2.Scale->scaleValueAt(4000, s));
	EXPECT_EQ("3f940000 3f940000 3f940000 0 0 0 3f800000", bitsOf(s, 7));
	// past them the value of the last key
	ASSERT_TRUE(k2.Pos->posValueAt(20000, p));
	EXPECT_EQ("40400000 0 0", bitsOf(p, 3));
	ASSERT_TRUE(k2.Rot->rotValueAt(20000, q));
	EXPECT_EQ("0 0 bf3504f4 3f3504f3", bitsOf(q, 4));
	ASSERT_TRUE(k2.Scale->scaleValueAt(20000, s));
	EXPECT_EQ("40000000 40000000 40000000 0 0 0 3f800000", bitsOf(s, 7));
	// the keys of a file saved at another time than tick 0 are not edited: the stored value of that time would stay
	EXPECT_FALSE(k2.Pos->keyTableWritable(why));
	EXPECT_EQ("the file was saved at frame 50, and stores the value of the controller there, which an edit of its keys would leave as it was: its "
	          "keys are edited in a file saved with the time slider at frame 0",
	    why);

	// keys at frames 0 and 100 on the position and the scale, none on the rotation
	SKeyedNode k3, k4;
	ASSERT_TRUE(keyedNode(doc, "K3_key100", k3));
	ASSERT_TRUE(keyedNode(doc, "K4_editoff", k4));
	ASSERT_TRUE(k3.Pos->posValue(p));
	EXPECT_EQ("40c00000 40000000 0", bitsOf(p, 3));
	ASSERT_TRUE(k3.Scale->scaleValue(s));
	EXPECT_EQ("3f800000 3f800000 3f800000 0 0 0 3f800000", bitsOf(s, 7));
	ASSERT_TRUE(k4.Pos->posValue(p));
	EXPECT_EQ("41100000 40600000 0", bitsOf(p, 3));
	ASSERT_TRUE(k4.Scale->scaleValueAt(0, s));
	EXPECT_EQ("3e800000 3e800000 3e800000 0 0 0 3f800000", bitsOf(s, 7));
	for (sint32 t = 0; t <= 16000; t += 8000)
	{
		ASSERT_TRUE(k3.Rot->rotValueAt(t, q));
		EXPECT_EQ("0 0 0 3f800000", bitsOf(q, 4));
	}

	// no keys: one value at every time
	SKeyedNode k1, k5;
	ASSERT_TRUE(keyedNode(doc, "K1_prekey", k1));
	ASSERT_TRUE(keyedNode(doc, "K5_nokeys", k5));
	for (sint32 t = 0; t <= 16000; t += 8000)
	{
		ASSERT_TRUE(k1.Pos->posValueAt(t, p));
		EXPECT_EQ("40800000 40a00000 40c00000", bitsOf(p, 3));
		ASSERT_TRUE(k1.Rot->rotValueAt(t, q));
		EXPECT_EQ("0 0 bf000000 3f5db3d7", bitsOf(q, 4));
		ASSERT_TRUE(k5.Rot->rotValueAt(t, q));
		EXPECT_EQ("bd1c3301 be41d9eb be750aa1 3f7398af", bitsOf(q, 4));
		ASSERT_TRUE(k5.Scale->scaleValueAt(t, s));
		EXPECT_EQ("3f666666 3f4ccccd 3f333333 0 0 0 3f800000", bitsOf(s, 7));
	}
}

// The value of a controller whose keys are not evaluated is that the file stores of it over its interval, and refused
// anywhere else, never a value of another time: the error says the controller, the time, the keys and why, and what to do
TEST(PipelineMaxWrite, AValueThatIsNotEvaluatedIsRefused)
{
	CMaxDocument doc(fullSceneClassRegistry());
	std::string err;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_KEYED_50, err, false)) << err;
	SKeyedNode k2;
	ASSERT_TRUE(keyedNode(doc, "K2_twokeys", k2));
	EXPECT_GT(PIPELINE_TEST::unorderKeys(doc.scene()), 0u);
	float p[3], q[4], s[7];
	ASSERT_TRUE(k2.Pos->posValue(p));
	EXPECT_EQ("40000000 0 0", bitsOf(p, 3));
	try
	{
		k2.Pos->posValueAt(4000, p);
		ADD_FAILURE() << "a value at frame 25";
	}
	catch (const EValueAtTime &e)
	{
		EXPECT_EQ("Bezier Position", e.Controller);
		EXPECT_EQ(4000, e.Ticks);
		EXPECT_TRUE(e.TimeKnown);
		EXPECT_EQ("frame 25", e.TimeText);
		EXPECT_FALSE(e.Given);
		EXPECT_EQ("its Bezier Position controller (0x00002008, 0x00000000) has no value at frame 25 that the tools read: it has 2 keys, from "
		          "frame 100 to frame 0, and its keys are not in the order of their times, and the value the file stores of it holds from frame "
		          "50 to frame 50. Put a key there, or save the file with the time slider there, which stores its value",
		    e.text());
		EValueAtTime named = e;
		named.setNode("K2_twokeys");
		EXPECT_EQ("node 'K2_twokeys': " + e.text(), std::string(named.what()));
	}
	EXPECT_THROW(k2.Rot->rotValueAt(4000, q), EValueAtTime);
	EXPECT_THROW(k2.Scale->scaleValueAt(20000, s), EValueAtTime);

	// the same at a frame the scene is given, which the error says
	std::string why;
	ASSERT_TRUE(doc.scene()->setGivenFrame(25, why)) << why;
	try
	{
		k2.Pos->posValue(p);
		ADD_FAILURE() << "a value at frame 25";
	}
	catch (const EValueAtTime &e)
	{
		EXPECT_TRUE(e.Given);
		EXPECT_EQ("its Bezier Position controller (0x00002008, 0x00000000) has no value at frame 25, the given frame, that the tools read: it has 2 "
		          "keys, from frame 100 to frame 0, and its keys are not in the order of their times, and the value the file stores of it holds "
		          "from frame 50 to frame 50. Put a key there, or save the file with the time slider there, which stores its value",
		    e.text());
	}
}

// The scene of the probe's file saved at frame 50 read at a frame it is given (CScene::setGivenFrame): at frame 0 as the tools
// read every file before they took its time, the value of the keys at tick 0 (the values printed at frame 0 for the keys
// there), whatever the interval of the stored values; at frame 25 the value of the keys there; the keys are not edited at
// either frame, as the file is read again at frame 50
TEST(PipelineMaxWrite, ValuesAtAFrameTheSceneIsGiven)
{
	CMaxDocument doc(fullSceneClassRegistry());
	std::string err;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_KEYED_50, err, false)) << err;
	CScene *scene = doc.scene();
	float p[3], q[4], s[7];
	SKeyedNode k2, k5;
	ASSERT_TRUE(keyedNode(doc, "K2_twokeys", k2));
	ASSERT_TRUE(keyedNode(doc, "K5_nokeys", k5));
	uint32 frame = 99;
	EXPECT_FALSE(scene->givenFrame(frame));
	EXPECT_EQ("the time of the file", scene->readTimeWords());

	std::string why;
	ASSERT_TRUE(scene->setGivenFrame(0, why)) << why;
	EXPECT_TRUE(scene->givenFrame(frame));
	EXPECT_EQ(0u, frame);
	sint32 ticks = -1;
	ASSERT_TRUE(scene->readTime(ticks, why));
	EXPECT_EQ(0, ticks);
	ASSERT_TRUE(scene->fileTime(ticks, why));
	EXPECT_EQ(8000, ticks);
	EXPECT_EQ("the given frame", scene->readTimeWords());
	ASSERT_TRUE(k2.Pos->posValue(p));
	EXPECT_EQ("3f800000 0 0", bitsOf(p, 3));
	ASSERT_TRUE(k2.Rot->rotValue(q));
	EXPECT_EQ("0 0 bdb27eb5 3f7f069e", bitsOf(q, 4));
	ASSERT_TRUE(k2.Scale->scaleValue(s));
	EXPECT_EQ("3f800000 3f800000 3f800000 0 0 0 3f800000", bitsOf(s, 7));
	ASSERT_TRUE(k5.Scale->scaleValue(s));
	EXPECT_EQ("3f666666 3f4ccccd 3f333333 0 0 0 3f800000", bitsOf(s, 7));
	// (the stored value of frame 50 stays in the file: an edit of the keys would leave it)
	EXPECT_FALSE(k2.Pos->keyTableWritable(why));
	EXPECT_EQ("the file was saved at frame 50, and stores the value of the controller there, which an edit of its keys would leave as it was: its "
	          "keys are edited in a file saved with the time slider at frame 0 (the file is read here at frame 0, but the tools read it again at "
	          "the frame it was saved at, where they take that stored value)",
	    why);

	ASSERT_TRUE(scene->setGivenFrame(25, why)) << why;
	ASSERT_TRUE(scene->readTime(ticks, why));
	EXPECT_EQ(4000, ticks);
	ASSERT_TRUE(k2.Pos->posValue(p));
	EXPECT_EQ("3fa80000 0 0", bitsOf(p, 3));
	ASSERT_TRUE(k5.Scale->scaleValue(s));
	EXPECT_EQ("3f666666 3f4ccccd 3f333333 0 0 0 3f800000", bitsOf(s, 7));

	// back to the time of the file
	scene->clearGivenFrame();
	EXPECT_FALSE(scene->givenFrame(frame));
	ASSERT_TRUE(k2.Pos->posValue(p));
	EXPECT_EQ("40000000 0 0", bitsOf(p, 3));
}

// A frame is a whole number of ticks at the frame rate of the file, which says the time of every frame but frame 0
TEST(PipelineMaxWrite, AGivenFrameIsAWholeNumberOfTicks)
{
	CScene made(NULL, NULL, NULL);
	std::string why;
	// (a scene made without a file: 30 frames a second)
	ASSERT_TRUE(made.setGivenFrame(50, why)) << why;
	sint32 ticks = -1;
	ASSERT_TRUE(made.readTime(ticks, why));
	EXPECT_EQ(8000, ticks);
	// 7 frames a second: frame 7 is 4800 ticks, frame 1 none
	std::vector<uint8> config;
	{
		CMaxDocument doc(fullSceneClassRegistry());
		std::string err;
		ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_KEYED_50, err, false)) << err;
		ASSERT_TRUE(doc.stream("Config"));
		config = *doc.stream("Config");
	}
	static const uint8 rate30[] = { 0x10, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x1e, 0x00, 0x00, 0x00 };
	size_t found = std::string::npos, count = 0;
	for (size_t i = 0; i + sizeof(rate30) <= config.size(); ++i)
		if (memcmp(&config[i], rate30, sizeof(rate30)) == 0)
		{
			found = i;
			++count;
		}
	ASSERT_EQ(1u, count);
	config[found + 6] = 7;
	CScene at7(NULL, NULL, NULL);
	at7.readFileTime(&config);
	EXPECT_EQ(7, at7.frameRate());
	ASSERT_TRUE(at7.setGivenFrame(7, why)) << why;
	ASSERT_TRUE(at7.readTime(ticks, why));
	EXPECT_EQ(4800, ticks);
	EXPECT_FALSE(at7.setGivenFrame(1, why));
	EXPECT_EQ("frame 1 is no whole number of ticks (4800 a second) at the 7 frames a second of the file", why);
	// (refused: the frame given before stays)
	ASSERT_TRUE(at7.readTime(ticks, why));
	EXPECT_EQ(4800, ticks);
	ASSERT_TRUE(at7.setGivenFrame(0, why)) << why;
	// a file without a Config stream stores no frame rate: frame 0 only
	CScene bare(NULL, NULL, NULL);
	bare.readFileTime((const std::vector<uint8> *)NULL);
	EXPECT_FALSE(bare.setGivenFrame(3, why));
	EXPECT_EQ("the file stores no frame rate, which says the time of frame 3", why);
	ASSERT_TRUE(bare.setGivenFrame(0, why)) << why;
	ASSERT_TRUE(bare.readTime(ticks, why));
	EXPECT_EQ(0, ticks);
}

/* end of file */
