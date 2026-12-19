/**
 * \file pipeline_max_scene_edits.test.cpp
 * \brief Unit tests of the .max edits that need a scene: scenes built in memory (a class directory and a
 * Scene stream of a handful of objects), edited through the typed API, written and read again.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The node's material in both forms of its references chunk (pairs added, replaced and taken out of the
 * sparse 0x2035 form, the flat 0x2034 array kept at its length) and every refusal of the assignment; the
 * map slots of a Standard material (the maps and enables tabs, the Texmaps references and the bytes of
 * the mask, one texmap in two slots); the checks of a scripted plugin's blocks against its stored
 * definition; the texture of a NeL material over a flat reference array; the version guard of the
 * edits on a scene of another version; the name of a node (any length and character, read again, the
 * name it had giving the scene back byte for byte, the refusals); the Reflect/Refract texmap read and its scene
 * written as it is stored.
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
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>

#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../pipeline_max/storage_stream.h"
#include "../../pipeline_max/storage_object.h"
#include "../../pipeline_max/stored_text.h"
#include "../../pipeline_max/class_directory_3.h"
#include "../../pipeline_max/dll_directory.h"
#include "../../pipeline_max/biped/biped_system.h"
#include "../../pipeline_max/config.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/full_registry.h"
#include "../../pipeline_max/builtin/storage/app_data.h"
#include "../../pipeline_max/builtin/node_impl.h"
#include "../../pipeline_max/builtin/root_node.h"
#include "../../pipeline_max/builtin/scene_impl.h"
#include "../../pipeline_max/builtin/track_view_node.h"
#include "../../pipeline_max/builtin/reference_target.h"
#include "../../pipeline_max/builtin/std_mat_2.h"
#include "../../pipeline_max/builtin/bitmap_tex.h"
#include "../../pipeline_max/builtin/reflect_refract.h"
#include "../../pipeline_max/builtin/texmap_container.h"
#include "../../pipeline_max/builtin/param_block_2.h"
#include "../../pipeline_max/builtin/scripted_plugin.h"
#include "../../pipeline_max/builtin/multi_mtl.h"
#include "../../pipeline_max/builtin/nel_mtl.h"
#include "../../pipeline_max/builtin/derived_object.h"
#include "../../pipeline_max_export_common/node_props.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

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

TBytes u32(uint32 v)
{
	TBytes b;
	put32(b, v);
	return b;
}

/// The flat 0x2034 references chunk
TBytes refsFlat(const std::vector<sint32> &refs)
{
	TBytes b;
	for (size_t i = 0; i < refs.size(); ++i) put32(b, (uint32)refs[i]);
	return leaf(0x2034, b);
}

/// The sparse 0x2035 references chunk: the header dword, then (slot, storage index) pairs
TBytes refsMap(const std::vector<std::pair<sint32, sint32>> &pairs)
{
	TBytes b;
	put32(b, 16);
	for (size_t i = 0; i < pairs.size(); ++i)
	{
		put32(b, (uint32)pairs[i].first);
		put32(b, (uint32)pairs[i].second);
	}
	return leaf(0x2035, b);
}

std::vector<std::pair<sint32, sint32>> pairs(sint32 a = -1, sint32 ai = 0, sint32 b = -1, sint32 bi = 0, sint32 c = -1, sint32 ci = 0)
{
	std::vector<std::pair<sint32, sint32>> out;
	if (a >= 0) out.push_back(std::make_pair(a, ai));
	if (b >= 0) out.push_back(std::make_pair(b, bi));
	if (c >= 0) out.push_back(std::make_pair(c, ci));
	return out;
}

/// A modern ParamBlock2 record: id, type, 10 opaque bytes, flag, payload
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

/// A tab of 4-byte inline constants (flag 0x40 each)
TBytes tab32(const std::vector<sint32> &values)
{
	TBytes b;
	put32(b, (uint32)values.size());
	for (size_t i = 0; i < values.size(); ++i)
	{
		b.push_back(0x40);
		put32(b, (uint32)values[i]);
	}
	return b;
}

/// One object of a scene built in memory
struct SObject
{
	NLMISC::CClassId ClassId;
	uint32 SuperClassId;
	std::vector<TBytes> Chunks;
	SObject(const NLMISC::CClassId &classId, uint32 superClassId, const std::vector<TBytes> &chunks = std::vector<TBytes>())
	    : ClassId(classId)
	    , SuperClassId(superClassId)
	    , Chunks(chunks)
	{
	}
};

const NLMISC::CClassId s_Filler = CReferenceTarget::ClassId;

/// The objects every scene of these tests starts with (storage indices 0 to 2): the root node, a
/// reference target for the references the scene object needs, a track view node
std::vector<SObject> sceneStart()
{
	std::vector<SObject> o;
	o.push_back(SObject(CRootNode::ClassId, CRootNode::SuperClassId));
	o.push_back(SObject(s_Filler, CReferenceTarget::SuperClassId));
	o.push_back(SObject(CTrackViewNode::ClassId, CTrackViewNode::SuperClassId));
	return o;
}

/// The scene object, last: its references to the root node (slot 3), the track view node (slot 6) and
/// the reference target (the others)
SObject sceneObject()
{
	std::vector<sint32> refs(12, 1);
	refs[3] = 0;
	refs[6] = 2;
	std::vector<TBytes> chunks;
	chunks.push_back(refsFlat(refs));
	return SObject(CSceneImpl::ClassId, CSceneImpl::SuperClassId, chunks);
}

/// A scene read from the bytes of its class directory and Scene stream
class CMemoryScene
{
public:
	CMemoryScene(const TBytes &classDirectory, const TBytes &sceneStream)
	    : m_Cd(&m_Dll)
	    , m_Scene(fullSceneClassRegistry(), &m_Dll, &m_Cd)
	{
		// no dll: the classes are the library's built-in ones (dll index -1), and a parameter block is made
		// through its superclass with the built-in dll entry
		const TBytes none;
		CStorageStream ds(none);
		m_Dll.serial(ds);
		m_Dll.parse(VersionUnknown);
		CStorageStream cs(classDirectory);
		m_Cd.serial(cs);
		m_Cd.parse(VersionUnknown);
		CStorageStream ss(sceneStream);
		m_Scene.serial(ss);
		m_Scene.parse(VersionUnknown);
	}
	CSceneClass *object(uint32 index) { return m_Scene.container()->getByStorageIndex(index); }
	CScene &scene() { return m_Scene; }
	CClassDirectory3 &classDirectory() { return m_Cd; }
	/// The Scene stream as the library writes it (the scene is not usable afterwards)
	TBytes write()
	{
		m_Scene.clean();
		m_Scene.build(VersionUnknown);
		m_Scene.disown();
		CStorageStream out;
		m_Scene.serial(out);
		TBytes b;
		out.swapBuffer(b);
		return b;
	}

private:
	CDllDirectory m_Dll;
	CClassDirectory3 m_Cd;
	CScene m_Scene;
};

/// The class directory and the Scene stream of objects (one class entry per object, in order)
void sceneBytes(uint16 version, const std::vector<SObject> &objects, TBytes &classDirectory, TBytes &sceneStream)
{
	std::vector<TBytes> entries, chunks;
	for (size_t i = 0; i < objects.size(); ++i)
	{
		CClassEntryHeader h;
		h.DllIndex = -1;
		h.ClassId = objects[i].ClassId;
		h.SuperClassId = objects[i].SuperClassId;
		CStorageStream hs;
		h.serial(hs);
		entries.push_back(cont(0x2040, { leaf(0x2060, hs.buffer()), leaf(0x2042, utf16(NLMISC::toString("Class%u", (uint32)i))) }));
		chunks.push_back(cont((uint16)i, objects[i].Chunks));
	}
	classDirectory.clear();
	for (size_t i = 0; i < entries.size(); ++i) classDirectory.insert(classDirectory.end(), entries[i].begin(), entries[i].end());
	sceneStream = cont(version, chunks);
}

// ---------------------------------------------------------------------------------------------
// The material of a node

const uint32 s_MatA = 3, s_MatB = 4, s_Node = 5;

/// A scene with two Standard materials (3, 4) and a node (5) of these references
std::vector<SObject> nodeScene(const TBytes &references)
{
	std::vector<SObject> o = sceneStart();
	o.push_back(SObject(CStdMat2::ClassId, CStdMat2::SuperClassId));
	o.push_back(SObject(CStdMat2::ClassId, CStdMat2::SuperClassId));
	// the references first, as the classes read their chunks in order
	std::vector<TBytes> node;
	if (!references.empty()) node.push_back(references);
	node.push_back(leaf(0x09ce, u32(0x0c)));
	TBytes parent;
	put32(parent, 0);
	put32(parent, 0);
	node.push_back(leaf(0x0960, parent));
	node.push_back(leaf(0x0962, utf16("Box01")));
	o.push_back(SObject(CNodeImpl::ClassId, CNodeImpl::SuperClassId, node));
	o.push_back(sceneObject());
	return o;
}

/// Edits the node of a scene of these references, writes it and compares with the scene of the expected
/// references
void expectNodeEdit(const TBytes &references, sint32 material, const TBytes &expected)
{
	TBytes cd, stream, cdWant, want;
	sceneBytes(Version9, nodeScene(references), cd, stream);
	sceneBytes(Version9, nodeScene(expected), cdWant, want);
	CMemoryScene s(cd, stream);
	CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
	ASSERT_TRUE(node);
	CReferenceMaker *mtl = material >= 0 ? dynamic_cast<CReferenceMaker *>(s.object((uint32)material)) : nullptr;
	std::string why;
	ASSERT_TRUE(node->canSetMaterial(mtl, why)) << why;
	ASSERT_TRUE(node->setMaterial(mtl, why)) << why;
	EXPECT_EQ(node->material(), mtl);
	EXPECT_EQ(s.write(), want);
	// read again, the node has the material
	CMemoryScene again(cd, want);
	CNodeImpl *back = dynamic_cast<CNodeImpl *>(again.object(s_Node));
	ASSERT_TRUE(back);
	EXPECT_EQ(back->material(), material >= 0 ? again.object((uint32)material) : nullptr);
}

} /* anonymous namespace */

TEST(PipelineMaxSceneEdits, AnUneditedSceneWritesItsBytes)
{
	TBytes cd, stream;
	sceneBytes(Version9, nodeScene(refsMap(pairs(1, 1, 3, s_MatA, 6, 1))), cd, stream);
	CMemoryScene s(cd, stream);
	CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
	ASSERT_TRUE(node);
	EXPECT_TRUE(node->referencesAsMap());
	EXPECT_EQ(node->material(), s.object(s_MatA));
	EXPECT_EQ(s.write(), stream);
}

TEST(PipelineMaxSceneEdits, NodeMaterialInTheSparseForm)
{
	// replaced in place
	expectNodeEdit(refsMap(pairs(1, 1, 3, s_MatA, 6, 1)), s_MatB, refsMap(pairs(1, 1, 3, s_MatB, 6, 1)));
	// taken out: the pair goes, the others stay in their order
	expectNodeEdit(refsMap(pairs(1, 1, 3, s_MatA, 6, 1)), -1, refsMap(pairs(1, 1, 6, 1)));
	// added: the pair goes in at its slot, between the object and slot 6
	expectNodeEdit(refsMap(pairs(1, 1, 6, 1)), s_MatA, refsMap(pairs(1, 1, 3, s_MatA, 6, 1)));
	// added to a chunk of the header alone
	expectNodeEdit(refsMap(pairs()), s_MatB, refsMap(pairs(3, s_MatB)));
}

TEST(PipelineMaxSceneEdits, NodeMaterialInTheFlatForm)
{
	std::vector<sint32> refs(5, -1);
	refs[1] = 1;
	refs[3] = (sint32)s_MatA;
	std::vector<sint32> other = refs, none = refs;
	other[3] = (sint32)s_MatB;
	none[3] = -1;
	expectNodeEdit(refsFlat(refs), s_MatB, refsFlat(other));
	// taken out: the slot is empty, the array keeps its length
	expectNodeEdit(refsFlat(refs), -1, refsFlat(none));
	expectNodeEdit(refsFlat(none), s_MatA, refsFlat(refs));
}

TEST(PipelineMaxSceneEdits, NodeMaterialRefusals)
{
	std::string why;
	// no references chunk, a flat array without slot 3
	{
		TBytes cd, stream;
		sceneBytes(Version9, nodeScene(TBytes()), cd, stream);
		CMemoryScene s(cd, stream);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		EXPECT_FALSE(node->setMaterial(dynamic_cast<CReferenceMaker *>(s.object(s_MatA)), why));
		EXPECT_NE(why.find("no reference chunk"), std::string::npos) << why;
		EXPECT_EQ(s.write(), stream);
	}
	{
		TBytes cd, stream;
		sceneBytes(Version9, nodeScene(refsFlat(std::vector<sint32>(3, -1))), cd, stream);
		CMemoryScene s(cd, stream);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		EXPECT_FALSE(node->setMaterial(dynamic_cast<CReferenceMaker *>(s.object(s_MatA)), why));
		EXPECT_NE(why.find("flat array of 3"), std::string::npos) << why;
		EXPECT_EQ(s.write(), stream);
	}
	// slot 3 holding an object that is not a material, an object that is not a material as the new one,
	// a material of another scene
	{
		TBytes cd, stream;
		sceneBytes(Version9, nodeScene(refsMap(pairs(3, 1))), cd, stream);
		CMemoryScene s(cd, stream);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		EXPECT_FALSE(node->setMaterial(dynamic_cast<CReferenceMaker *>(s.object(s_MatA)), why));
		EXPECT_NE(why.find("not a material (superclass 0x200)"), std::string::npos) << why;
		EXPECT_FALSE(node->setMaterial(nullptr, why));
		EXPECT_EQ(s.write(), stream);
	}
	{
		TBytes cd, stream;
		sceneBytes(Version9, nodeScene(refsMap(pairs(3, s_MatA))), cd, stream);
		CMemoryScene s(cd, stream);
		CMemoryScene other(cd, stream);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		EXPECT_FALSE(node->setMaterial(dynamic_cast<CReferenceMaker *>(s.object(1)), why));
		EXPECT_EQ(why, "the object is not a material");
		EXPECT_FALSE(node->setMaterial(dynamic_cast<CReferenceMaker *>(other.object(s_MatB)), why));
		EXPECT_EQ(why, "the material is not an object of this scene");
		EXPECT_EQ(s.write(), stream);
	}
	// a scene of another version
	{
		TBytes cd, stream;
		sceneBytes(Version3, nodeScene(refsMap(pairs(3, s_MatA))), cd, stream);
		CMemoryScene s(cd, stream);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		EXPECT_FALSE(node->canSetMaterial(dynamic_cast<CReferenceMaker *>(s.object(s_MatB)), why));
		EXPECT_NE(why.find("this file is 0x2004"), std::string::npos) << why;
		EXPECT_EQ(s.write(), stream);
	}
}

// ---------------------------------------------------------------------------------------------
// The map slots of a Standard material

namespace {

const uint32 s_TexX = 3, s_TexY = 4, s_Texmaps = 5, s_Maps = 6, s_Std = 7;

/// A Standard material (7) with its Texmaps object (5, three map slots, each with an amount controller, and the
/// mask unless withMask is false) and its maps block (6, three enables and three maps); two bitmap texmaps (3, 4)
std::vector<SObject> standardScene(uint32 mask, const std::vector<sint32> &texmapRefs, const std::vector<sint32> &enables, const std::vector<sint32> &maps,
    bool withMask = true)
{
	std::vector<SObject> o = sceneStart();
	o.push_back(SObject(CBitmapTex::ClassId, CBitmapTex::SuperClassId));
	o.push_back(SObject(CBitmapTex::ClassId, CBitmapTex::SuperClassId));
	std::vector<TBytes> texmaps;
	texmaps.push_back(refsFlat(texmapRefs));
	if (withMask)
		texmaps.push_back(leaf(0x5003, u32(mask)));
	o.push_back(SObject(CTexmapContainer::ClassId, CTexmapContainer::SuperClassId, texmaps));
	std::vector<TBytes> block;
	block.push_back(pb2Header(CStdMat2::BlockMaps, 2));
	block.push_back(record(0, CParamBlock2::TYPE_BOOL | CParamBlock2::TYPE_TAB_FLAG, 0x40, tab32(enables)));
	block.push_back(record(1, CParamBlock2::TYPE_TEXMAP | CParamBlock2::TYPE_TAB_FLAG, 0x40, tab32(maps)));
	o.push_back(SObject(CParamBlock2::ClassId, CParamBlock2::SuperClassId, block));
	std::vector<sint32> refs(3, -1);
	refs[1] = (sint32)s_Texmaps;
	refs[2] = (sint32)s_Maps;
	std::vector<TBytes> std;
	std.push_back(refsFlat(refs));
	o.push_back(SObject(CStdMat2::ClassId, CStdMat2::SuperClassId, std));
	o.push_back(sceneObject());
	return o;
}

/// The references of the Texmaps object: the amount controller (the reference target, 1) and the map of
/// each slot
std::vector<sint32> texmapRefs(sint32 m0, sint32 m1, sint32 m2)
{
	std::vector<sint32> r;
	r.push_back(1);
	r.push_back(m0);
	r.push_back(1);
	r.push_back(m1);
	r.push_back(1);
	r.push_back(m2);
	return r;
}

std::vector<sint32> three(sint32 a, sint32 b, sint32 c)
{
	std::vector<sint32> v;
	v.push_back(a);
	v.push_back(b);
	v.push_back(c);
	return v;
}

} /* anonymous namespace */

TEST(PipelineMaxSceneEdits, StandardMapSlots)
{
	TBytes cd, stream;
	sceneBytes(Version9, standardScene(0, texmapRefs(-1, -1, -1), three(0, 0, 0), three(-1, -1, -1)), cd, stream);
	TBytes edited;
	{
		CMemoryScene s(cd, stream);
		CStdMat2 *std = dynamic_cast<CStdMat2 *>(s.object(s_Std));
		ASSERT_TRUE(std);
		std::string why;
		// diffuse and ambient take one texmap, as the script sets texture slot 1 on both
		ASSERT_TRUE(std->setMap(CStdMat2::MapDiffuse, s.object(s_TexX), true, why)) << why;
		ASSERT_TRUE(std->setMap(CStdMat2::MapAmbient, s.object(s_TexX), true, why)) << why;
		// specular takes another, its enable off as the slot's
		ASSERT_TRUE(std->setMap(CStdMat2::MapSpecular, s.object(s_TexY), false, why)) << why;
		bool enabled, mask;
		CSceneClass *texmap;
		CReferenceMaker *ref;
		ASSERT_TRUE(std->mapState(CStdMat2::MapAmbient, enabled, texmap, ref, mask));
		EXPECT_TRUE(enabled && mask);
		EXPECT_EQ(texmap, s.object(s_TexX));
		EXPECT_EQ(ref, s.object(s_TexX));
		// a slot the tabs do not hold
		EXPECT_FALSE(std->canSetMap(9, true, why));
		EXPECT_NE(why.find("reflection map (slot 9)"), std::string::npos) << why;
		edited = s.write();
	}
	TBytes cdWant, want;
	sceneBytes(Version9, standardScene(0x3, texmapRefs(s_TexX, s_TexX, s_TexY), three(1, 1, 0), three(s_TexX, s_TexX, s_TexY)), cdWant, want);
	EXPECT_EQ(edited, want) << "the mask is 0x3, the bits of the two slots that are on (the specular slot holds a map and is off); the maps tab holds "
	                           "the storage index of the shared texmap twice";

	// the diffuse map taken away, its enable off: its mask bit, its maps element and its reference go, the arrays
	// keep their lengths
	{
		CMemoryScene s(cd, edited);
		CStdMat2 *std = dynamic_cast<CStdMat2 *>(s.object(s_Std));
		std::string why;
		ASSERT_TRUE(std->setMap(CStdMat2::MapDiffuse, nullptr, false, why)) << why;
		TBytes cdNone, none;
		sceneBytes(Version9, standardScene(0x1, texmapRefs(s_TexX, -1, s_TexY), three(1, 0, 0), three(s_TexX, -1, s_TexY)), cdNone, none);
		EXPECT_EQ(s.write(), none);
	}
}

TEST(PipelineMaxSceneEdits, StandardMapSlotRefusals)
{
	std::string why;
	// a Texmaps object without the amount controller of the slot
	{
		std::vector<sint32> refs = texmapRefs(-1, -1, -1);
		refs[2] = -1;
		TBytes cd, stream;
		sceneBytes(Version9, standardScene(0, refs, three(0, 0, 0), three(-1, -1, -1)), cd, stream);
		CMemoryScene s(cd, stream);
		CStdMat2 *std = dynamic_cast<CStdMat2 *>(s.object(s_Std));
		EXPECT_FALSE(std->setMap(CStdMat2::MapDiffuse, s.object(s_TexX), true, why));
		EXPECT_NE(why.find("no amount controller"), std::string::npos) << why;
		// taking a map away needs none
		EXPECT_TRUE(std->canSetMap(CStdMat2::MapDiffuse, false, why)) << why;
	}
	// another version
	{
		TBytes cd, stream;
		sceneBytes(Version3, standardScene(0, texmapRefs(-1, -1, -1), three(0, 0, 0), three(-1, -1, -1)), cd, stream);
		CMemoryScene s(cd, stream);
		CStdMat2 *std = dynamic_cast<CStdMat2 *>(s.object(s_Std));
		EXPECT_FALSE(std->setMap(CStdMat2::MapDiffuse, s.object(s_TexX), true, why));
		EXPECT_NE(why.find("this file is 0x2004"), std::string::npos) << why;
		EXPECT_EQ(s.write(), stream);
	}
}

// The enable of a map slot written alone: its element of the enables tab and its bit of the mask of the Texmaps
// object, which holds the enable a second time, and nothing else. The map of the slot and the reference of the
// Texmaps object stay, with a map in the slot and without one. Without the mask no enable is written.
TEST(PipelineMaxSceneEdits, StandardMapEnableAlone)
{
	TBytes cd, stream;
	sceneBytes(Version9, standardScene(0x1, texmapRefs(s_TexX, -1, s_TexY), three(1, 0, 0), three(s_TexX, -1, s_TexY)), cd, stream);
	std::string why;
	TBytes edited;
	{
		CMemoryScene s(cd, stream);
		CStdMat2 *std = dynamic_cast<CStdMat2 *>(s.object(s_Std));
		ASSERT_TRUE(std);
		// the specular map, held and off, goes on; the ambient map goes off; the empty diffuse slot goes on
		ASSERT_TRUE(std->canSetMapEnabled(CStdMat2::MapSpecular, why)) << why;
		ASSERT_TRUE(std->setMapEnabled(CStdMat2::MapSpecular, true, why)) << why;
		ASSERT_TRUE(std->setMapEnabled(CStdMat2::MapAmbient, false, why)) << why;
		ASSERT_TRUE(std->setMapEnabled(CStdMat2::MapDiffuse, true, why)) << why;
		bool enabled, mask;
		CSceneClass *texmap;
		CReferenceMaker *ref;
		ASSERT_TRUE(std->mapState(CStdMat2::MapSpecular, enabled, texmap, ref, mask));
		EXPECT_TRUE(enabled && mask);
		EXPECT_EQ(texmap, s.object(s_TexY));
		EXPECT_EQ(ref, s.object(s_TexY));
		ASSERT_TRUE(std->mapState(CStdMat2::MapDiffuse, enabled, texmap, ref, mask));
		EXPECT_TRUE(enabled);
		EXPECT_TRUE(mask) << "the bit is the enable, also of a slot without a map";
		EXPECT_EQ(texmap, nullptr);
		edited = s.write();
	}
	TBytes cdWant, want;
	sceneBytes(Version9, standardScene(0x6, texmapRefs(s_TexX, -1, s_TexY), three(0, 1, 1), three(s_TexX, -1, s_TexY)), cdWant, want);
	EXPECT_EQ(edited, want) << "the three enables, each in the enables tab and in the mask, alone";
	// set back: the bytes of before
	{
		CMemoryScene s(cd, edited);
		CStdMat2 *std = dynamic_cast<CStdMat2 *>(s.object(s_Std));
		ASSERT_TRUE(std);
		ASSERT_TRUE(std->setMapEnabled(CStdMat2::MapSpecular, false, why)) << why;
		ASSERT_TRUE(std->setMapEnabled(CStdMat2::MapAmbient, true, why)) << why;
		ASSERT_TRUE(std->setMapEnabled(CStdMat2::MapDiffuse, false, why)) << why;
		// a slot the tab does not hold
		EXPECT_FALSE(std->canSetMapEnabled(CStdMat2::MapOpacity, why));
		EXPECT_NE(why.find("the enable of the opacity map (slot 6)"), std::string::npos) << why;
		EXPECT_FALSE(std->setMapEnabled(CStdMat2::MapOpacity, true, why));
		EXPECT_EQ(s.write(), stream);
	}
	// another version of the scene
	{
		TBytes cdOld, old;
		sceneBytes(Version3, standardScene(0x5, texmapRefs(s_TexX, -1, s_TexY), three(1, 0, 0), three(s_TexX, -1, s_TexY)), cdOld, old);
		CMemoryScene s(cdOld, old);
		CStdMat2 *std = dynamic_cast<CStdMat2 *>(s.object(s_Std));
		EXPECT_FALSE(std->setMapEnabled(CStdMat2::MapSpecular, true, why));
		EXPECT_NE(why.find("this file is 0x2004"), std::string::npos) << why;
		EXPECT_EQ(s.write(), old);
	}
	// a Texmaps object without the mask: the enable is not written into the enables tab alone, where the mask, which
	// holds it too, cannot follow
	{
		TBytes cdNoMask, noMask;
		sceneBytes(Version9, standardScene(0, texmapRefs(s_TexX, -1, s_TexY), three(1, 0, 0), three(s_TexX, -1, s_TexY), false), cdNoMask, noMask);
		CMemoryScene s(cdNoMask, noMask);
		CStdMat2 *std = dynamic_cast<CStdMat2 *>(s.object(s_Std));
		ASSERT_TRUE(std);
		EXPECT_FALSE(std->canSetMapEnabled(CStdMat2::MapSpecular, why));
		EXPECT_NE(why.find("the enable of the specular map (slot 2) of the Standard material: there is no Texmaps object with a 4-byte mask, which holds the "
		                   "enable too"),
		    std::string::npos)
		    << why;
		EXPECT_FALSE(std->setMapEnabled(CStdMat2::MapSpecular, true, why));
		EXPECT_NE(why.find("4-byte mask"), std::string::npos) << why;
		EXPECT_EQ(s.write(), noMask);
	}
}

// ---------------------------------------------------------------------------------------------
// The blocks of a scripted plugin against its stored definition, the textures of a NeL material

namespace {

const uint32 s_Block = 3, s_Owner = 4;

SScriptClassDef definition(const char *typeA, const char *typeB)
{
	SScriptClassDef def;
	SScriptBlockDef b;
	b.Name = "main";
	b.BlockId = 0;
	b.RefIndex = 0;
	SScriptParamDef a;
	a.Name = "a";
	a.Type = typeA;
	b.Params.push_back(a);
	a.Name = "tTexture_1";
	a.Type = typeB;
	b.Params.push_back(a);
	def.Blocks.push_back(b);
	return def;
}

/// A block (3) of these records, held at reference 0 of an object (4) of this class
std::vector<SObject> blockScene(const std::vector<TBytes> &records, const TBytes &blockReferences, const NLMISC::CClassId &ownerClass, uint32 ownerSuperClass)
{
	std::vector<SObject> o = sceneStart();
	std::vector<TBytes> block;
	if (!blockReferences.empty()) block.push_back(blockReferences);
	block.push_back(pb2Header(0, 2));
	block.insert(block.end(), records.begin(), records.end());
	o.push_back(SObject(CParamBlock2::ClassId, CParamBlock2::SuperClassId, block));
	std::vector<TBytes> owner;
	owner.push_back(refsFlat(std::vector<sint32>(1, (sint32)s_Block)));
	o.push_back(SObject(ownerClass, ownerSuperClass, owner));
	o.push_back(sceneObject());
	return o;
}

TBytes bool32(bool v)
{
	return u32(v ? 1 : 0);
}

} /* anonymous namespace */

TEST(PipelineMaxSceneEdits, ScriptedBlockChecks)
{
	std::string why;
	std::vector<TBytes> records;
	records.push_back(record(0, CParamBlock2::TYPE_BOOL, 0x40, bool32(true)));
	records.push_back(record(1, CParamBlock2::TYPE_TEXMAP, 0x00, TBytes()));
	{
		TBytes cd, stream;
		sceneBytes(Version9, blockScene(records, refsFlat(std::vector<sint32>(1, -1)), s_Filler, CReferenceTarget::SuperClassId), cd, stream);
		CMemoryScene s(cd, stream);
		const CReferenceMaker *owner = dynamic_cast<CReferenceMaker *>(s.object(s_Owner));
		EXPECT_TRUE(CScriptedPlugin::checkBlocks(owner, definition("boolean", "texturemap"), why)) << why;
		// a type of another stored form, a type keyword the library does not know
		EXPECT_FALSE(CScriptedPlugin::checkBlocks(owner, definition("float", "texturemap"), why));
		EXPECT_NE(why.find("stores parameter 'a' with the type 0x4"), std::string::npos) << why;
		EXPECT_FALSE(CScriptedPlugin::checkBlocks(owner, definition("boolean", "fancymap"), why));
		EXPECT_NE(why.find("the type 'fancymap', whose stored form is not known"), std::string::npos) << why;
	}
	// two records of one id
	{
		std::vector<TBytes> twice = records;
		twice.push_back(record(0, CParamBlock2::TYPE_BOOL, 0x40, bool32(false)));
		TBytes cd, stream;
		sceneBytes(Version9, blockScene(twice, refsFlat(std::vector<sint32>(1, -1)), s_Filler, CReferenceTarget::SuperClassId), cd, stream);
		CMemoryScene s(cd, stream);
		EXPECT_FALSE(CScriptedPlugin::checkBlocks(dynamic_cast<CReferenceMaker *>(s.object(s_Owner)), definition("boolean", "texturemap"), why));
		EXPECT_NE(why.find("two records of parameter 'a' (id 0)"), std::string::npos) << why;
	}
}

TEST(PipelineMaxSceneEdits, NelMaterialTextureReferences)
{
	std::string why;
	std::vector<TBytes> records;
	records.push_back(record(0, CParamBlock2::TYPE_BOOL, 0x40, bool32(true)));
	records.push_back(record(1, CParamBlock2::TYPE_TEXMAP, 0x00, TBytes()));
	const SScriptClassDef def = definition("boolean", "texturemap");
	// the sparse form takes the texture of reference slot 0
	{
		TBytes cd, stream;
		sceneBytes(Version9, blockScene(records, refsMap(pairs()), CNelMaterial::ClassId, CNelMaterial::SuperClassId), cd, stream);
		CMemoryScene s(cd, stream);
		CNelMaterial *mtl = dynamic_cast<CNelMaterial *>(s.object(s_Owner));
		ASSERT_TRUE(mtl);
		EXPECT_TRUE(mtl->setTexture(def, 0, nullptr, why)) << why;
		EXPECT_FALSE(mtl->setTexture(def, 0, dynamic_cast<CReferenceMaker *>(s.object(1)), why));
		EXPECT_EQ(why, "the object is not a texmap");
	}
	// a flat array of no element does not grow
	{
		TBytes cd, stream;
		sceneBytes(Version9, blockScene(records, refsFlat(std::vector<sint32>()), CNelMaterial::ClassId, CNelMaterial::SuperClassId), cd, stream);
		CMemoryScene s(cd, stream);
		CNelMaterial *mtl = dynamic_cast<CNelMaterial *>(s.object(s_Owner));
		ASSERT_TRUE(mtl);
		EXPECT_FALSE(mtl->setTexture(def, 0, nullptr, why));
		EXPECT_NE(why.find("flat array of 0, without reference slot 0"), std::string::npos) << why;
		EXPECT_EQ(s.write(), stream);
	}
}

// ---------------------------------------------------------------------------------------------
// Application data of a node

namespace {

struct SEntry
{
	uint32 SubId;
	std::string Text;
	SEntry(uint32 subId, const std::string &text)
	    : SubId(subId)
	    , Text(text)
	{
	}
};

/// The application data chunk of script entries, as the modelling program stores it: the count, then one
/// container per entry with its key (class, superclass, sub-id, size) and its terminated text
TBytes appDataChunk(const std::vector<SEntry> &entries)
{
	std::vector<TBytes> children;
	children.push_back(leaf(0x0100, u32((uint32)entries.size())));
	for (size_t i = 0; i < entries.size(); ++i)
	{
		TBytes value(entries[i].Text.begin(), entries[i].Text.end());
		value.push_back(0);
		TBytes key;
		put32(key, STORAGE::CAppData::ScriptClassId.a());
		put32(key, STORAGE::CAppData::ScriptClassId.b());
		put32(key, STORAGE::CAppData::ScriptSuperClassId);
		put32(key, entries[i].SubId);
		put32(key, (uint32)value.size());
		children.push_back(cont(0x0110, { leaf(0x0120, key), leaf(0x0130, value) }));
	}
	return cont(0x2150, children);
}

/// A scene whose node (5) stores these chunks before its references
std::vector<SObject> appDataScene(const std::vector<TBytes> &before)
{
	std::vector<SObject> o = sceneStart();
	o.push_back(SObject(CStdMat2::ClassId, CStdMat2::SuperClassId));
	o.push_back(SObject(CStdMat2::ClassId, CStdMat2::SuperClassId));
	std::vector<TBytes> node = before;
	node.push_back(refsMap(pairs(1, 1, 6, 1)));
	node.push_back(leaf(0x09ce, u32(0x0c)));
	TBytes parent;
	put32(parent, 0);
	put32(parent, 0);
	node.push_back(leaf(0x0960, parent));
	node.push_back(leaf(0x0962, utf16("Box01")));
	o.push_back(SObject(CNodeImpl::ClassId, CNodeImpl::SuperClassId, node));
	o.push_back(sceneObject());
	return o;
}

TBytes appDataStream(const std::vector<TBytes> &before, uint16 version = Version9)
{
	TBytes cd, stream;
	sceneBytes(version, appDataScene(before), cd, stream);
	return stream;
}

TBytes appDataDirectory()
{
	TBytes cd, stream;
	sceneBytes(Version9, appDataScene(std::vector<TBytes>()), cd, stream);
	return cd;
}

const uint32 s_DontExport = 1423062565, s_IgName = 1423062564, s_DistMax = 1423062552;

} /* anonymous namespace */

TEST(PipelineMaxSceneEdits, AppDataOnANodeThatHasNone)
{
	// The chunk is made as the first chunk of the node, before its references: where every node of the
	// graphics repository that has one stores it, and where the modelling program puts it on a node that
	// had none (probe H_storage_steps, step 01)
	const TBytes plain = appDataStream({});
	const TBytes want = appDataStream({ appDataChunk({ SEntry(s_DontExport, "1") }) });
	{
		CMemoryScene s(appDataDirectory(), plain);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		ASSERT_TRUE(node);
		EXPECT_EQ(node->existingAppData(), nullptr);
		ASSERT_TRUE(node->appData()->setScriptString(s_DontExport, "1"));
		EXPECT_FALSE(node->appData()->storedInFile());
		EXPECT_EQ(s.write(), want);
	}
	// read again: the entry is there; taken out again, the node is stored as it was, without a chunk
	{
		CMemoryScene s(appDataDirectory(), want);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		ASSERT_TRUE(node && node->existingAppData());
		std::string text, why;
		EXPECT_TRUE(node->existingAppData()->getScriptString(s_DontExport, text));
		EXPECT_EQ(text, "1");
		EXPECT_TRUE(node->existingAppData()->storedInFile());
		EXPECT_EQ(s.write(), want);
	}
	{
		CMemoryScene s(appDataDirectory(), plain);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		ASSERT_TRUE(node);
		std::string why;
		ASSERT_TRUE(node->appData()->setScriptString(s_DontExport, "1"));
		ASSERT_TRUE(node->appData()->eraseScriptString(s_DontExport, why)) << why;
		EXPECT_EQ(s.write(), plain);
	}
	// after the chunk 0x2140 of a node that has one
	{
		const TBytes other = leaf(0x2140, u32(7));
		CMemoryScene s(appDataDirectory(), appDataStream({ other }));
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		ASSERT_TRUE(node);
		ASSERT_TRUE(node->appData()->setScriptString(s_IgName, "street"));
		EXPECT_EQ(s.write(), appDataStream({ other, appDataChunk({ SEntry(s_IgName, "street") }) }));
	}
}

TEST(PipelineMaxSceneEdits, AppDataEntriesAddedChangedAndErased)
{
	const TBytes one = appDataStream({ appDataChunk({ SEntry(s_DontExport, "1") }) });
	// a new entry goes after the stored ones (the modelling program appends, step 02 of the probe); a value
	// of another length changes the sizes above it only
	{
		CMemoryScene s(appDataDirectory(), one);
		STORAGE::CAppData *ad = dynamic_cast<CNodeImpl *>(s.object(s_Node))->existingAppData();
		ASSERT_TRUE(ad);
		ASSERT_TRUE(ad->setScriptString(s_IgName, "probe_ig"));
		ASSERT_TRUE(ad->setScriptString(s_DontExport, "0"));
		ASSERT_TRUE(ad->setScriptString(s_DistMax, "250.5"));
		EXPECT_TRUE(ad->hasScriptEntry(s_DistMax));
		EXPECT_EQ(ad->getScriptFloat(s_DistMax, 0.0f), 250.5f);
		EXPECT_EQ(ad->getScriptInt(s_DontExport, 7), 0);
		EXPECT_EQ(s.write(), appDataStream({ appDataChunk({ SEntry(s_DontExport, "0"), SEntry(s_IgName, "probe_ig"), SEntry(s_DistMax, "250.5") }) }));
	}
	// an entry in the middle taken out: the others keep their order
	{
		CMemoryScene s(appDataDirectory(), appDataStream({ appDataChunk({ SEntry(s_DontExport, "0"), SEntry(s_IgName, "probe_ig"), SEntry(s_DistMax, "250.5") }) }));
		STORAGE::CAppData *ad = dynamic_cast<CNodeImpl *>(s.object(s_Node))->existingAppData();
		ASSERT_TRUE(ad);
		std::string why;
		ASSERT_TRUE(ad->eraseScriptString(s_IgName, why)) << why;
		EXPECT_FALSE(ad->hasScriptEntry(s_IgName));
		// an entry that is not there: nothing to do
		EXPECT_TRUE(ad->eraseScriptString(s_IgName, why));
		EXPECT_EQ(s.write(), appDataStream({ appDataChunk({ SEntry(s_DontExport, "0"), SEntry(s_DistMax, "250.5") }) }));
	}
	// the last entry of a chunk the file stores taken out: the chunk stays, empty, as the modelling program
	// stores a node whose entries were all deleted (step 03 of the probe)
	{
		CMemoryScene s(appDataDirectory(), one);
		STORAGE::CAppData *ad = dynamic_cast<CNodeImpl *>(s.object(s_Node))->existingAppData();
		ASSERT_TRUE(ad);
		std::string why;
		ASSERT_TRUE(ad->eraseScriptString(s_DontExport, why)) << why;
		EXPECT_EQ(s.write(), appDataStream({ appDataChunk({}) }));
	}
}

TEST(PipelineMaxSceneEdits, AnEmptyAppDataChunkIsReadAndKept)
{
	const TBytes empty = appDataStream({ appDataChunk({}) });
	{
		CMemoryScene s(appDataDirectory(), empty);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		ASSERT_TRUE(node && node->existingAppData());
		EXPECT_TRUE(node->existingAppData()->entries().empty());
		EXPECT_EQ(s.write(), empty);
	}
	{
		CMemoryScene s(appDataDirectory(), empty);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		ASSERT_TRUE(node && node->existingAppData());
		ASSERT_TRUE(node->existingAppData()->setScriptString(s_DontExport, "1"));
		EXPECT_EQ(s.write(), appDataStream({ appDataChunk({ SEntry(s_DontExport, "1") }) }));
	}
}

TEST(PipelineMaxSceneEdits, AppDataRefusals)
{
	// a file of a Scene version the edits were not checked on: nothing is written, nothing erased
	{
		TBytes cd, stream;
		sceneBytes(0x2004, appDataScene({ appDataChunk({ SEntry(s_DontExport, "1") }) }), cd, stream);
		CMemoryScene s(cd, stream);
		STORAGE::CAppData *ad = dynamic_cast<CNodeImpl *>(s.object(s_Node))->existingAppData();
		ASSERT_TRUE(ad);
		std::string why;
		EXPECT_FALSE(ad->setScriptString(s_DontExport, "0"));
		EXPECT_FALSE(ad->eraseScriptString(s_DontExport, why));
		EXPECT_NE(why.find("0x2004"), std::string::npos) << why;
		EXPECT_EQ(s.write(), stream);
	}
	// a text with a NUL is not a value of an entry
	{
		CMemoryScene s(appDataDirectory(), appDataStream({}));
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		ASSERT_TRUE(node);
		EXPECT_FALSE(node->appData()->setScriptString(s_IgName, std::string("a\0b", 3)));
		EXPECT_EQ(s.write(), appDataStream({}));
	}
}

TEST(PipelineMaxSceneEdits, ScriptValueTexts)
{
	typedef STORAGE::CAppData A;
	EXPECT_EQ(A::scriptTextOfInt(32), "32");
	EXPECT_EQ(A::scriptTextOfInt(-1), "-1");
	EXPECT_EQ(A::scriptTextOfFloat(1000.0f), "1000");
	EXPECT_EQ(A::scriptTextOfFloat(0.1f), "0.1");
	EXPECT_EQ(A::scriptTextOfFloat(1.4f), "1.4");
	EXPECT_EQ(A::scriptTextOfFloat(0.005f), "0.005");
	EXPECT_EQ(A::scriptTextOfColor(39, 57, 97, 255), "39 57 97 255");
	sint32 i = 0;
	EXPECT_TRUE(A::scriptTextToInt("32", i));
	EXPECT_EQ(i, 32);
	EXPECT_FALSE(A::scriptTextToInt("street", i));
	float f = 0.0f;
	EXPECT_TRUE(A::scriptTextToFloat("250.5", f));
	EXPECT_EQ(f, 250.5f);
	// what the dialog wrote under a locale with a decimal comma (47 950 bone distances and 254 interface
	// thresholds of the graphics repository): the reference exporter plugin reads the comma as a point
	EXPECT_TRUE(A::scriptTextToFloat("10,000000", f));
	EXPECT_EQ(f, 10.0f);
	EXPECT_TRUE(A::scriptTextToFloat("0,100000", f));
	EXPECT_EQ(f, 0.1f);
	EXPECT_TRUE(A::scriptTextToFloat("0.005", f));
	EXPECT_EQ(f, 0.005f);
	EXPECT_TRUE(A::scriptTextToFloat(" -1.5e2x", f));
	EXPECT_EQ(f, -150.0f);
	EXPECT_TRUE(A::scriptTextToFloat("1.0", f));
	EXPECT_EQ(f, 1.0f);
	EXPECT_TRUE(A::scriptTextToFloat("5.", f));
	EXPECT_EQ(f, 5.0f);
	EXPECT_TRUE(A::scriptTextToFloat(".5", f));
	EXPECT_EQ(f, 0.5f);
	f = 3.0f;
	EXPECT_FALSE(A::scriptTextToFloat("", f));
	EXPECT_FALSE(A::scriptTextToFloat("<different values>", f));
	EXPECT_FALSE(A::scriptTextToFloat("-", f));
	EXPECT_EQ(f, 3.0f);
	// every float written reads back as itself
	const float values[] = { 0.0f, 1.0f, 0.02f, 1.4f, 15.0f, 0.1f, 200.0f, 1e-5f, 123456.7f, -0.25f };
	for (size_t k = 0; k < sizeof(values) / sizeof(values[0]); ++k)
	{
		float back = -1.0f;
		ASSERT_TRUE(A::scriptTextToFloat(A::scriptTextOfFloat(values[k]), back));
		// "%g" keeps six digits: the value read back is the one a second write gives again
		EXPECT_EQ(A::scriptTextOfFloat(back), A::scriptTextOfFloat(values[k]));
	}
	uint8 c[4] = { 1, 2, 3, 4 };
	A::scriptTextToColor("39 57 97 255", c);
	EXPECT_EQ(c[0], 39);
	EXPECT_EQ(c[1], 57);
	EXPECT_EQ(c[2], 97);
	EXPECT_EQ(c[3], 255);
	A::scriptTextToColor("12 34", c);
	EXPECT_EQ(c[0], 12);
	EXPECT_EQ(c[1], 34);
	EXPECT_EQ(c[2], 255);
	EXPECT_EQ(c[3], 255);
	A::scriptTextToColor("300 -5 0 0", c);
	EXPECT_EQ(c[0], 255);
	EXPECT_EQ(c[1], 0);
	EXPECT_EQ(c[3], 0);
}

// ---------------------------------------------------------------------------------------------
// The text of 8-bit strings

TEST(PipelineMaxSceneEdits, StoredTextIsReadAsWindows1252)
{
	uint replaced = 7;
	// ASCII is the text
	EXPECT_EQ(storedTextToUtf8("fy_s1_baobab_a.shape", &replaced), "fy_s1_baobab_a.shape");
	EXPECT_EQ(replaced, 0u);
	EXPECT_TRUE(storedTextIsAscii("fy_s1_baobab_a.shape"));
	EXPECT_EQ(storedTextToUtf8(std::string()), std::string());
	// a letter of the code page
	EXPECT_EQ(storedTextToUtf8("poign\xe9"
	                           "e",
	              &replaced),
	    "poign\xc3\xa9"
	    "e");
	EXPECT_EQ(replaced, 0u);
	EXPECT_FALSE(storedTextIsAscii("poign\xe9"
	                               "e"));
	// the bytes 0x80 to 0x9f are the characters Windows-1252 puts there, not control characters
	EXPECT_EQ(storedTextToUtf8("\x80\x8c\x9c\x99"), "\xe2\x82\xac\xc5\x92\xc5\x93\xe2\x84\xa2");
	// nothing is detected from the bytes: two bytes that would be one letter in UTF-8 are the two
	// letters they are in Windows-1252 ("A" with tilde, the copyright sign)
	EXPECT_EQ(storedTextToUtf8("caf\xc3\xa9", &replaced), "caf\xc3\x83\xc2\xa9");
	EXPECT_EQ(replaced, 0u);
	// the five bytes Windows-1252 does not define are the replacement character, and counted
	EXPECT_EQ(storedTextToUtf8("a\x81"
	                           "b\x8d\x8f\x90\x9d"
	                           "c",
	              &replaced),
	    "a_b____c");
	EXPECT_EQ(replaced, 5u);
	EXPECT_EQ(StoredTextReplacement, '_');
	// every byte has a text, and every byte Windows-1252 defines comes back from its text
	for (uint b = 1; b < 256; ++b)
	{
		const std::string bytes(1, (char)b);
		uint r = 0, w = 0;
		const std::string text = storedTextToUtf8(bytes, &r);
		ASSERT_FALSE(text.empty()) << b;
		const bool undefined = b == 0x81 || b == 0x8d || b == 0x8f || b == 0x90 || b == 0x9d;
		EXPECT_EQ(r, undefined ? 1u : 0u) << b;
		if (!undefined)
		{
			EXPECT_EQ(utf8ToStoredText(text, &w), bytes) << b;
			EXPECT_EQ(w, 0u) << b;
		}
	}
}

TEST(PipelineMaxSceneEdits, TextIsStoredAsWindows1252)
{
	uint replaced = 7;
	EXPECT_EQ(utf8ToStoredText("lantern_01.ps", &replaced), "lantern_01.ps");
	EXPECT_EQ(replaced, 0u);
	EXPECT_EQ(utf8ToStoredText("c\xc3\xa9r\xc3\xa9monie", &replaced), "c\xe9r\xe9monie");
	EXPECT_EQ(replaced, 0u);
	// the euro sign and the ligature are in the code page, at 0x80 and 0x9c
	EXPECT_EQ(utf8ToStoredText("\xe2\x82\xac \xc5\x93uvre", &replaced), "\x80 \x9cuvre");
	EXPECT_EQ(replaced, 0u);
	// a character the code page does not have is the replacement character, one for one character
	// whatever its length in UTF-8: a Polish letter, a CJK character, an emoji
	EXPECT_EQ(utf8ToStoredText("a\xc5\x82"
	                           "b\xe4\xb8\xad"
	                           "c\xf0\x9f\x98\x80"
	                           "d",
	              &replaced),
	    "a_b_c_d");
	EXPECT_EQ(replaced, 3u);
	// what was replaced reads back as the replacement: the text shown after the edit
	EXPECT_EQ(storedTextToUtf8(utf8ToStoredText("\xc5\x82\xc3\xb3"
	                                            "d\xc5\xba")),
	    "_\xc3\xb3"
	    "d_");
	// bytes that are no UTF-8 (a lone continuation byte, a cut sequence, an overlong form) are replaced
	// as well, one for each byte
	EXPECT_EQ(utf8ToStoredText("a\xa9"
	                           "b",
	              &replaced),
	    "a_b");
	EXPECT_EQ(replaced, 1u);
	EXPECT_EQ(utf8ToStoredText("a\xc3", &replaced), "a_");
	EXPECT_EQ(replaced, 1u);
	EXPECT_EQ(utf8ToStoredText("\xc0\xaf", &replaced), "__");
	EXPECT_EQ(replaced, 2u);
	// a control character of the C1 range has no byte either (the bytes there are other characters)
	EXPECT_EQ(utf8ToStoredText("\xc2\x81", &replaced), "_");
	EXPECT_EQ(replaced, 1u);
}

TEST(PipelineMaxSceneEdits, ScriptEntryText)
{
	// an entry stored by the modelling program on a machine of the French code page, and one whose value
	// goes on after its terminator (the interface file entries of the corpus do)
	const uint32 interfaceFile = 1423062700;
	const std::string tail("a.max\0\xff\x81zz", 10);
	const TBytes stored = appDataStream({ appDataChunk({ SEntry(s_IgName, "\xe9"
	                                                                      "curie"),
	    SEntry(interfaceFile, tail) }) });
	{
		CMemoryScene s(appDataDirectory(), stored);
		STORAGE::CAppData *ad = dynamic_cast<CNodeImpl *>(s.object(s_Node))->existingAppData();
		ASSERT_TRUE(ad);
		std::string text, bytes;
		ASSERT_TRUE(ad->getScriptText(s_IgName, text));
		EXPECT_EQ(text, "\xc3\xa9"
		                "curie");
		ASSERT_TRUE(ad->getScriptString(s_IgName, bytes));
		EXPECT_EQ(bytes, "\xe9"
		                 "curie");
		// the text ends at the first NUL, as the reference exporter plugin reads the value
		ASSERT_TRUE(ad->getScriptText(interfaceFile, text));
		EXPECT_EQ(text, "a.max");
		EXPECT_FALSE(ad->getScriptText(s_DistMax, text));
		// reading rewrites nothing
		EXPECT_EQ(s.write(), stored);
	}
	// a text typed now is stored in the code page; what it cannot hold is replaced and counted
	{
		CMemoryScene s(appDataDirectory(), stored);
		STORAGE::CAppData *ad = dynamic_cast<CNodeImpl *>(s.object(s_Node))->existingAppData();
		ASSERT_TRUE(ad);
		std::string text, bytes;
		uint replaced = 7;
		ASSERT_TRUE(ad->setScriptText(s_IgName, "for\xc3\xaat_\xc5\x82", &replaced));
		EXPECT_EQ(replaced, 1u);
		ASSERT_TRUE(ad->getScriptString(s_IgName, bytes));
		EXPECT_EQ(bytes, "for\xeat__");
		ASSERT_TRUE(ad->getScriptText(s_IgName, text));
		EXPECT_EQ(text, "for\xc3\xaat__");
		EXPECT_FALSE(ad->setScriptText(s_IgName, std::string("a\0b", 3)));
		EXPECT_EQ(s.write(), appDataStream({ appDataChunk({ SEntry(s_IgName, "for\xeat__"), SEntry(interfaceFile, tail) }) }));
	}
}

// ---------------------------------------------------------------------------------------------
// The NeL properties of a node through the catalogue

TEST(PipelineMaxSceneEdits, NodePropertiesAreReadAsTheExportReadsThem)
{
	using namespace NLSCENEPROPS;
	const uint32 lodCount = 1423062537, accel = 1423062561, collision = 1423062613, blendLength = 1423062553, lmcSun = 1423062640;
	const TBytes stored = appDataStream({ appDataChunk({ SEntry(s_IgName, "fy_inn"), SEntry(s_DontExport, "2"), SEntry(collision, "2"), SEntry(s_DistMax, "250,5"),
	    SEntry(accel, "34"), SEntry(lodCount, "2"), SEntry(lodCount + 1, "tree_lod1"), SEntry(lodCount + 2, "tree_lod2"), SEntry(lodCount + 3, "left over"),
	    SEntry(lmcSun, "10 20 30 255"), SEntry(blendLength, "soon") }) });
	CMemoryScene s(appDataDirectory(), stored);
	CSceneClass *node = s.object(s_Node);
	NODEPROPS::CMaxNodeProps props(node);
	EXPECT_EQ(NODEPROPS::nodePropString(node, InstanceGroup), "fy_inn");
	// a switch the reference tests for "not 0", and one it tests for "1"
	EXPECT_TRUE(NODEPROPS::nodePropBool(node, DontExport));
	EXPECT_FALSE(NODEPROPS::nodePropBool(node, Collision));
	// a decimal comma, as a dialog on a machine of that locale wrote it
	EXPECT_EQ(NODEPROPS::nodePropFloat(node, LodDistMax), 250.5f);
	// the parts of the accelerator entry: a cluster, clusterized, audible like visible (the bit is stored the other way round)
	EXPECT_EQ(NODEPROPS::nodePropInt(node, AccelType), 2);
	EXPECT_TRUE(NODEPROPS::nodePropBool(node, AccelClusterize));
	EXPECT_FALSE(NODEPROPS::nodePropBool(node, AccelDynamicPortal));
	EXPECT_TRUE(NODEPROPS::nodePropBool(node, AccelAudibleLikeVisible));
	// the list has as many names as its count says
	std::vector<std::string> names;
	NODEPROPS::nodePropStringList(node, LodNames, names);
	ASSERT_EQ(names.size(), 2u);
	EXPECT_EQ(names[0], "tree_lod1");
	EXPECT_EQ(names[1], "tree_lod2");
	EXPECT_EQ(NODEPROPS::nodePropColor(node, LmcAmbientSun), NLMISC::CRGBA(10, 20, 30));
	// a text where a number is read: the default of the export, and the entry is there all the same
	CPropValue value;
	EXPECT_FALSE(props.stored(LodBlendLength, value));
	EXPECT_TRUE(props.hasEntry(LodBlendLength));
	EXPECT_EQ(NODEPROPS::nodePropFloat(node, LodBlendLength), 5.f);
	// nothing stored: the defaults of the reference exporter plugin
	EXPECT_FALSE(props.hasEntry(LodBlendIn));
	EXPECT_TRUE(NODEPROPS::nodePropBool(node, LodBlendIn));
	EXPECT_TRUE(NODEPROPS::nodePropBool(node, RealtimeLight));
	EXPECT_EQ(NODEPROPS::nodePropString(node, OcclusionModel), "no occlusion");
	// a property a .max file does not store
	EXPECT_FALSE(props.stored(SkeletonRoot, value));
	// an object that carries no entries, and none at all
	EXPECT_TRUE(NODEPROPS::nodePropBool(s.object(s_MatA), LodBlendOut));
	EXPECT_EQ(NODEPROPS::nodePropFloat(NULL, LodDistMax), 1000.f);
	EXPECT_EQ(s.write(), stored);
}

TEST(PipelineMaxSceneEdits, NodePropertiesAreWrittenAsTheScriptsWriteThem)
{
	using namespace NLSCENEPROPS;
	const uint32 lodCount = 1423062537, accel = 1423062561, lmcSun = 1423062640;
	const TBytes none = appDataStream(std::vector<TBytes>());
	CMemoryScene s(appDataDirectory(), none);
	CSceneClass *node = s.object(s_Node);
	NODEPROPS::CMaxNodeProps props(node);
	std::string why;
	uint replaced = 7;
	// a part of the accelerator entry on a node without one: the other parts as the export reads them
	ASSERT_TRUE(props.set(AccelDynamicPortal, CPropValue::fromBool(true), why)) << why;
	ASSERT_TRUE(props.set(AccelType, CPropValue::fromInt(1), why)) << why;
	ASSERT_TRUE(props.set(AccelAudibleLikeVisible, CPropValue::fromBool(false), why)) << why;
	EXPECT_EQ(NODEPROPS::nodePropInt(node, AccelType), 1);
	EXPECT_TRUE(NODEPROPS::nodePropBool(node, AccelClusterize));
	EXPECT_FALSE(NODEPROPS::nodePropBool(node, AccelAudibleLikeVisible));
	// a part has no entry of its own: taking it out sets it to its default
	ASSERT_TRUE(props.erase(AccelDynamicPortal, why)) << why;
	EXPECT_FALSE(NODEPROPS::nodePropBool(node, AccelDynamicPortal));
	ASSERT_TRUE(props.set(LodNames, CPropValue::fromStringList({ "tree_lod1", "tree_lod2" }), why, &replaced)) << why;
	EXPECT_EQ(replaced, 0u);
	ASSERT_TRUE(props.set(LodDistMax, CPropValue::fromFloat(12.5f), why)) << why;
	ASSERT_TRUE(props.set(LodBlendIn, CPropValue::fromBool(false), why)) << why;
	ASSERT_TRUE(props.set(LmcAmbientSun, CPropValue::fromColor(NLMISC::CRGBA(1, 2, 3)), why)) << why;
	// a text is stored in the code page of the file; what that cannot hold is replaced, and counted
	ASSERT_TRUE(props.set(InstanceGroup, CPropValue::fromString("for\xc3\xaat_\xc5\x82"), why, &replaced)) << why;
	EXPECT_EQ(replaced, 1u);
	EXPECT_EQ(NODEPROPS::nodePropString(node, InstanceGroup), "for\xc3\xaat__");
	// refused: a value of another type, outside the range, a property of another kind of file
	EXPECT_FALSE(props.set(LodDistMax, CPropValue::fromInt(3), why));
	EXPECT_FALSE(props.set(LodDistMax, CPropValue::fromFloat(-2.f), why));
	EXPECT_FALSE(props.set(LightGroup, CPropValue::fromInt(9), why));
	EXPECT_FALSE(props.set(SkeletonRoot, CPropValue::fromBool(true), why));
	EXPECT_NE(why.find("skeleton.root"), std::string::npos) << why;
	EXPECT_EQ(s.write(), appDataStream({ appDataChunk({ SEntry(accel, "97"), SEntry(lodCount + 1, "tree_lod1"), SEntry(lodCount + 2, "tree_lod2"), SEntry(lodCount, "2"), SEntry(s_DistMax, "12.5"), SEntry(1423062548, "0"), SEntry(lmcSun, "1 2 3 255"), SEntry(s_IgName, "for\xeat__") }) }));
}

TEST(PipelineMaxSceneEdits, NodePropertiesTakenOutGiveTheFileBack)
{
	using namespace NLSCENEPROPS;
	const TBytes none = appDataStream(std::vector<TBytes>());
	CMemoryScene s(appDataDirectory(), none);
	NODEPROPS::CMaxNodeProps props(s.object(s_Node));
	std::string why;
	ASSERT_TRUE(props.set(InstanceGroup, CPropValue::fromString("fy_inn"), why)) << why;
	ASSERT_TRUE(props.set(LodNames, CPropValue::fromStringList({ "a", "b", "c" }), why)) << why;
	ASSERT_TRUE(props.set(AccelClusterize, CPropValue::fromBool(false), why)) << why;
	ASSERT_TRUE(props.erase(InstanceGroup, why)) << why;
	ASSERT_TRUE(props.erase(LodNames, why)) << why;
	// a part of an entry goes back to its default; the entry itself is taken out through one of its parts
	// only by the caller that knows every part is at its default again
	ASSERT_TRUE(props.erase(AccelClusterize, why)) << why;
	EXPECT_TRUE(props.hasEntry(AccelClusterize));
	EXPECT_TRUE(props.erase(InstanceGroup, why));
	EXPECT_TRUE(props.erase(SkeletonRoot, why));
	EXPECT_EQ(s.write(), appDataStream({ appDataChunk({ SEntry(1423062561, "32") }) }));
}

// The Interface file of most nodes that have one was written by the reference dialog from its buffer: the path, a
// NUL and what the buffer held behind it. It is changed and cleared like any property, and what the edit replaced
// puts the node back as the file had it, with the entry at its place
TEST(PipelineMaxSceneEdits, NodePropertyWrittenFromABufferIsEditedAndPutBack)
{
	using namespace NLSCENEPROPS;
	const uint32 interfaceFile = 1423062700;
	const std::string buffer("C:\\interfaces\\a.max\0rest of the buffer", 38);
	const TBytes stored = appDataStream({ appDataChunk({ SEntry(s_DontExport, "0"), SEntry(interfaceFile, buffer), SEntry(s_IgName, "street") }) });
	std::string why;
	// changed: the entry holds the new text alone, in its place
	{
		CMemoryScene s(appDataDirectory(), stored);
		CSceneClass *node = s.object(s_Node);
		NODEPROPS::CMaxNodeProps props(node);
		// read as the reference exporter plugin reads it: to the first NUL
		EXPECT_EQ(NODEPROPS::nodePropString(node, InterfaceFile), "C:\\interfaces\\a.max");
		EXPECT_TRUE(props.canSet(InterfaceFile, CPropValue::fromString("b.max"), why)) << why;
		ASSERT_TRUE(props.set(InterfaceFile, CPropValue::fromString("b.max"), why)) << why;
		EXPECT_EQ(s.write(), appDataStream({ appDataChunk({ SEntry(s_DontExport, "0"), SEntry(interfaceFile, "b.max"), SEntry(s_IgName, "street") }) }));
	}
	// cleared: the entry goes
	{
		CMemoryScene s(appDataDirectory(), stored);
		NODEPROPS::CMaxNodeProps props(s.object(s_Node));
		ASSERT_TRUE(props.erase(InterfaceFile, why)) << why;
		EXPECT_EQ(s.write(), appDataStream({ appDataChunk({ SEntry(s_DontExport, "0"), SEntry(s_IgName, "street") }) }));
	}
	// each taken back with the entry as it was read before the edit: the bytes of the file, between the two others
	{
		CMemoryScene s(appDataDirectory(), stored);
		NODEPROPS::CMaxNodeProps props(s.object(s_Node));
		std::vector<NODEPROPS::CMaxNodeProps::SStoredEntry> before;
		props.storedEntries(InterfaceFile, before);
		ASSERT_EQ(before.size(), 1u);
		EXPECT_TRUE(before[0].Stored);
		EXPECT_EQ(before[0].Position, 1u);
		EXPECT_EQ(before[0].Bytes.size(), buffer.size() + 1);
		ASSERT_TRUE(props.set(InterfaceFile, CPropValue::fromString("b.max"), why)) << why;
		ASSERT_TRUE(props.restoreEntries(before, why)) << why;
		ASSERT_TRUE(props.erase(InterfaceFile, why)) << why;
		EXPECT_FALSE(props.hasEntry(InterfaceFile));
		ASSERT_TRUE(props.restoreEntries(before, why)) << why;
		// a property the node did not store is taken out again by what was read before it was set
		std::vector<NODEPROPS::CMaxNodeProps::SStoredEntry> none;
		props.storedEntries(LodNames, none);
		ASSERT_EQ(none.size(), 11u);
		EXPECT_FALSE(none[0].Stored);
		ASSERT_TRUE(props.set(LodNames, CPropValue::fromStringList({ "a", "b" }), why)) << why;
		ASSERT_TRUE(props.restoreEntries(none, why)) << why;
		EXPECT_EQ(s.write(), stored);
	}
}

// ---------------------------------------------------------------------------------------------
// Objects added to a scene

TEST(PipelineMaxSceneEdits, AnObjectAddedBeforeTheSceneObject)
{
	TBytes cd, stream;
	sceneBytes(Version9, nodeScene(refsMap(pairs(1, 1, 6, 1))), cd, stream);
	{
		CMemoryScene s(cd, stream);
		CSceneClassContainer *container = s.scene().container();
		const uint32 count = container->storageObjectCount();
		std::string why;
		// a Standard material (class 3 of the directory) without a chunk of its own
		CSceneClass *added = container->appendObject(3, TBytes(), why);
		ASSERT_TRUE(added) << why;
		EXPECT_TRUE(dynamic_cast<CStdMat2 *>(added));
		// it takes the index the scene object had, which moves up by one; the others keep theirs
		EXPECT_EQ(container->storageObjectCount(), count + 1);
		EXPECT_EQ(s.object(count - 1), added);
		EXPECT_TRUE(dynamic_cast<CSceneImpl *>(s.object(count)));
		EXPECT_EQ(container->scene(), s.object(count));
		uint32 index = 0;
		EXPECT_TRUE(container->findStorageIndex(added, index));
		EXPECT_EQ(index, count - 1);
		// the node takes it as its material: a reference to an object stored after the node
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		ASSERT_TRUE(node);
		ASSERT_TRUE(node->setMaterial(dynamic_cast<CReferenceMaker *>(added), why)) << why;
		// written: the objects of the file in their places, the new one, the scene object last
		const std::vector<SObject> want = nodeScene(refsMap(pairs(1, 1, 3, (sint32)(count - 1), 6, 1)));
		std::vector<TBytes> chunks;
		for (size_t i = 0; i + 1 < want.size(); ++i) chunks.push_back(cont((uint16)i, want[i].Chunks));
		chunks.push_back(cont(3, std::vector<TBytes>()));
		chunks.push_back(cont((uint16)(want.size() - 1), want.back().Chunks));
		const TBytes written = s.write();
		EXPECT_EQ(written, cont(Version9, chunks));
		// read again: the node has the added material
		CMemoryScene again(cd, written);
		CNodeImpl *back = dynamic_cast<CNodeImpl *>(again.object(s_Node));
		ASSERT_TRUE(back);
		EXPECT_EQ(back->material(), again.object(count - 1));
		EXPECT_EQ(again.write(), written);
	}
	// an object with content, which refers to the one added before it
	{
		CMemoryScene s(cd, stream);
		CSceneClassContainer *container = s.scene().container();
		const uint32 count = container->storageObjectCount();
		std::string why;
		ASSERT_TRUE(container->appendObject(3, TBytes(), why)) << why;
		TBytes parent;
		put32(parent, 0);
		put32(parent, 0);
		TBytes content;
		const TBytes parts[] = { refsMap(pairs(1, 1, 3, (sint32)(count - 1), 6, 1)), leaf(0x09ce, u32(0x0c)), leaf(0x0960, parent), leaf(0x0962, utf16("Box02")) };
		for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) content.insert(content.end(), parts[i].begin(), parts[i].end());
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(container->appendObject((uint16)s_Node, content, why));
		ASSERT_TRUE(node) << why;
		EXPECT_EQ(node->material(), s.object(count - 1));
		EXPECT_EQ(node->userName(), ucstring("Box02"));
		EXPECT_EQ(node->parent(), dynamic_cast<INode *>(s.object(0)));
		const TBytes written = s.write();
		CMemoryScene again(cd, written);
		EXPECT_EQ(again.scene().container()->storageObjectCount(), count + 2);
		EXPECT_EQ(again.write(), written);
	}
	// refused: a class the directory has not, and nothing changes
	{
		CMemoryScene s(cd, stream);
		std::string why;
		EXPECT_FALSE(s.scene().container()->appendObject(99, TBytes(), why));
		EXPECT_NE(why.find("no class 99"), std::string::npos) << why;
		EXPECT_EQ(s.write(), stream);
	}
	// refused: a file of a Scene version the edits were not checked on
	{
		TBytes cdOld, old;
		sceneBytes(0x2004, nodeScene(refsMap(pairs(1, 1, 6, 1))), cdOld, old);
		CMemoryScene s(cdOld, old);
		std::string why;
		EXPECT_FALSE(s.scene().container()->appendObject(3, TBytes(), why));
		EXPECT_NE(why.find("0x2004"), std::string::npos) << why;
		EXPECT_EQ(s.write(), old);
	}
	// a file of the later known version takes the object, and says what is not verified of it; a file of the
	// version the classes are proven on has nothing to say
	{
		TBytes cdLater, later;
		sceneBytes(Version2010, nodeScene(refsMap(pairs(1, 1, 6, 1))), cdLater, later);
		CMemoryScene s(cdLater, later);
		std::string why, unverified;
		const uint32 count = s.scene().container()->storageObjectCount();
		ASSERT_TRUE(s.scene().container()->appendObject(3, TBytes(), why, &unverified)) << why;
		EXPECT_NE(unverified.find("0x2012"), std::string::npos) << unverified;
		EXPECT_NE(unverified.find("0x200e"), std::string::npos) << unverified;
		EXPECT_EQ(s.scene().container()->storageObjectCount(), count + 1);
		CMemoryScene first(cd, stream);
		unverified = "not cleared";
		ASSERT_TRUE(first.scene().container()->appendObject(3, TBytes(), why, &unverified)) << why;
		EXPECT_TRUE(unverified.empty()) << unverified;
	}
	// refused, and nothing changes: a reference of the content that names no object of the scene, one that names an
	// object that cannot be referenced, a node without a parent or with a parent that is no node
	{
		CMemoryScene s(cd, stream);
		CSceneClassContainer *container = s.scene().container();
		const uint32 count = container->storageObjectCount();
		std::string why;
		TBytes parent;
		put32(parent, 0);
		put32(parent, 0);
		// the new object is count - 1, the scene object count: count + 1 is none
		{
			TBytes content;
			const TBytes parts[] = { refsMap(pairs(1, 1, 3, (sint32)(count + 1), 6, 1)), leaf(0x09ce, u32(0x0c)), leaf(0x0960, parent), leaf(0x0962, utf16("Box02")) };
			for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) content.insert(content.end(), parts[i].begin(), parts[i].end());
			EXPECT_FALSE(container->appendObject((uint16)s_Node, content, why));
			EXPECT_NE(why.find(NLMISC::toString("storage index %u", count + 1)), std::string::npos) << why;
		}
		// the parent is the material, no node
		{
			TBytes notNode;
			put32(notNode, s_MatA);
			put32(notNode, 0);
			TBytes content;
			const TBytes parts[] = { refsMap(pairs(1, 1, 6, 1)), leaf(0x09ce, u32(0x0c)), leaf(0x0960, notNode), leaf(0x0962, utf16("Box02")) };
			for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) content.insert(content.end(), parts[i].begin(), parts[i].end());
			EXPECT_FALSE(container->appendObject((uint16)s_Node, content, why));
			EXPECT_NE(why.find("the parent of the node"), std::string::npos) << why;
			EXPECT_NE(why.find("no node"), std::string::npos) << why;
		}
		// no parent at all
		{
			TBytes content;
			const TBytes parts[] = { refsMap(pairs(1, 1, 6, 1)), leaf(0x09ce, u32(0x0c)), leaf(0x0962, utf16("Box02")) };
			for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) content.insert(content.end(), parts[i].begin(), parts[i].end());
			EXPECT_FALSE(container->appendObject((uint16)s_Node, content, why));
			EXPECT_NE(why.find("has no parent"), std::string::npos) << why;
		}
		// the node as its own parent (the new object takes the index count - 1)
		{
			TBytes self;
			put32(self, count - 1);
			put32(self, 0);
			TBytes content;
			const TBytes parts[] = { refsMap(pairs(1, 1, 6, 1)), leaf(0x09ce, u32(0x0c)), leaf(0x0960, self), leaf(0x0962, utf16("Box02")) };
			for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) content.insert(content.end(), parts[i].begin(), parts[i].end());
			EXPECT_FALSE(container->appendObject((uint16)s_Node, content, why));
			EXPECT_NE(why.find("the node itself"), std::string::npos) << why;
		}
		// no version chunk, no name
		{
			TBytes content;
			const TBytes parts[] = { refsMap(pairs(1, 1, 6, 1)), leaf(0x0960, parent), leaf(0x0962, utf16("Box02")) };
			for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) content.insert(content.end(), parts[i].begin(), parts[i].end());
			EXPECT_FALSE(container->appendObject((uint16)s_Node, content, why));
			EXPECT_NE(why.find("no version chunk"), std::string::npos) << why;
		}
		{
			TBytes content;
			const TBytes parts[] = { refsMap(pairs(1, 1, 6, 1)), leaf(0x09ce, u32(0x0c)), leaf(0x0960, parent) };
			for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) content.insert(content.end(), parts[i].begin(), parts[i].end());
			EXPECT_FALSE(container->appendObject((uint16)s_Node, content, why));
			EXPECT_NE(why.find("has no name"), std::string::npos) << why;
		}
		// a negative reference slot
		{
			TBytes content;
			const std::vector<std::pair<sint32, sint32>> negative = { { -1, 1 }, { 6, 1 } };
			const TBytes parts[] = { refsMap(negative), leaf(0x09ce, u32(0x0c)), leaf(0x0960, parent), leaf(0x0962, utf16("Box02")) };
			for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) content.insert(content.end(), parts[i].begin(), parts[i].end());
			EXPECT_FALSE(container->appendObject((uint16)s_Node, content, why));
			EXPECT_NE(why.find("the reference slot -1"), std::string::npos) << why;
		}
		// the references stored both ways
		{
			TBytes array;
			put32(array, 1);
			TBytes content;
			const TBytes parts[] = { leaf(0x2034, array), refsMap(pairs(1, 1, 6, 1)), leaf(0x09ce, u32(0x0c)), leaf(0x0960, parent), leaf(0x0962, utf16("Box02")) };
			for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) content.insert(content.end(), parts[i].begin(), parts[i].end());
			EXPECT_FALSE(container->appendObject((uint16)s_Node, content, why));
			EXPECT_NE(why.find("its references twice"), std::string::npos) << why;
		}
		EXPECT_EQ(container->storageObjectCount(), count);
		EXPECT_EQ(s.write(), stream);
	}
}

// ---------------------------------------------------------------------------------------------
// The name of a node

namespace {

const uint32 s_NamedA = 3, s_NamedB = 4;

/// The bytes of a name chunk: the UTF-16 code units of a text, without a terminator
TBytes nameUnits(const std::string &utf8)
{
	const ucstring units = NLMISC::CUtfStringView(utf8).toUtf16();
	TBytes b;
	for (size_t i = 0; i < units.size(); ++i)
		put16(b, (uint16)units[i]);
	return b;
}

/// A scene of two nodes, 3 at the top and 4 under it, of these name chunks, each with the references before its name and
/// the state flags after it
std::vector<SObject> namedNodes(const TBytes &nameA, const TBytes &nameB)
{
	std::vector<SObject> o = sceneStart();
	for (uint32 i = 0; i < 2; ++i)
	{
		std::vector<TBytes> node;
		node.push_back(refsMap(pairs(1, 1, 6, 1)));
		node.push_back(leaf(0x09ce, u32(0x0c)));
		TBytes parent;
		put32(parent, i == 0 ? 0 : s_NamedA);
		put32(parent, 0);
		node.push_back(leaf(0x0960, parent));
		node.push_back(leaf(0x0962, i == 0 ? nameA : nameB));
		TBytes flags;
		put32(flags, i == 0 ? 0 : 0x40);
		put32(flags, 0);
		node.push_back(leaf(0x0963, flags));
		o.push_back(SObject(CNodeImpl::ClassId, CNodeImpl::SuperClassId, node));
	}
	o.push_back(sceneObject());
	return o;
}

std::string nameOf(CMemoryScene &s, uint32 index)
{
	CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(index));
	return node ? ucstring(node->userName()).toUtf8() : std::string("(no node)");
}

} /* anonymous namespace */

// A name of any length, and any character as it is given (a letter outside ASCII is one code unit, a character outside
// the basic plane two): the scene written has the name chunk of the new name and every other byte as it was, a fresh read
// of it gives the name, and the name the node had gives the scene back byte for byte
TEST(PipelineMaxSceneEdits, ANodeNameIsWrittenAsItIsGiven)
{
	const std::string names[] = { "a", "R\xc3\xa9n\xc3\xa9", "tree_\xe6\x97\xa5_\xf0\x9f\x8c\xb2", std::string(65, 'n'), std::string(300, 'x') + " \xc3\xa9" };
	for (size_t n = 0; n < sizeof(names) / sizeof(names[0]); ++n)
	{
		const std::string &name = names[n];
		SCOPED_TRACE(name);
		TBytes cd, stream, cdWant, want;
		sceneBytes(Version9, namedNodes(nameUnits("Box01"), nameUnits("Box02")), cd, stream);
		sceneBytes(Version9, namedNodes(nameUnits(name), nameUnits("Box02")), cdWant, want);
		CMemoryScene s(cd, stream);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_NamedA));
		ASSERT_TRUE(node);
		std::string why;
		EXPECT_TRUE(node->userNameWritable(why)) << why;
		ASSERT_TRUE(node->canSetUserName(name, why)) << why;
		ASSERT_TRUE(node->setUserName(name, why)) << why;
		EXPECT_EQ(nameOf(s, s_NamedA), name);
		// the name chunk alone differs: the scene made with the new name, byte for byte (the other node, the chunks before
		// and after the name, the sizes of the containers)
		const TBytes written = s.write();
		EXPECT_EQ(written, want);
		// read again: the node has the name, the other node its own, and the scene writes the same bytes again
		CMemoryScene again(cd, written);
		EXPECT_EQ(nameOf(again, s_NamedA), name);
		EXPECT_EQ(nameOf(again, s_NamedB), "Box02");
		CNodeImpl *back = dynamic_cast<CNodeImpl *>(again.object(s_NamedA));
		ASSERT_TRUE(back);
		EXPECT_EQ(dynamic_cast<CNodeImpl *>(again.object(s_NamedB))->parent(), back);
		// the name it had: the scene as it was read
		ASSERT_TRUE(back->setUserName("Box01", why)) << why;
		EXPECT_EQ(again.write(), stream);
	}
	// the name of the second node, the first one's as it was
	{
		TBytes cd, stream, cdWant, want;
		sceneBytes(Version9, namedNodes(nameUnits("Box01"), nameUnits("Box02")), cd, stream);
		sceneBytes(Version9, namedNodes(nameUnits("Box01"), nameUnits("Box01_lod1")), cdWant, want);
		CMemoryScene s(cd, stream);
		std::string why;
		ASSERT_TRUE(dynamic_cast<CNodeImpl *>(s.object(s_NamedB))->setUserName("Box01_lod1", why)) << why;
		EXPECT_EQ(s.write(), want);
	}
}

// Refused, with nothing written: a name that is not UTF-8, holds a NUL or is empty; a file of a Scene version the edits were
// not checked on. A node whose stored name is no text (a NUL in it, an unpaired surrogate) says so, takes a name all the
// same, and takes the code units it was read with back: the scene as it was read, byte for byte
TEST(PipelineMaxSceneEdits, NodeNameRefusals)
{
	std::string why;
	{
		TBytes cd, stream;
		sceneBytes(Version9, namedNodes(nameUnits("Box01"), nameUnits("Box02")), cd, stream);
		CMemoryScene s(cd, stream);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_NamedA));
		ASSERT_TRUE(node);
		EXPECT_FALSE(node->setUserName("\xff", why));
		EXPECT_EQ(why, "the name is not valid UTF-8");
		EXPECT_FALSE(node->canSetUserName("a\xc3", why));
		EXPECT_EQ(why, "the name is not valid UTF-8");
		EXPECT_FALSE(node->setUserName(std::string("a\0b", 3), why));
		EXPECT_EQ(why, "the name contains a NUL character");
		EXPECT_FALSE(node->setUserName(std::string(), why));
		EXPECT_NE(why.find("needs a name"), std::string::npos) << why;
		EXPECT_EQ(nameOf(s, s_NamedA), "Box01");
		EXPECT_EQ(s.write(), stream);
	}
	// a stored name with a NUL, and one with a high surrogate without its low one
	TBytes nul = nameUnits("B");
	put16(nul, 0);
	put16(nul, 'x');
	TBytes unpaired;
	put16(unpaired, 0xd800);
	put16(unpaired, 'a');
	const TBytes stored[] = { nul, unpaired };
	const char *const says[] = { "a NUL at character 1 of 3", "unpaired surrogate" };
	for (size_t i = 0; i < 2; ++i)
	{
		TBytes cd, stream;
		sceneBytes(Version9, namedNodes(stored[i], nameUnits("Box02")), cd, stream);
		CMemoryScene s(cd, stream);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_NamedA));
		ASSERT_TRUE(node);
		// the name chunk is written as any other; the stored name is no text, which no text given to setUserName gives back
		EXPECT_TRUE(node->userNameWritable(why)) << why;
		EXPECT_FALSE(node->userNameIsText(why));
		EXPECT_NE(why.find(says[i]), std::string::npos) << why;
		EXPECT_TRUE(dynamic_cast<CNodeImpl *>(s.object(s_NamedB))->userNameIsText(why)) << why;
		// a name of text over it: the scene of that name (written from a scene of its own, as a scene is written once)
		const ucstring had = node->userName();
		ASSERT_TRUE(node->canSetUserName("Box01", why)) << why;
		ASSERT_TRUE(node->setUserName("Box01", why)) << why;
		EXPECT_TRUE(node->userNameIsText(why)) << why;
		{
			TBytes cdWant, want;
			sceneBytes(Version9, namedNodes(nameUnits("Box01"), nameUnits("Box02")), cdWant, want);
			CMemoryScene named(cd, stream);
			CNodeImpl *other = dynamic_cast<CNodeImpl *>(named.object(s_NamedA));
			ASSERT_TRUE(other);
			ASSERT_TRUE(other->setUserName("Box01", why)) << why;
			EXPECT_EQ(named.write(), want);
		}
		// the text of the name it had does not give it back, its code units do: the scene as it was read
		EXPECT_FALSE(node->setUserName(ucstring(had).toUtf8(), why));
		EXPECT_FALSE(node->setUserNameUnits(ucstring(), why));
		EXPECT_NE(why.find("needs a name"), std::string::npos) << why;
		ASSERT_TRUE(node->setUserNameUnits(had, why)) << why;
		EXPECT_TRUE(node->userName() == had);
		const TBytes written = s.write();
		EXPECT_EQ(written, stream);
		// read again from what was written: the same code units
		CMemoryScene again(cd, written);
		CNodeImpl *back = dynamic_cast<CNodeImpl *>(again.object(s_NamedA));
		ASSERT_TRUE(back);
		EXPECT_TRUE(back->userName() == had);
	}
	// a scene of another version
	{
		TBytes cd, stream;
		sceneBytes(0x2004, namedNodes(nameUnits("Box01"), nameUnits("Box02")), cd, stream);
		CMemoryScene s(cd, stream);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_NamedA));
		ASSERT_TRUE(node);
		EXPECT_FALSE(node->canSetUserName("Box03", why));
		EXPECT_NE(why.find("this file is 0x2004"), std::string::npos) << why;
		EXPECT_FALSE(node->setUserName("Box03", why));
		EXPECT_FALSE(node->setUserNameUnits(NLMISC::CUtfStringView(std::string("Box03")).toUtf16(), why));
		EXPECT_NE(why.find("this file is 0x2004"), std::string::npos) << why;
		EXPECT_EQ(s.write(), stream);
	}
}

// ---------------------------------------------------------------------------------------------
// What an edit that adds an object of a class a file does not have needs: objects taken out again, a
// class entry, the definition of a scripted class

namespace {

uint32 crc32Of(const TBytes &v)
{
	uint32 crc = 0xffffffffu;
	for (size_t i = 0; i < v.size(); ++i)
	{
		crc ^= v[i];
		for (int k = 0; k < 8; ++k)
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
	}
	return ~crc;
}

/// A container chunk of this content
TBytes contOf(uint16 id, const TBytes &content)
{
	TBytes b;
	put16(b, id);
	put32(b, (uint32)(content.size() + 6) | 0x80000000u);
	b.insert(b.end(), content.begin(), content.end());
	return b;
}

TBytes joined(const TBytes &a, const TBytes &b)
{
	TBytes r = a;
	r.insert(r.end(), b.begin(), b.end());
	return r;
}

/// A Config stream with this chunk of the definitions of scripted classes between two others
TBytes configStream(const TBytes &definitions)
{
	return joined(joined(leaf(0x2090, u32(0)), definitions), leaf(0x20e0, u32(7)));
}

void readConfig(CConfig &config, const TBytes &bytes)
{
	CStorageStream in(bytes);
	config.serial(in);
	config.parse(VersionUnknown);
}

TBytes writeConfig(CConfig &config)
{
	CStorageStream out;
	config.serial(out);
	TBytes b;
	out.swapBuffer(b);
	return b;
}

/// The definition of another scripted class: one block of one parameter
SScriptValue otherDefinition()
{
	SScriptValue keywords = SScriptValue::makeList();
	keywords.add(SScriptValue::makeName("type")).add(SScriptValue::makeName("integer"));
	SScriptValue param = SScriptValue::makeList();
	param.add(SScriptValue::makeName("Reaction")).add(keywords);
	SScriptValue block = SScriptValue::makeList();
	block.add(SScriptValue::makeName("pblock")).add(SScriptValue::makeInt(0)).add(SScriptValue::makeInt(1)).add(SScriptValue::makeList()).add(param);
	SScriptValue definition = SScriptValue::makeList();
	definition.add(block);
	return definition;
}

const NLMISC::CClassId s_OtherScripted(0x7f374277, 0x5d3971df);
const uint32 s_OtherScriptedSuper = 0x00000010;

TBytes nelDefinitionEntry()
{
	SScriptValue definition;
	CNelMaterial::definitionOfVersion14(definition);
	TBytes entry;
	CConfig::buildScriptClassBytes(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, entry);
	return entry;
}

} /* anonymous namespace */

TEST(PipelineMaxSceneEdits, TheDefinitionOfTheNelMaterialScriptHasTheBytesFilesStore)
{
	// every file of the graphics repository that holds a NeL Material stores this definition: 20,865 bytes
	// of this checksum (pipeline_max_corpus_test --mtl-convert-census, 6,500 files)
	SScriptValue definition;
	CNelMaterial::definitionOfVersion14(definition);
	TBytes bytes;
	CConfig::buildScriptClassBytes(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, bytes);
	EXPECT_EQ(bytes.size(), 20865u);
	EXPECT_EQ(crc32Of(bytes), 0x51da7a7cu);
	// one parameter less is another definition
	definition.Values[1].Values.pop_back();
	CConfig::buildScriptClassBytes(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, bytes);
	EXPECT_NE(crc32Of(bytes), 0x51da7a7cu);
}

TEST(PipelineMaxSceneEdits, ADefinitionIsAddedToAFileWithoutScriptedObjectsAndTakenOutAgain)
{
	// such a file stores its definitions chunk as an empty leaf
	const TBytes stored = configStream(leaf(0x2180, TBytes()));
	CConfig config;
	readConfig(config, stored);
	EXPECT_EQ(config.scriptClassCount(), 0u);
	SScriptValue definition;
	CNelMaterial::definitionOfVersion14(definition);
	std::string err;
	SScriptClassDef def;
	EXPECT_FALSE(CNelMaterial::definition(config, def, err));
	ASSERT_TRUE(config.addScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, err)) << err;
	EXPECT_EQ(config.scriptClassCount(), 1u);

	// the leaf is a container with the one definition, the other chunks are as they were
	const TBytes entry = nelDefinitionEntry();
	EXPECT_EQ(writeConfig(config), configStream(contOf(0x2180, contOf(0x0040, entry))));
	TBytes back;
	ASSERT_TRUE(config.scriptClassBytes(CNelMaterial::SuperClassId, CNelMaterial::ClassId, back));
	EXPECT_EQ(back, entry);

	// it reads as the script declares its blocks
	ASSERT_TRUE(CNelMaterial::definition(config, def, err)) << err;
	ASSERT_EQ(def.Blocks.size(), 9u);
	const char *names[] = { "nlbp", "main", "textures", "slot1", "slot2", "slot3", "slot4", "slot5", "slot6" };
	const size_t counts[] = { 10, 37, 24, 19, 19, 19, 19, 0, 0 };
	for (size_t b = 0; b < 9; ++b)
	{
		EXPECT_EQ(def.Blocks[b].Name, names[b]);
		EXPECT_EQ(def.Blocks[b].BlockId, (sint32)b);
		EXPECT_EQ(def.Blocks[b].RefIndex, (sint32)b + 1);
		EXPECT_EQ(def.Blocks[b].Params.size(), counts[b]);
	}
	EXPECT_FALSE(def.Blocks[0].Params[1].HasDefault);
	const SScriptParamDef &bump = def.Blocks[1].Params[9];
	EXPECT_EQ(bump.Name, "fBumpUScale");
	EXPECT_EQ(bump.Type, "float");
	ASSERT_TRUE(bump.HasDefault);
	EXPECT_EQ(bump.Default.Kind, SScriptValue::Float);
	EXPECT_EQ(bump.Default.F[0], 0.01f);
	// a float whose default the script wrote as an integer
	const SScriptParamDef &bias = def.Blocks[1].Params[28];
	EXPECT_EQ(bias.Name, "fZBias");
	ASSERT_TRUE(bias.HasDefault);
	EXPECT_EQ(bias.Default.Kind, SScriptValue::Int);
	EXPECT_FALSE(def.Blocks[1].Params[31].HasDefault);
	const SScriptParamDef &user = def.Blocks[1].Params[35];
	EXPECT_EQ(user.Name, "cUserColor");
	ASSERT_TRUE(user.HasDefault);
	EXPECT_EQ(user.Default.Kind, SScriptValue::Color);
	EXPECT_EQ(user.Default.F[0], 255.0f);
	EXPECT_EQ(user.Default.F[1], 0.0f);
	EXPECT_EQ(def.Blocks[2].Params[16].Name, "tTexture_1");
	EXPECT_EQ(def.Blocks[2].Params[16].Type, "textureMap");
	EXPECT_EQ(def.Blocks[6].Params[18].Name, "iConstantAlpha_4");

	// the tree read back writes the same bytes
	SScriptValue tree;
	ASSERT_TRUE(config.readScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, tree, err)) << err;
	CConfig::buildScriptClassBytes(CNelMaterial::SuperClassId, CNelMaterial::ClassId, tree, back);
	EXPECT_EQ(back, entry);

	// a second one of the class is refused, and so is taking out one of another class
	EXPECT_FALSE(config.addScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, err));
	EXPECT_NE(err.find("already"), std::string::npos) << err;
	EXPECT_FALSE(config.removeLastScriptClass(s_OtherScriptedSuper, s_OtherScripted, err));
	EXPECT_EQ(config.scriptClassCount(), 1u);

	// taken out, the stream is the stored one: the container is the empty leaf again
	ASSERT_TRUE(config.removeLastScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, err)) << err;
	EXPECT_EQ(config.scriptClassCount(), 0u);
	EXPECT_EQ(writeConfig(config), stored);
	EXPECT_FALSE(config.removeLastScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, err));
	// and added once more
	ASSERT_TRUE(config.addScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, err)) << err;
	EXPECT_EQ(writeConfig(config), configStream(contOf(0x2180, contOf(0x0040, entry))));
}

TEST(PipelineMaxSceneEdits, ADefinitionIsAddedAfterTheDefinitionsAFileHas)
{
	TBytes other;
	CConfig::buildScriptClassBytes(s_OtherScriptedSuper, s_OtherScripted, otherDefinition(), other);
	const TBytes stored = configStream(contOf(0x2180, contOf(0x0040, other)));
	CConfig config;
	readConfig(config, stored);
	EXPECT_EQ(config.scriptClassCount(), 1u);
	SScriptValue definition;
	CNelMaterial::definitionOfVersion14(definition);
	std::string err;
	ASSERT_TRUE(config.addScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, err)) << err;
	EXPECT_EQ(config.scriptClassCount(), 2u);
	EXPECT_EQ(writeConfig(config), configStream(contOf(0x2180, joined(contOf(0x0040, other), contOf(0x0040, nelDefinitionEntry())))));
	// the definition the file had reads as before
	SScriptClassDef def;
	ASSERT_TRUE(config.findScriptClass(s_OtherScriptedSuper, s_OtherScripted, def, err)) << err;
	ASSERT_EQ(def.Blocks.size(), 1u);
	EXPECT_EQ(def.Blocks[0].Params[0].Name, "Reaction");
	// the definition of the file is not the last one: it is not taken out
	EXPECT_FALSE(config.removeLastScriptClass(s_OtherScriptedSuper, s_OtherScripted, err));
	ASSERT_TRUE(config.removeLastScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, err)) << err;
	EXPECT_EQ(writeConfig(config), stored);
}

TEST(PipelineMaxSceneEdits, ADefinitionIsNotAddedToADefinitionsChunkOfAnotherForm)
{
	SScriptValue definition;
	CNelMaterial::definitionOfVersion14(definition);
	std::string err;
	{
		// a leaf that holds something
		const TBytes stored = configStream(leaf(0x2180, u32(1)));
		CConfig config;
		readConfig(config, stored);
		EXPECT_FALSE(config.addScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, err));
		EXPECT_NE(err.find("neither a container nor an empty leaf"), std::string::npos) << err;
		EXPECT_EQ(writeConfig(config), stored);
	}
	{
		// no definitions chunk
		const TBytes stored = joined(leaf(0x2090, u32(0)), leaf(0x20e0, u32(7)));
		CConfig config;
		readConfig(config, stored);
		EXPECT_FALSE(config.addScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, err));
		EXPECT_NE(err.find("no chunk of the definitions"), std::string::npos) << err;
		EXPECT_EQ(writeConfig(config), stored);
	}
	{
		// a definition that is no list of blocks
		const TBytes stored = configStream(leaf(0x2180, TBytes()));
		CConfig config;
		readConfig(config, stored);
		EXPECT_FALSE(config.addScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, SScriptValue::makeInt(1), err));
		EXPECT_EQ(writeConfig(config), stored);
	}
}

TEST(PipelineMaxSceneEdits, AClassEntryIsAddedAfterTheLastAndTakenOutAgain)
{
	TBytes stored, stream;
	sceneBytes(Version9, nodeScene(refsMap(pairs(1, 1, 6, 1))), stored, stream);
	CDllDirectory dll;
	{
		const TBytes none;
		CStorageStream ds(none);
		dll.serial(ds);
		dll.parse(VersionUnknown);
	}
	CClassDirectory3 cd(&dll);
	{
		CStorageStream cs(stored);
		cd.serial(cs);
		cd.parse(VersionUnknown);
	}
	const auto write = [&cd]() {
		cd.clean();
		cd.build(VersionUnknown);
		cd.disown();
		CStorageStream out;
		cd.serial(out);
		TBytes b;
		out.swapBuffer(b);
		cd.parse(VersionUnknown);
		return b;
	};
	const uint16 count = cd.entryCount();
	EXPECT_EQ(count, 7u);
	EXPECT_EQ(write(), stored);
	uint16 index = 0;
	EXPECT_FALSE(cd.findIndex(CNelMaterial::SuperClassId, CNelMaterial::ClassId, index));
	// a class of a plugin file the file does not list is not given an entry: a save writes no list of plugin files
	{
		std::string why;
		EXPECT_FALSE(cd.canCreateIndex(&PIPELINE::MAX::BIPED::BipedSystemClassDesc, why));
		EXPECT_EQ(why, "the class '" + ucstring(PIPELINE::MAX::BIPED::BipedSystemClassDesc.displayName()).toUtf8() + "' is of the plugin file '" + ucstring(PIPELINE::MAX::BIPED::BipedSystemClassDesc.dllPluginDesc()->internalName()).toUtf8() + "', which the file does not list, and a save does not write the list of plugin files of a file");
		EXPECT_TRUE(cd.canCreateIndex(&NelMaterialClassDesc, why)) << why;
		EXPECT_EQ(cd.entryCount(), count);
	}
	// the class of a script: no dll entry (the index -2), after the class of the scene object
	EXPECT_EQ(cd.getOrCreateIndex(&NelMaterialClassDesc), count);
	EXPECT_EQ(cd.entryCount(), count + 1);
	ASSERT_TRUE(cd.findIndex(CNelMaterial::SuperClassId, CNelMaterial::ClassId, index));
	EXPECT_EQ(index, count);
	EXPECT_EQ(cd.get(index)->dllIndex(), -2);
	TBytes header;
	put32(header, 0xfffffffeu);
	put32(header, 0x64c75fecu);
	put32(header, 0x222b9eb9u);
	put32(header, 0x00000c00u);
	// as the files store the entry
	EXPECT_EQ(write(), joined(stored, cont(0x2040, { leaf(0x2060, header), leaf(0x2042, utf16("NeL Material")) })));
	// asked again, it is the entry it made
	EXPECT_EQ(cd.getOrCreateIndex(&NelMaterialClassDesc), count);
	EXPECT_EQ(cd.entryCount(), count + 1);
	// the last entry is taken out only as the entry of its class at its index
	std::string why;
	EXPECT_FALSE(cd.removeLastEntry(CStdMat2::SuperClassId, CStdMat2::ClassId, count, why));
	EXPECT_EQ(why, NLMISC::toString("the last entry of the class directory is not the one of the class %s at the index %u", CStdMat2::ClassId.toString().c_str(), (uint32)count));
	EXPECT_FALSE(cd.removeLastEntry(CNelMaterial::SuperClassId, CNelMaterial::ClassId, count - 1, why));
	EXPECT_EQ(why, NLMISC::toString("the last entry of the class directory is not the one of the class %s at the index %u", CNelMaterial::ClassId.toString().c_str(), (uint32)count - 1));
	EXPECT_EQ(cd.entryCount(), count + 1);
	ASSERT_TRUE(cd.removeLastEntry(CNelMaterial::SuperClassId, CNelMaterial::ClassId, count, why)) << why;
	EXPECT_EQ(cd.entryCount(), count);
	EXPECT_FALSE(cd.findIndex(CNelMaterial::SuperClassId, CNelMaterial::ClassId, index));
	EXPECT_EQ(write(), stored);
}

TEST(PipelineMaxSceneEdits, ObjectsAddedAreTakenOutAgain)
{
	TBytes cd, stream;
	sceneBytes(Version9, nodeScene(refsMap(pairs(1, 1, 6, 1))), cd, stream);
	{
		CMemoryScene s(cd, stream);
		CSceneClassContainer *container = s.scene().container();
		const uint32 count = container->storageObjectCount();
		std::string why;
		// two Standard materials (class 3 of the directory)
		ASSERT_TRUE(container->appendObject(3, TBytes(), why)) << why;
		ASSERT_TRUE(container->appendObject(3, TBytes(), why)) << why;
		EXPECT_EQ(container->storageObjectCount(), count + 2);
		// more than were added, or than the scene holds before its scene object
		EXPECT_FALSE(container->removeLast(count + 2, why));
		EXPECT_NE(why.find("cannot be taken out"), std::string::npos) << why;
		EXPECT_TRUE(container->removeLast(0, why));
		ASSERT_TRUE(container->removeLast(2, why)) << why;
		EXPECT_EQ(container->storageObjectCount(), count);
		EXPECT_TRUE(dynamic_cast<CSceneImpl *>(s.object(count - 1)));
		EXPECT_EQ(container->scene(), s.object(count - 1));
		uint32 index = 0;
		ASSERT_TRUE(container->findStorageIndex(container->scene(), index));
		EXPECT_EQ(index, count - 1);
		// the scene is the stored one
		EXPECT_EQ(s.write(), stream);
	}
	{
		// an object that stays uses the one added: it is not taken out, and nothing changes
		CMemoryScene s(cd, stream);
		CSceneClassContainer *container = s.scene().container();
		const uint32 count = container->storageObjectCount();
		std::string why;
		CReferenceMaker *added = dynamic_cast<CReferenceMaker *>(container->appendObject(3, TBytes(), why));
		ASSERT_TRUE(added) << why;
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(s.object(s_Node));
		ASSERT_TRUE(node);
		ASSERT_TRUE(node->setMaterial(added, why)) << why;
		EXPECT_FALSE(container->removeLast(1, why));
		EXPECT_NE(why.find("still used by the object at 5"), std::string::npos) << why;
		EXPECT_EQ(container->storageObjectCount(), count + 1);
		EXPECT_EQ(node->material(), added);
		// with its use taken back, it goes; an object that goes may use another that goes
		ASSERT_TRUE(node->setMaterial(nullptr, why)) << why;
		TBytes refs;
		{
			std::vector<sint32> one(1, (sint32)(count - 1));
			refs = refsFlat(one);
		}
		ASSERT_TRUE(container->appendObject(1, refs, why)) << why;
		ASSERT_TRUE(container->removeLast(2, why)) << why;
		EXPECT_EQ(container->storageObjectCount(), count);
	}
	{
		// a scene that is not parsed
		CDllDirectory dll;
		CClassDirectory3 directory(&dll);
		CScene scene(fullSceneClassRegistry(), &dll, &directory);
		const TBytes none;
		CStorageStream ds(none);
		dll.serial(ds);
		dll.parse(VersionUnknown);
		CStorageStream cs(cd);
		directory.serial(cs);
		directory.parse(VersionUnknown);
		CStorageStream ss(stream);
		scene.serial(ss);
		std::string why;
		EXPECT_FALSE(scene.container()->removeLast(1, why));
		EXPECT_NE(why.find("not parsed"), std::string::npos) << why;
	}
}

// ---------------------------------------------------------------------------------------------
// A parameter block and a NeL Material built as files store them, a Standard material put under a new
// NeL Material

namespace {

TBytes f32(float v)
{
	uint32 bits;
	memcpy(&bits, &v, 4);
	return u32(bits);
}

TBytes rgb(float r, float g, float b)
{
	return joined(joined(f32(r), f32(g)), f32(b));
}

/// A record as a block of a scripted object stores it: the id, the type, the ten bytes of its head, the
/// flag, the value
TBytes builtRecord(uint16 id, uint16 type, uint16 animatable, uint16 mark, uint8 flag, const TBytes &value)
{
	TBytes b;
	put16(b, id);
	put16(b, type);
	put16(b, 0);
	put16(b, animatable);
	put16(b, mark);
	put32(b, 0);
	b.push_back(flag);
	b.insert(b.end(), value.begin(), value.end());
	return leaf(0x000e, b);
}

/// The chunks that follow a reference chunk in a file of the scene version 0x200e: a zero, then the count of
/// the references with a zero mask and with the mask of those that are filled, then an empty chunk
TBytes referenceState(uint32 count, uint32 mask)
{
	return joined(leaf(0x2045, u32(0)),
	    cont(0x2047, { cont(0x2048, { leaf(0x2700, joined(u32(count), u32(0))) }), cont(0x2049, { leaf(0x2700, joined(u32(count), u32(mask))) }), leaf(0x204a, TBytes()) }));
}

SScriptParamDef paramDef(const char *name, const char *type, const char *ui = nullptr)
{
	SScriptParamDef p;
	p.Name = name;
	p.Type = type;
	p.Keywords.push_back("type");
	if (ui) p.Keywords.push_back("ui");
	return p;
}

SScriptParamDef paramDef(const char *name, const char *type, const SScriptValue &value, const char *ui = nullptr)
{
	SScriptParamDef p = paramDef(name, type);
	p.HasDefault = true;
	p.Default = value;
	p.Keywords.push_back("default");
	if (ui) p.Keywords.push_back("ui");
	return p;
}

/// A block of one parameter of each kind a record is built of
SScriptBlockDef builtBlockDef()
{
	SScriptBlockDef block;
	block.Name = "kinds";
	block.BlockId = 5;
	block.RefIndex = 6;
	block.Params.push_back(paramDef("bOn", "boolean", SScriptValue::makeBool(true), "cbOn"));
	block.Params.push_back(paramDef("iCount", "integer", SScriptValue::makeInt(3)));
	block.Params.push_back(paramDef("fBias", "float", SScriptValue::makeInt(2), "cfBias"));
	block.Params.push_back(paramDef("pAmount", "percent"));
	block.Params.push_back(paramDef("cTint", "color", SScriptValue::makeColor(255.0f, 0.0f, 51.0f)));
	block.Params.push_back(paramDef("fScale", "float", SScriptValue::makeFloat(0.25f)));
	block.Params.push_back(paramDef("tFirst", "textureMap", "mbFirst"));
	block.Params.push_back(paramDef("tSecond", "textureMap", "mbSecond"));
	return block;
}

} /* anonymous namespace */

TEST(PipelineMaxSceneEdits, ABlockIsBuiltFromItsDefinitionAsFilesStoreIt)
{
	const SScriptBlockDef block = builtBlockDef();
	std::vector<sint32> references;
	references.push_back(-1);
	references.push_back(17);
	TBytes content;
	std::string why;
	ASSERT_TRUE(CParamBlock2::buildContent(block, Version9, false, 13, 376, 1, references, content, why)) << why;
	// the references in the pairs form with their state, the empty chunk, the header (the class and the storage
	// index of the object that holds the block, the block id, the marks of the version, the number of parameters),
	// a record per parameter, the state of the block
	TBytes header;
	put32(header, 13);
	put16(header, 5);
	put16(header, 0x1500);
	put16(header, 0x2328);
	put16(header, 8);
	put32(header, 376);
	TBytes want = leaf(0x2035, joined(u32(2), joined(u32(1), u32(17))));
	want = joined(want, referenceState(2, 0x2));
	want = joined(want, leaf(0x0007, TBytes()));
	want = joined(want, leaf(0x0009, header));
	// a parameter with a default has the mark 0x82, one without 0x80; a color is stored from 0 to 1; a float whose
	// default the script wrote as an integer is a float
	want = joined(want, builtRecord(0, CParamBlock2::TYPE_BOOL, 1, 0x82, 0xc0, u32(1)));
	want = joined(want, builtRecord(1, CParamBlock2::TYPE_INT, 1, 0x82, 0xc0, u32(3)));
	want = joined(want, builtRecord(2, CParamBlock2::TYPE_FLOAT, 1, 0x82, 0xc0, f32(2.0f)));
	want = joined(want, builtRecord(3, CParamBlock2::TYPE_PCNT_FRAC, 1, 0x80, 0xc0, f32(0.0f)));
	want = joined(want, builtRecord(4, CParamBlock2::TYPE_RGBA, 1, 0x82, 0xc0, rgb(1.0f, 0.0f, 0.2f)));
	want = joined(want, builtRecord(5, CParamBlock2::TYPE_FLOAT, 1, 0x82, 0xc0, f32(0.25f)));
	want = joined(want, builtRecord(6, CParamBlock2::TYPE_TEXMAP, 0, 0x81, 0x40, TBytes()));
	want = joined(want, builtRecord(7, CParamBlock2::TYPE_TEXMAP, 0, 0x81, 0x40, TBytes()));
	want = joined(want, leaf(0x000c, joined(joined(u32(1), u32(1)), TBytes(2, (uint8)0))));
	EXPECT_EQ(content, want);

	// without a reference given, none is filled; the state of the block is the one given
	ASSERT_TRUE(CParamBlock2::buildContent(block, Version9, false, 13, 376, 0, std::vector<sint32>(), content, why)) << why;
	EXPECT_EQ(TBytes(content.begin(), content.begin() + 10), leaf(0x2035, u32(2)));
	EXPECT_EQ(TBytes(content.end() - 16, content.end()), leaf(0x000c, joined(joined(u32(1), u32(0)), TBytes(2, (uint8)0))));

	// the later version has other marks and one byte in the place of the reference state
	ASSERT_TRUE(CParamBlock2::buildContent(block, Version2010, false, 13, 376, 1, references, content, why)) << why;
	header.clear();
	put32(header, 13);
	put16(header, 5);
	put16(header, 0x2100);
	put16(header, 0x2ee0);
	put16(header, 8);
	put32(header, 376);
	TBytes head2010 = leaf(0x2035, joined(u32(2), joined(u32(1), u32(17))));
	head2010 = joined(head2010, leaf(0x204b, TBytes(1, (uint8)0x2e)));
	head2010 = joined(head2010, leaf(0x0007, TBytes()));
	head2010 = joined(head2010, leaf(0x0009, header));
	ASSERT_GE(content.size(), head2010.size());
	EXPECT_EQ(TBytes(content.begin(), content.begin() + head2010.size()), head2010);

	// with wide headers every chunk has eight bytes more: a zero where the size was, then the size in 64 bits
	TBytes wide;
	ASSERT_TRUE(CParamBlock2::buildContent(block, Version9, true, 13, 376, 1, references, wide, why)) << why;
	EXPECT_EQ(wide.size(), want.size() + 8 * 19);
	const uint8 wideStart[] = { 0x35, 0x20, 0, 0, 0, 0, 14 + 12, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0 };
	EXPECT_EQ(TBytes(wide.begin(), wide.begin() + sizeof(wideStart)), TBytes(wideStart, wideStart + sizeof(wideStart)));

	// a block without a parameter that is a reference has no reference chunk
	SScriptBlockDef plain = block;
	plain.Params.resize(6);
	ASSERT_TRUE(CParamBlock2::buildContent(plain, Version9, false, 13, 376, 1, std::vector<sint32>(), content, why)) << why;
	EXPECT_EQ(TBytes(content.begin(), content.begin() + 6), leaf(0x0007, TBytes()));

	// what the records are not built of
	EXPECT_FALSE(CParamBlock2::buildContent(block, 0x2004, false, 13, 376, 1, references, content, why));
	EXPECT_NE(why.find("this file is 0x2004"), std::string::npos) << why;
	EXPECT_TRUE(content.empty());
	EXPECT_FALSE(CParamBlock2::buildContent(block, Version9, false, 13, 376, 1, std::vector<sint32>(3, -1), content, why));
	EXPECT_NE(why.find("2 parameters that are references, and 3 references are given"), std::string::npos) << why;
	{
		SScriptBlockDef other = plain;
		other.Params[1] = paramDef("sName", "string");
		EXPECT_FALSE(CParamBlock2::buildContent(other, Version9, false, 13, 376, 1, std::vector<sint32>(), content, why));
		EXPECT_NE(why.find("parameter 'sName' of the block 'kinds' is of the type 'string', of which no record is built"), std::string::npos) << why;
		other.Params[1] = paramDef("iList", "intTab");
		EXPECT_FALSE(CParamBlock2::buildContent(other, Version9, false, 13, 376, 1, std::vector<sint32>(), content, why));
		EXPECT_NE(why.find("'intTab'"), std::string::npos) << why;
		other.Params[1] = paramDef("iCount", "integer");
		other.Params[1].Keywords.push_back("animatable");
		EXPECT_FALSE(CParamBlock2::buildContent(other, Version9, false, 13, 376, 1, std::vector<sint32>(), content, why));
		EXPECT_NE(why.find("has the keyword 'animatable'"), std::string::npos) << why;
		other.Params[1] = paramDef("bOn", "boolean", SScriptValue::makeFloat(1.0f));
		EXPECT_FALSE(CParamBlock2::buildContent(other, Version9, false, 13, 376, 1, std::vector<sint32>(), content, why));
		EXPECT_NE(why.find("a default of a kind its type 'boolean' does not take"), std::string::npos) << why;
		other.Params[1] = paramDef("tMap", "textureMap", SScriptValue::makeInt(0));
		EXPECT_FALSE(CParamBlock2::buildContent(other, Version9, false, 13, 376, 1, std::vector<sint32>(), content, why));
		EXPECT_NE(why.find("a texture with a default"), std::string::npos) << why;
	}
}

TEST(PipelineMaxSceneEdits, ANelMaterialIsBuiltAsFilesStoreIt)
{
	std::vector<sint32> references;
	references.push_back(366);
	for (sint32 b = 367; b <= 375; ++b)
		references.push_back(b);
	TBytes content;
	std::string why;
	ASSERT_TRUE(CNelMaterial::buildContent(Version9, false, references, utf16("ProbeStd"), 0x200, content, why)) << why;
	// as the modelling program stores a NeL Material: its references (the material under it, the nine blocks),
	// their state, the script version and the number of blocks, the name, the flags, and two chunks of one value
	TBytes refs;
	for (size_t i = 0; i < references.size(); ++i)
		put32(refs, (uint32)references[i]);
	TBytes want = leaf(0x2034, refs);
	want = joined(want, referenceState(10, 0x3ff));
	want = joined(want, leaf(0x0010, joined(u32(14), u32(9))));
	want = joined(want, leaf(0x4001, utf16("ProbeStd")));
	want = joined(want, leaf(0x4003, u32(0x200)));
	want = joined(want, leaf(0x4020, u32(0)));
	want = joined(want, leaf(0x4030, joined(TBytes(12, (uint8)0), f32(1.0f))));
	EXPECT_EQ(content, want);
	// the checksums the census found on every material: of the two halves of the reference state
	EXPECT_EQ(crc32Of(joined(u32(10), u32(0))), 0xf4e2c3a1u);
	EXPECT_EQ(crc32Of(joined(u32(10), u32(0x3ff))), 0x28a17b09u);

	ASSERT_TRUE(CNelMaterial::buildContent(Version2010, false, references, TBytes(), 0x208, content, why)) << why;
	want = joined(leaf(0x2034, refs), leaf(0x204b, TBytes(1, (uint8)0x2e)));
	want = joined(want, leaf(0x0010, joined(u32(14), u32(9))));
	want = joined(want, leaf(0x4001, TBytes()));
	want = joined(want, leaf(0x4003, u32(0x208)));
	want = joined(want, leaf(0x4020, u32(0)));
	want = joined(want, leaf(0x4030, joined(TBytes(12, (uint8)0), f32(1.0f))));
	EXPECT_EQ(content, want);

	EXPECT_FALSE(CNelMaterial::buildContent(0x2004, false, references, TBytes(), 0x208, content, why));
	EXPECT_NE(why.find("this file is 0x2004"), std::string::npos) << why;
}

namespace {

// The objects of the scene a Standard material is converted in
const uint32 s_CvDiffuse = 3, s_CvSpecular = 4, s_CvStandard = 11, s_CvOther = 12, s_CvMultiBlock = 13, s_CvMulti = 14, s_CvLibrary = 15, s_CvSlots = 16, s_CvNodeA = 17,
             s_CvNodeB = 18, s_CvScene = 19;

struct SConvertScene
{
	/// The Specular map is switched on
	bool SpecularOn = true;
	/// The parameter block of the Multi/Sub-Object lists the materials of its slots (an older form), and what it
	/// lists for the slot that holds the Standard material
	bool MultiTab = true;
	sint32 MultiTabSecond = (sint32)s_CvStandard;
	/// The Standard material has its base container with the flags
	bool Flags = true;
	/// What the Diffuse element of the maps tab points at
	sint32 DiffuseMap = (sint32)s_CvDiffuse;
	/// One more object that holds the Standard material: a reference target of no kind the edit changes; and
	/// whether the second node shows it as its object
	bool OtherHolder = false;
	bool OtherHolderOnNode = false;
	/// The Standard material has a name chunk
	bool Named = true;
	/// The other Standard material has the value blocks of the first (the same objects): without them its values
	/// are not read
	bool OtherValues = true;
	/// The node holds the Standard material; false: only the slot of the Multi/Sub-Object and the lists do
	bool OnNode = true;
	bool InSlot = true;
};

TBytes nodeChunksOf(const char *name, sint32 material, sint32 object = 1)
{
	TBytes parent;
	put32(parent, 0);
	put32(parent, 0);
	TBytes b = material >= 0 ? refsMap(pairs(1, object, 3, material, 6, 1)) : refsMap(pairs(1, object, 6, 1));
	b = joined(b, leaf(0x09ce, u32(0x0c)));
	b = joined(b, leaf(0x0960, parent));
	return joined(b, leaf(0x0962, utf16(name)));
}

std::vector<SObject> convertScene(const SConvertScene &c = SConvertScene())
{
	const NLMISC::CClassId blinn(0x00000038, 0x00000000), library(0x00003333, 0x00000000), slots(0x00000c80, 0x00000000);
	std::vector<SObject> o = sceneStart();
	// 3, 4: two bitmaps; 5: the Texmaps object; 6: the maps block (three slots: ambient, diffuse, specular)
	o.push_back(SObject(CBitmapTex::ClassId, CBitmapTex::SuperClassId));
	o.push_back(SObject(CBitmapTex::ClassId, CBitmapTex::SuperClassId));
	o.push_back(SObject(CTexmapContainer::ClassId, CTexmapContainer::SuperClassId, { refsFlat(texmapRefs(-1, (sint32)s_CvDiffuse, (sint32)s_CvSpecular)), leaf(0x5003, u32(0x6)) }));
	o.push_back(SObject(CParamBlock2::ClassId, CParamBlock2::SuperClassId,
	    { pb2Header(CStdMat2::BlockMaps, 2), record(0, CParamBlock2::TYPE_BOOL | CParamBlock2::TYPE_TAB_FLAG, 0x40, tab32(three(0, 1, c.SpecularOn ? 1 : 0))),
	        record(1, CParamBlock2::TYPE_TEXMAP | CParamBlock2::TYPE_TAB_FLAG, 0x40, tab32(three(-1, c.DiffuseMap, (sint32)s_CvSpecular))) }));
	// 7: the block with 2-Sided; 8: the block with the opacity; 9: the block of the shader; 10: the shader
	o.push_back(SObject(CParamBlock2::ClassId, CParamBlock2::SuperClassId, { pb2Header(CStdMat2::BlockShader, 3), record(2, CParamBlock2::TYPE_BOOL, 0x40, bool32(true)) }));
	o.push_back(SObject(CParamBlock2::ClassId, CParamBlock2::SuperClassId,
	    { pb2Header(CStdMat2::BlockExtended, 2), record(0, CParamBlock2::TYPE_INT, 0x40, u32(0)), record(1, CParamBlock2::TYPE_PCNT_FRAC, 0x40, f32(0.4f)) }));
	o.push_back(SObject(CParamBlock2::ClassId, CParamBlock2::SuperClassId,
	    { pb2Header(0, 11), record(0, CParamBlock2::TYPE_RGBA, 0x40, rgb(0.1f, 0.2f, 0.3f)), record(1, CParamBlock2::TYPE_RGBA, 0x40, rgb(0.25f, 0.5f, 0.75f)),
	        record(2, CParamBlock2::TYPE_RGBA, 0x40, rgb(0.9f, 0.9f, 0.9f)), record(6, CParamBlock2::TYPE_BOOL, 0x40, bool32(true)),
	        record(7, CParamBlock2::TYPE_PCNT_FRAC, 0x40, f32(0.6f)), record(8, CParamBlock2::TYPE_RGBA, 0x40, rgb(0.0f, 0.0f, 0.5f)),
	        record(9, CParamBlock2::TYPE_PCNT_FRAC, 0x40, f32(1.93f)), record(10, CParamBlock2::TYPE_PCNT_FRAC, 0x40, f32(0.1f)) }));
	o.push_back(SObject(blinn, 0x000010b0, { refsFlat(std::vector<sint32>(1, 9)) }));
	// 11: the Standard material; 12: another one
	{
		std::vector<sint32> refs;
		refs.push_back(-1);
		refs.push_back(5);
		refs.push_back(10);
		refs.push_back(7);
		refs.push_back(8);
		refs.push_back(6);
		std::vector<TBytes> chunks;
		chunks.push_back(refsFlat(refs));
		if (c.Flags && c.Named)
			chunks.push_back(cont(0x4000, { leaf(0x4001, utf16("Wall")), leaf(0x4003, u32(0x208)), leaf(0x4020, u32(0)), leaf(0x4030, joined(TBytes(12, (uint8)0), f32(1.0f))) }));
		else if (c.Flags)
			chunks.push_back(cont(0x4000, { leaf(0x4003, u32(0x208)), leaf(0x4020, u32(0)), leaf(0x4030, joined(TBytes(12, (uint8)0), f32(1.0f))) }));
		o.push_back(SObject(CStdMat2::ClassId, CStdMat2::SuperClassId, chunks));
	}
	{
		std::vector<TBytes> chunks;
		if (c.OtherValues)
		{
			// the shader and the two blocks of the first, no maps
			std::vector<sint32> refs(6, -1);
			refs[2] = 10;
			refs[3] = 7;
			refs[4] = 8;
			chunks.push_back(refsFlat(refs));
		}
		chunks.push_back(cont(0x4000, { leaf(0x4001, utf16("Other")), leaf(0x4003, u32(0x200)) }));
		o.push_back(SObject(CStdMat2::ClassId, CStdMat2::SuperClassId, chunks));
	}
	// 13: the block of the Multi/Sub-Object; 14: the Multi/Sub-Object, whose second slot holds the Standard material
	{
		std::vector<TBytes> block;
		block.push_back(pb2Header(0, 4));
		std::vector<sint32> listed;
		listed.push_back(c.MultiTab ? (sint32)s_CvOther : -1);
		listed.push_back(c.MultiTab ? c.MultiTabSecond : -1);
		block.push_back(record(0, CParamBlock2::TYPE_MTL | CParamBlock2::TYPE_TAB_FLAG, 0x40, tab32(listed)));
		o.push_back(SObject(CParamBlock2::ClassId, CParamBlock2::SuperClassId, block));
		std::vector<sint32> refs;
		refs.push_back((sint32)s_CvMultiBlock);
		refs.push_back((sint32)s_CvOther);
		refs.push_back(c.InSlot ? (sint32)s_CvStandard : (sint32)s_CvOther);
		o.push_back(SObject(CMultiMtl::ClassId, CMultiMtl::SuperClassId, { refsFlat(refs), leaf(0x4002, u32(2)) }));
	}
	// 15: the scene's material library; 16: the sample slots, the first of which shows the Standard material
	{
		std::vector<sint32> refs;
		refs.push_back((sint32)s_CvStandard);
		refs.push_back((sint32)s_CvMulti);
		if (c.OtherHolder) refs.push_back((sint32)s_CvStandard);
		o.push_back(SObject(c.OtherHolder ? s_Filler : library, c.OtherHolder ? CReferenceTarget::SuperClassId : 0x00000100, { refsFlat(refs), leaf(0x4110, u32(2)) }));
		std::vector<sint32> shown;
		shown.push_back(-1);
		shown.push_back((sint32)s_CvStandard);
		shown.push_back((sint32)s_CvOther);
		o.push_back(SObject(slots, 0x00000100, { refsFlat(shown) }));
	}
	// 17, 18: a node with the Standard material, a node with the Multi/Sub-Object
	o.push_back(SObject(CNodeImpl::ClassId, CNodeImpl::SuperClassId, { nodeChunksOf("BoxA", c.OnNode ? (sint32)s_CvStandard : -1) }));
	o.push_back(SObject(CNodeImpl::ClassId, CNodeImpl::SuperClassId, { nodeChunksOf("BoxB", (sint32)s_CvMulti, c.OtherHolderOnNode ? (sint32)s_CvLibrary : 1) }));
	o.push_back(sceneObject());
	return o;
}

/// A file made of the objects: the scene with its class directory, and a Config of this definitions chunk
struct CConvertFile
{
	TBytes Directory, Stream, ConfigBytes;
	std::unique_ptr<CMemoryScene> Scene;
	CConfig Config;
	CConvertFile(const SConvertScene &c = SConvertScene(), uint16 version = Version9, const TBytes &definitions = leaf(0x2180, TBytes()))
	{
		sceneBytes(version, convertScene(c), Directory, Stream);
		Scene.reset(new CMemoryScene(Directory, Stream));
		ConfigBytes = configStream(definitions);
		readConfig(Config, ConfigBytes);
	}
	CStdMat2 *standard() { return dynamic_cast<CStdMat2 *>(Scene->object(s_CvStandard)); }
	bool can(std::string &why)
	{
		CNelMaterial::SOver plan;
		return CNelMaterial::canMakeOver(&Scene->scene(), &Scene->classDirectory(), &Config, standard(), plan, why);
	}
};

float floatOf(const CNelMaterial *nel, const SScriptClassDef &def, const char *name)
{
	CParamBlock2 *pb2 = nullptr;
	uint16 id = 0;
	std::string err;
	float v = -1.0f;
	if (nel->findParam(def, name, pb2, id, err)) pb2->getFloat(id, v);
	return v;
}

} /* anonymous namespace */

TEST(PipelineMaxSceneEdits, AStandardMaterialIsPutUnderANewNelMaterialAndTakenOffAgain)
{
	CConvertFile f;
	CSceneClassContainer *container = f.Scene->scene().container();
	CClassDirectory3 &cd = f.Scene->classDirectory();
	CStdMat2 *standard = f.standard();
	ASSERT_TRUE(standard);
	const uint16 classes = cd.entryCount();
	std::string why;
	CNelMaterial::SOver plan;
	ASSERT_TRUE(CNelMaterial::canMakeOver(&f.Scene->scene(), &cd, &f.Config, standard, plan, why)) << why;
	EXPECT_EQ(plan.Nodes, 1u);
	EXPECT_EQ(plan.Slots, 1u);
	EXPECT_TRUE(plan.Library);
	EXPECT_EQ(plan.SampleSlots, 1u);
	EXPECT_TRUE(plan.AddsClassEntry);
	EXPECT_TRUE(plan.AddsDefinition);
	EXPECT_EQ(plan.FirstIndex, s_CvScene);
	EXPECT_EQ(plan.Objects, 10u);
	// the check changes nothing
	EXPECT_EQ(container->storageObjectCount(), s_CvScene + 1);
	EXPECT_EQ(cd.entryCount(), classes);
	EXPECT_EQ(f.Config.scriptClassCount(), 0u);

	CNelMaterial::SOver made;
	ASSERT_TRUE(CNelMaterial::makeOver(&f.Scene->scene(), &cd, &f.Config, standard, made, why)) << why;
	ASSERT_TRUE(made.Material);
	EXPECT_EQ(made.Standard, standard);
	EXPECT_TRUE(made.NotConstant.empty());
	EXPECT_TRUE(made.Unverified.empty());
	// ten objects before the scene object: the nine blocks, then the material; the class entry and the definition
	EXPECT_EQ(container->storageObjectCount(), s_CvScene + 11);
	EXPECT_EQ(f.Scene->object(s_CvScene + 9), made.Material);
	EXPECT_TRUE(dynamic_cast<CSceneImpl *>(f.Scene->object(s_CvScene + 10)));
	EXPECT_EQ(cd.entryCount(), classes + 1);
	EXPECT_EQ(f.Config.scriptClassCount(), 1u);
	SScriptClassDef def;
	ASSERT_TRUE(CNelMaterial::definition(f.Config, def, why)) << why;

	// the material: version 14 with its nine blocks in order, over the Standard material, with its name
	CNelMaterial *nel = made.Material;
	EXPECT_EQ(nel->scriptVersion(), 14u);
	EXPECT_EQ(nel->blockCount(), 9u);
	EXPECT_EQ(nel->delegate(), standard);
	EXPECT_EQ(nel->name(), "Wall");
	EXPECT_EQ(standard->name(), "Wall");
	ASSERT_EQ(nel->nbReferences(), 10u);
	EXPECT_TRUE(nel->checkBlocks(def, why)) << why;
	EXPECT_TRUE(nel->checkPositionalBlocks(def, 7, why)) << why;
	for (uint b = 0; b < 9; ++b)
	{
		const CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(nel->getReference(b + 1));
		ASSERT_TRUE(pb2) << b;
		EXPECT_EQ(pb2, f.Scene->object(s_CvScene + b));
		EXPECT_EQ(pb2->blockId(), b);
		EXPECT_EQ(pb2->ownerStorageIndex(), s_CvScene + 9);
		uint16 classIndex = 0;
		ASSERT_TRUE(cd.findIndex(CNelMaterial::SuperClassId, CNelMaterial::ClassId, classIndex));
		EXPECT_EQ(pb2->ownerClassIndex(), classIndex);
	}
	// its ten values are those of the Standard material
	{
		CParamBlock2 *pb2 = nullptr;
		uint16 id = 0;
		bool on = false;
		float c[3] = { 0, 0, 0 };
		ASSERT_TRUE(nel->findParam(def, "bTwoSided", pb2, id, why)) << why;
		EXPECT_TRUE(pb2->getBool(id, on) && on);
		ASSERT_TRUE(nel->findParam(def, "cDiffuse", pb2, id, why)) << why;
		ASSERT_TRUE(pb2->getColor(id, c));
		EXPECT_EQ(c[0], 0.25f);
		EXPECT_EQ(c[1], 0.5f);
		EXPECT_EQ(c[2], 0.75f);
		ASSERT_TRUE(nel->findParam(def, "cAmbient", pb2, id, why)) << why;
		ASSERT_TRUE(pb2->getColor(id, c));
		EXPECT_EQ(c[2], 0.3f);
		ASSERT_TRUE(nel->findParam(def, "cSelfIllumColor", pb2, id, why)) << why;
		ASSERT_TRUE(pb2->getColor(id, c));
		EXPECT_EQ(c[2], 0.5f);
		ASSERT_TRUE(nel->findParam(def, "bUseSelfIllumColor", pb2, id, why)) << why;
		EXPECT_TRUE(pb2->getBool(id, on) && on);
		EXPECT_EQ(floatOf(nel, def, "pOpacity"), 0.4f);
		EXPECT_EQ(floatOf(nel, def, "pSpecularLevel"), 1.93f);
		EXPECT_EQ(floatOf(nel, def, "pGlossiness"), 0.1f);
		EXPECT_EQ(floatOf(nel, def, "pSelfIllumAmount"), 0.6f);
		// every other value is the default of the script
		sint32 shader = 0;
		ASSERT_TRUE(nel->findParam(def, "iLightMapChannel", pb2, id, why)) << why;
		EXPECT_TRUE(pb2->getInt(id, shader));
		EXPECT_EQ(shader, 2);
		ASSERT_TRUE(nel->findParam(def, "bEnableSlot_1", pb2, id, why)) << why;
		EXPECT_TRUE(pb2->getBool(id, on) && !on);
		ASSERT_TRUE(nel->findParam(def, "cUserColor", pb2, id, why)) << why;
		ASSERT_TRUE(pb2->getColor(id, c));
		EXPECT_EQ(c[0], 1.0f);
		EXPECT_EQ(c[1], 0.0f);
	}
	// its first texture is the Diffuse map of the Standard material, its second the Specular map, which is on:
	// the same objects
	EXPECT_EQ(nel->texture(def, 0, why), f.Scene->object(s_CvDiffuse));
	EXPECT_EQ(nel->texture(def, 1, why), f.Scene->object(s_CvSpecular));
	EXPECT_EQ(nel->texture(def, 2, why), nullptr);

	// what held the Standard material holds the NeL Material: the node, the slot (with the element of the block
	// that lists it), the scene's material library; the sample slot shows the Standard material as before
	CNodeImpl *nodeA = dynamic_cast<CNodeImpl *>(f.Scene->object(s_CvNodeA));
	CNodeImpl *nodeB = dynamic_cast<CNodeImpl *>(f.Scene->object(s_CvNodeB));
	CMultiMtl *multi = dynamic_cast<CMultiMtl *>(f.Scene->object(s_CvMulti));
	CReferenceMaker *library = dynamic_cast<CReferenceMaker *>(f.Scene->object(s_CvLibrary));
	CReferenceMaker *slots = dynamic_cast<CReferenceMaker *>(f.Scene->object(s_CvSlots));
	ASSERT_TRUE(nodeA && nodeB && multi && library && slots);
	EXPECT_EQ(nodeA->material(), nel);
	EXPECT_EQ(nodeB->material(), multi);
	EXPECT_EQ(multi->subMaterial(0), f.Scene->object(s_CvOther));
	EXPECT_EQ(multi->subMaterial(1), nel);
	EXPECT_EQ(multi->paramsBlock()->tabReference(0, 1), nel);
	EXPECT_EQ(multi->paramsBlock()->tabReference(0, 0), f.Scene->object(s_CvOther));
	EXPECT_EQ(library->getReference(0), nel);
	EXPECT_EQ(library->getReference(1), multi);
	EXPECT_EQ(slots->getReference(1), standard);
	EXPECT_EQ(made.Nodes, 1u);
	EXPECT_EQ(made.Slots, 1u);
	EXPECT_EQ(made.SampleSlots, 1u);

	// it is under a NeL Material now: not converted again
	EXPECT_FALSE(f.can(why));
	EXPECT_NE(why.find("it is the Standard material under the NeL Material 'Wall' already"), std::string::npos) << why;

	// a second material, which only the Multi/Sub-Object holds: the file has the class and the definition now
	CStdMat2 *other = dynamic_cast<CStdMat2 *>(f.Scene->object(s_CvOther));
	CNelMaterial::SOver second;
	ASSERT_TRUE(CNelMaterial::makeOver(&f.Scene->scene(), &cd, &f.Config, other, second, why)) << why;
	EXPECT_FALSE(second.AddsClassEntry);
	EXPECT_FALSE(second.AddsDefinition);
	EXPECT_EQ(second.FirstIndex, s_CvScene + 10);
	EXPECT_EQ(multi->subMaterial(0), second.Material);
	EXPECT_EQ(second.Material->texture(def, 0, why), nullptr);
	// (its values are those of the blocks it shares with the first)
	EXPECT_TRUE(second.NotConstant.empty());
	EXPECT_EQ(floatOf(second.Material, def, "pOpacity"), 0.4f);

	// the first is not the last one added: it is not taken off before the second
	EXPECT_FALSE(CNelMaterial::takeOff(&f.Scene->scene(), &cd, &f.Config, made, why));
	EXPECT_NE(why.find("not the last object added"), std::string::npos) << why;
	EXPECT_EQ(nodeA->material(), nel);
	ASSERT_TRUE(CNelMaterial::takeOff(&f.Scene->scene(), &cd, &f.Config, second, why)) << why;
	EXPECT_EQ(multi->subMaterial(0), other);
	EXPECT_EQ(cd.entryCount(), classes + 1);
	EXPECT_EQ(f.Config.scriptClassCount(), 1u);
	ASSERT_TRUE(CNelMaterial::takeOff(&f.Scene->scene(), &cd, &f.Config, made, why)) << why;
	// everything is as the file had it: the holders, the objects, the class directory, the Config, the Scene
	EXPECT_EQ(nodeA->material(), standard);
	EXPECT_EQ(multi->subMaterial(1), standard);
	EXPECT_EQ(multi->paramsBlock()->tabReference(0, 1), standard);
	EXPECT_EQ(library->getReference(0), standard);
	EXPECT_EQ(slots->getReference(1), standard);
	EXPECT_EQ(container->storageObjectCount(), s_CvScene + 1);
	EXPECT_EQ(cd.entryCount(), classes);
	EXPECT_EQ(f.Config.scriptClassCount(), 0u);
	EXPECT_EQ(writeConfig(f.Config), f.ConfigBytes);
	EXPECT_EQ(f.Scene->write(), f.Stream);
}

TEST(PipelineMaxSceneEdits, AConvertedSceneIsWrittenAndReadAgain)
{
	SConvertScene c;
	c.SpecularOn = false;
	c.MultiTab = false;
	CConvertFile f(c);
	std::string why;
	CNelMaterial::SOver made;
	ASSERT_TRUE(CNelMaterial::makeOver(&f.Scene->scene(), &f.Scene->classDirectory(), &f.Config, f.standard(), made, why)) << why;
	SScriptClassDef def;
	ASSERT_TRUE(CNelMaterial::definition(f.Config, def, why)) << why;
	// a Specular map that is switched off is no texture of the material
	EXPECT_EQ(made.Material->texture(def, 0, why), f.Scene->object(s_CvDiffuse));
	EXPECT_EQ(made.Material->texture(def, 1, why), nullptr);
	// the block of the Multi/Sub-Object lists no material: it is not written
	CMultiMtl *multi = dynamic_cast<CMultiMtl *>(f.Scene->object(s_CvMulti));
	EXPECT_EQ(multi->subMaterial(1), made.Material);
	EXPECT_EQ(multi->paramsBlock()->tabReference(0, 1), nullptr);

	// the class directory with the entry, as files store it
	TBytes header;
	put32(header, 0xfffffffeu);
	put32(header, 0x64c75fecu);
	put32(header, 0x222b9eb9u);
	put32(header, 0x00000c00u);
	const TBytes directory = joined(f.Directory, cont(0x2040, { leaf(0x2060, header), leaf(0x2042, utf16("NeL Material")) }));
	const TBytes written = f.Scene->write();
	// every object of the file but the holders is its stored bytes: the scene is the stored one up to the
	// library, whose first reference changed
	CMemoryScene again(directory, written);
	EXPECT_EQ(again.scene().container()->storageObjectCount(), s_CvScene + 11);
	CNelMaterial *nel = dynamic_cast<CNelMaterial *>(again.object(s_CvScene + 9));
	ASSERT_TRUE(nel);
	EXPECT_EQ(nel->delegate(), again.object(s_CvStandard));
	EXPECT_EQ(nel->name(), "Wall");
	EXPECT_TRUE(nel->checkBlocks(def, why)) << why;
	EXPECT_EQ(nel->texture(def, 0, why), again.object(s_CvDiffuse));
	EXPECT_EQ(dynamic_cast<CNodeImpl *>(again.object(s_CvNodeA))->material(), nel);
	EXPECT_EQ(dynamic_cast<CMultiMtl *>(again.object(s_CvMulti))->subMaterial(1), nel);
	EXPECT_EQ(dynamic_cast<CReferenceMaker *>(again.object(s_CvLibrary))->getReference(0), nel);
	EXPECT_EQ(dynamic_cast<CReferenceMaker *>(again.object(s_CvSlots))->getReference(1), again.object(s_CvStandard));
	// the blocks and the material as their builders give them, with the values of the Standard material
	EXPECT_EQ(floatOf(nel, def, "pOpacity"), 0.4f);
	EXPECT_EQ(again.write(), written);
}

TEST(PipelineMaxSceneEdits, TheSameEditInTwoParsesOfAFile)
{
	// two parses of one file, as a program that shows a file and saves it holds them; in the second the Specular
	// map is switched off, as an edit of the first that is not written yet
	SConvertScene c;
	CConvertFile a(c);
	c.SpecularOn = false;
	CConvertFile b(c);
	std::string why, what;
	SScriptClassDef def;
	CNelMaterial::SOver first, second;
	ASSERT_TRUE(CNelMaterial::makeOver(&a.Scene->scene(), &a.Scene->classDirectory(), &a.Config, a.standard(), first, why)) << why;
	EXPECT_TRUE(first.SpecularSlot);
	EXPECT_EQ(first.StandardIndex, s_CvStandard);
	EXPECT_EQ(first.MaterialIndex, s_CvScene + 9);
	EXPECT_EQ(first.ClassIndex, a.Scene->classDirectory().entryCount() - 1);
	// as stored, the second parse makes another material: the records say which part differs
	ASSERT_TRUE(CNelMaterial::makeOver(&b.Scene->scene(), &b.Scene->classDirectory(), &b.Config, b.standard(), second, why)) << why;
	EXPECT_FALSE(second.SpecularSlot);
	EXPECT_FALSE(CNelMaterial::sameOver(first, second, what));
	EXPECT_EQ(what, "whether the Specular map is the second texture (1 and 0)");
	ASSERT_TRUE(CNelMaterial::takeOff(&b.Scene->scene(), &b.Scene->classDirectory(), &b.Config, second, why)) << why;
	// told what the first parse did, it makes the same one
	ASSERT_TRUE(CNelMaterial::makeOver(&b.Scene->scene(), &b.Scene->classDirectory(), &b.Config, b.standard(), second, why, CNelMaterial::SpecularTexture)) << why;
	EXPECT_TRUE(CNelMaterial::sameOver(first, second, what)) << what;
	ASSERT_TRUE(CNelMaterial::definition(b.Config, def, why)) << why;
	EXPECT_EQ(second.Material->texture(def, 1, why), b.Scene->object(s_CvSpecular));
	// the record of the first finds the objects of the second, which the edit is taken off with
	CNelMaterial::SOver found;
	ASSERT_TRUE(CNelMaterial::findOver(&b.Scene->scene(), first, found, why)) << why;
	EXPECT_EQ(found.Material, second.Material);
	EXPECT_EQ(found.Standard, b.standard());
	// (a record that names another Standard material finds nothing: the material is over the one it is over)
	CNelMaterial::SOver wrong = first, none;
	wrong.StandardIndex = s_CvOther;
	ASSERT_TRUE(dynamic_cast<CStdMat2 *>(b.Scene->object(s_CvOther)));
	EXPECT_FALSE(CNelMaterial::findOver(&b.Scene->scene(), wrong, none, why));
	EXPECT_EQ(none.Material, nullptr);
	ASSERT_TRUE(CNelMaterial::takeOff(&b.Scene->scene(), &b.Scene->classDirectory(), &b.Config, found, why)) << why;
	// ... and finds nothing where the edit is not made
	EXPECT_FALSE(CNelMaterial::findOver(&b.Scene->scene(), first, found, why));
	EXPECT_EQ(why, NLMISC::toString("the object at storage index %u is no NeL Material over the Standard material at storage index %u", s_CvScene + 9, s_CvStandard));
	EXPECT_EQ(found.Material, nullptr);
	// made twice and taken off twice, the scene is stored as it was
	EXPECT_EQ(b.Scene->write(), b.Stream);
	// without the map: none as told, and refused when told to take it
	ASSERT_TRUE(CNelMaterial::takeOff(&a.Scene->scene(), &a.Scene->classDirectory(), &a.Config, first, why)) << why;
	ASSERT_TRUE(CNelMaterial::makeOver(&a.Scene->scene(), &a.Scene->classDirectory(), &a.Config, a.standard(), first, why, CNelMaterial::NoSpecularTexture)) << why;
	EXPECT_FALSE(first.SpecularSlot);
	ASSERT_TRUE(CNelMaterial::definition(a.Config, def, why)) << why;
	EXPECT_EQ(first.Material->texture(def, 1, why), nullptr);
	// two records that differ in what held the material
	CNelMaterial::SOver other = first;
	other.Nodes = 2;
	EXPECT_FALSE(CNelMaterial::sameOver(first, other, what));
	EXPECT_EQ(what, "the nodes that held the material (1 and 2)");
	other = first;
	other.ClassIndex = first.ClassIndex + 1;
	EXPECT_FALSE(CNelMaterial::sameOver(first, other, what));
	EXPECT_EQ(what, NLMISC::toString("the class index of the NeL Material (%u and %u)", (uint32)first.ClassIndex, (uint32)first.ClassIndex + 1));
}

TEST(PipelineMaxSceneEdits, WhatAStandardMaterialIsNotPutUnderANelMaterialFor)
{
	std::string why;
	{
		// a scene version the edits are not made for
		CConvertFile f(SConvertScene(), 0x2004);
		EXPECT_FALSE(f.can(why));
		EXPECT_NE(why.find("this file is 0x2004"), std::string::npos) << why;
	}
	{
		// no Config
		CConvertFile f;
		CNelMaterial::SOver plan;
		EXPECT_FALSE(CNelMaterial::canMakeOver(&f.Scene->scene(), &f.Scene->classDirectory(), nullptr, f.standard(), plan, why));
		EXPECT_NE(why.find("Config stream) were not read"), std::string::npos) << why;
	}
	{
		// another definition of the script than the one a material is made of
		SScriptValue definition;
		CNelMaterial::definitionOfVersion14(definition);
		definition.Values[1].Values.pop_back();
		TBytes other;
		CConfig::buildScriptClassBytes(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition, other);
		CConvertFile f(SConvertScene(), Version9, contOf(0x2180, contOf(0x0040, other)));
		EXPECT_FALSE(f.can(why));
		EXPECT_NE(why.find("the file stores another definition of the NeL Material script"), std::string::npos) << why;
		CNelMaterial::SOver made;
		EXPECT_FALSE(CNelMaterial::makeOver(&f.Scene->scene(), &f.Scene->classDirectory(), &f.Config, f.standard(), made, why));
		EXPECT_EQ(made.Material, nullptr);
		EXPECT_EQ(writeConfig(f.Config), f.ConfigBytes);
		EXPECT_EQ(f.Scene->write(), f.Stream);
	}
	{
		// the definition the file has is the one: nothing is added to the Config
		CConvertFile f(SConvertScene(), Version9, contOf(0x2180, contOf(0x0040, nelDefinitionEntry())));
		CNelMaterial::SOver plan;
		ASSERT_TRUE(CNelMaterial::canMakeOver(&f.Scene->scene(), &f.Scene->classDirectory(), &f.Config, f.standard(), plan, why)) << why;
		EXPECT_FALSE(plan.AddsDefinition);
		EXPECT_TRUE(plan.AddsClassEntry);
	}
	{
		// a definitions chunk a definition is not added to
		CConvertFile f(SConvertScene(), Version9, leaf(0x2180, u32(1)));
		EXPECT_FALSE(f.can(why));
		EXPECT_NE(why.find("neither a container nor an empty leaf"), std::string::npos) << why;
	}
	{
		// nothing but a sample slot and the scene's list holds it
		SConvertScene c;
		c.OnNode = false;
		c.InSlot = false;
		c.MultiTabSecond = (sint32)s_CvOther;
		CConvertFile f(c);
		EXPECT_FALSE(f.can(why));
		EXPECT_NE(why.find("no node and no slot of a Multi/Sub-Object holds the material"), std::string::npos) << why;
	}
	{
		// an object of another kind holds it too
		SConvertScene c;
		c.OtherHolder = true;
		CConvertFile f(c);
		EXPECT_FALSE(f.can(why));
		EXPECT_NE(why.find("it is also used by"), std::string::npos) << why;
		EXPECT_NE(why.find("which the edit does not change"), std::string::npos) << why;
		EXPECT_EQ(why.find(" on the node"), std::string::npos) << why;
	}
	{
		// ... and named with the node it serves, which is where to look for it
		SConvertScene c;
		c.OtherHolder = true;
		c.OtherHolderOnNode = true;
		CConvertFile f(c);
		EXPECT_FALSE(f.can(why));
		const std::string end = " on the node 'BoxB', which the edit does not change";
		ASSERT_GE(why.size(), end.size()) << why;
		EXPECT_EQ(why.substr(why.size() - end.size()), end) << why;
	}
	{
		// no name to give the NeL Material
		SConvertScene c;
		c.Named = false;
		CConvertFile f(c);
		EXPECT_FALSE(f.can(why));
		EXPECT_EQ(why, "the Standard material stores no name (chunk 0x4001), which the NeL Material takes from it: give it a name in the modelling program");
	}
	{
		// a value that is neither a constant nor read from what drives it (the other material has no value blocks)
		SConvertScene c;
		c.OtherValues = false;
		CConvertFile f(c);
		CNelMaterial::SOver plan;
		EXPECT_FALSE(CNelMaterial::canMakeOver(&f.Scene->scene(), &f.Scene->classDirectory(), &f.Config, dynamic_cast<CStdMat2 *>(f.Scene->object(s_CvOther)), plan, why));
		EXPECT_EQ(why, "the value bTwoSided of the Standard material is not stored as a constant, and the library does not read what drives it: give it a value "
		               "without a controller in the modelling program");
	}
	{
		// its Diffuse map is no texture map
		SConvertScene c;
		c.DiffuseMap = 1;
		CConvertFile f(c);
		EXPECT_FALSE(f.can(why));
		EXPECT_NE(why.find("its Diffuse map is no texture map of the scene"), std::string::npos) << why;
	}
	{
		// no flags to give the new material
		SConvertScene c;
		c.Flags = false;
		CConvertFile f(c);
		EXPECT_FALSE(f.can(why));
		EXPECT_NE(why.find("stores no flags chunk"), std::string::npos) << why;
	}
	{
		// the block of the Multi/Sub-Object lists another object for the slot than the slot holds
		SConvertScene c;
		c.MultiTabSecond = (sint32)s_CvOther;
		CConvertFile f(c);
		EXPECT_FALSE(f.can(why));
		EXPECT_NE(why.find("slot 2 of the Multi/Sub-Object"), std::string::npos) << why;
		EXPECT_NE(why.find("lists another object for slot 2 than the slot holds"), std::string::npos) << why;
		// and nothing is made
		CNelMaterial::SOver made;
		EXPECT_FALSE(CNelMaterial::makeOver(&f.Scene->scene(), &f.Scene->classDirectory(), &f.Config, f.standard(), made, why));
		EXPECT_EQ(f.Scene->classDirectory().entryCount(), 20u);
		EXPECT_EQ(writeConfig(f.Config), f.ConfigBytes);
		EXPECT_EQ(f.Scene->write(), f.Stream);
	}
}

namespace {

/// Two files of the same scene in which the Standard material was put under a NeL Material, and the same change made
/// after it in both by \a change: the second is then asked to take the NeL Material off, which must refuse with
/// \a refusal and change nothing (both are then stored alike, holders, class directory and Config included)
void expectTakeOffRefused(const std::function<void(CConvertFile &, const CNelMaterial::SOver &)> &change, const std::string &refusal)
{
	CConvertFile a, b;
	std::string why;
	CNelMaterial::SOver madeA, madeB;
	ASSERT_TRUE(CNelMaterial::makeOver(&a.Scene->scene(), &a.Scene->classDirectory(), &a.Config, a.standard(), madeA, why)) << why;
	ASSERT_TRUE(CNelMaterial::makeOver(&b.Scene->scene(), &b.Scene->classDirectory(), &b.Config, b.standard(), madeB, why)) << why;
	change(a, madeA);
	change(b, madeB);
	bool asBefore = false;
	EXPECT_FALSE(CNelMaterial::takeOff(&b.Scene->scene(), &b.Scene->classDirectory(), &b.Config, madeB, why, &asBefore));
	EXPECT_EQ(why, refusal);
	EXPECT_TRUE(asBefore);
	// nothing was given back or taken out
	EXPECT_EQ(dynamic_cast<CNodeImpl *>(b.Scene->object(s_CvNodeA))->material(), madeB.Material);
	EXPECT_EQ(dynamic_cast<CMultiMtl *>(b.Scene->object(s_CvMulti))->subMaterial(1), madeB.Material);
	EXPECT_EQ(dynamic_cast<CReferenceMaker *>(b.Scene->object(s_CvLibrary))->getReference(0), madeB.Material);
	EXPECT_EQ(b.Scene->scene().container()->storageObjectCount(), a.Scene->scene().container()->storageObjectCount());
	EXPECT_EQ(b.Scene->classDirectory().entryCount(), a.Scene->classDirectory().entryCount());
	EXPECT_EQ(writeConfig(b.Config), writeConfig(a.Config));
	EXPECT_EQ(b.Scene->write(), a.Scene->write());
}

} /* anonymous namespace */

TEST(PipelineMaxSceneEdits, ATakeOffThatIsRefusedChangesNothing)
{
	// every step of taking the NeL Material off that can refuse is checked before anything is given back: a holder of a
	// kind the edit does not change (a sample slot that shows the NeL Material)
	expectTakeOffRefused(
	    [](CConvertFile &f, const CNelMaterial::SOver &made) {
		    std::string why;
		    ASSERT_TRUE(dynamic_cast<CReferenceMaker *>(f.Scene->object(s_CvSlots))->replaceReference(1, made.Material, why)) << why;
	    },
	    "a sample slot of the material editor holds the NeL Material");
	// an object that stays uses one of the blocks (the other material, in the place of one of its own blocks)
	expectTakeOffRefused(
	    [](CConvertFile &f, const CNelMaterial::SOver &made) {
		    std::string why;
		    ASSERT_TRUE(dynamic_cast<CReferenceMaker *>(f.Scene->object(s_CvOther))->replaceReference(3, dynamic_cast<CReferenceMaker *>(f.Scene->object(made.FirstIndex)), why)) << why;
	    },
	    NLMISC::toString("the object at the storage index %u is still used by the object at %u (Standard 'Other')", s_CvScene, s_CvOther));
	// the last definition of the Config is another class's
	expectTakeOffRefused(
	    [](CConvertFile &f, const CNelMaterial::SOver &) {
		    SScriptValue definition;
		    CNelMaterial::definitionOfVersion14(definition);
		    std::string why;
		    ASSERT_TRUE(f.Config.addScriptClass(CNelMaterial::SuperClassId, NLMISC::CClassId(0x12345678, 0x9abcdef0), definition, why)) << why;
	    },
	    "the last definition of a scripted class the file carries is not that of the class " + CNelMaterial::ClassId.toString());
	// the last class entry is another class's
	expectTakeOffRefused(
	    [](CConvertFile &f, const CNelMaterial::SOver &made) {
		    ASSERT_FALSE(f.Scene->classDirectory().hasIndex(made.ClassIndex + 1));
		    f.Scene->classDirectory().getOrCreateIndex(&DerivedObjectClassDesc);
		    ASSERT_TRUE(f.Scene->classDirectory().hasIndex(made.ClassIndex + 1));
	    },
	    NLMISC::toString("the last entry of the class directory is not the one of the class %s at the index %u", CNelMaterial::ClassId.toString().c_str(), 20u));
}

TEST(PipelineMaxSceneEdits, AMakeOverThatFailsSaysWhetherItTookBackWhatItMade)
{
	// a step that fails after the objects were added: what was made is taken out again, and the file is as it was
	{
		CConvertFile a, b;
		std::string why;
		CNelMaterial::SOver made;
		bool asBefore = false;
		CNelMaterial::failNextMakeOverForTests(false);
		EXPECT_FALSE(CNelMaterial::makeOver(&b.Scene->scene(), &b.Scene->classDirectory(), &b.Config, b.standard(), made, why, CNelMaterial::SpecularAsStored, &asBefore));
		EXPECT_EQ(why, "a fault made by a test after the objects were added");
		EXPECT_TRUE(asBefore);
		EXPECT_EQ(made.Material, nullptr);
		EXPECT_EQ(dynamic_cast<CNodeImpl *>(b.Scene->object(s_CvNodeA))->material(), b.standard());
		EXPECT_EQ(b.Scene->classDirectory().entryCount(), a.Scene->classDirectory().entryCount());
		EXPECT_EQ(writeConfig(b.Config), b.ConfigBytes);
		EXPECT_EQ(b.Scene->write(), b.Stream);
	}
	// and when what was made could not be taken out again, the caller is told the file is not as it was
	{
		CConvertFile f;
		std::string why;
		CNelMaterial::SOver made;
		bool asBefore = true;
		CNelMaterial::failNextMakeOverForTests(true);
		EXPECT_FALSE(CNelMaterial::makeOver(&f.Scene->scene(), &f.Scene->classDirectory(), &f.Config, f.standard(), made, why, CNelMaterial::SpecularAsStored, &asBefore));
		EXPECT_EQ(why, "a fault made by a test after the objects were added (and what was made could not be taken out again: a fault made by a test keeps it)");
		EXPECT_FALSE(asBefore);
		EXPECT_EQ(f.Scene->scene().container()->storageObjectCount(), s_CvScene + 11);
		// (the next one is not made to fail)
		CConvertFile g;
		EXPECT_TRUE(CNelMaterial::makeOver(&g.Scene->scene(), &g.Scene->classDirectory(), &g.Config, g.standard(), made, why, CNelMaterial::SpecularAsStored, &asBefore)) << why;
	}
}

TEST(PipelineMaxSceneEdits, AReferenceIsGivenAnotherObjectInPlace)
{
	CConvertFile f;
	CReferenceMaker *slots = dynamic_cast<CReferenceMaker *>(f.Scene->object(s_CvSlots));
	CReferenceMaker *other = dynamic_cast<CReferenceMaker *>(f.Scene->object(s_CvOther));
	CMultiMtl *multi = dynamic_cast<CMultiMtl *>(f.Scene->object(s_CvMulti));
	ASSERT_TRUE(slots && other && multi);
	std::string why;
	// a reference that holds nothing, or that the object does not have, is no change in place
	EXPECT_FALSE(slots->canReplaceReference(0, why));
	EXPECT_NE(why.find("holds nothing at its reference 0"), std::string::npos) << why;
	EXPECT_FALSE(slots->replaceReference(7, other, why));
	EXPECT_FALSE(slots->replaceReference(1, nullptr, why));
	EXPECT_NE(why.find("none of this scene"), std::string::npos) << why;
	ASSERT_TRUE(slots->replaceReference(1, other, why)) << why;
	EXPECT_EQ(slots->getReference(1), other);
	// a slot of the Multi/Sub-Object: the reference, and the element of its block that lists the material
	EXPECT_FALSE(multi->canSetSubMaterial(2, why));
	EXPECT_NE(why.find("has 2 slots, there is no slot 3"), std::string::npos) << why;
	ASSERT_TRUE(multi->setSubMaterial(1, other, why)) << why;
	EXPECT_EQ(multi->subMaterial(1), other);
	EXPECT_EQ(multi->paramsBlock()->tabReference(0, 1), other);
	// an object without a reference chunk (a Bitmap of the scene)
	CReferenceMaker *bitmap = dynamic_cast<CReferenceMaker *>(f.Scene->object(s_CvDiffuse));
	ASSERT_TRUE(bitmap);
	EXPECT_FALSE(bitmap->canReplaceReference(0, why));
	EXPECT_NE(why.find("stores no reference chunk"), std::string::npos) << why;
}

// ---------------------------------------------------------------------------------------------
// The Reflect/Refract texmap

namespace {

const uint32 s_RrBlock = 3, s_RrTexmap = 4;

/// A string or file name tab: one element per name, a null string where the name is NULL
TBytes stringTab(const std::vector<const char *> &names)
{
	TBytes b;
	put32(b, (uint32)names.size());
	for (size_t i = 0; i < names.size(); ++i)
	{
		b.push_back(0x40);
		if (!names[i])
		{
			put32(b, 0xffffffffu);
			continue;
		}
		const std::string s = names[i];
		put32(b, (uint32)(s.size() + 1));
		b.insert(b.end(), s.begin(), s.end());
		b.push_back(0);
	}
	return b;
}

/// A Reflect/Refract (4) and its block (3, block id blockId) of these records, as the files store them: the
/// texmap's references, an unknown chunk, its name in the material base container
std::vector<SObject> reflectRefractScene(uint16 blockId, const std::vector<TBytes> &records)
{
	std::vector<SObject> o = sceneStart();
	std::vector<TBytes> block;
	block.push_back(pb2Header(blockId, 12));
	block.insert(block.end(), records.begin(), records.end());
	block.push_back(leaf(0x000c, TBytes(10, 1)));
	o.push_back(SObject(CParamBlock2::ClassId, CParamBlock2::SuperClassId, block));
	std::vector<TBytes> texmap;
	texmap.push_back(refsFlat(std::vector<sint32>(1, (sint32)s_RrBlock)));
	texmap.push_back(leaf(0x2045, u32(0)));
	texmap.push_back(cont(0x4000, { leaf(0x4001, utf16("Map #27")), leaf(0x4003, u32(0x202)) }));
	texmap.push_back(leaf(0x1040, TBytes()));
	o.push_back(SObject(CReflectRefract::ClassId, CReflectRefract::SuperClassId, texmap));
	o.push_back(sceneObject());
	return o;
}

TBytes intRecord(uint16 id, sint32 v)
{
	return record(id, CParamBlock2::TYPE_INT, 0x40, u32((uint32)v));
}

} /* anonymous namespace */

// The Reflect/Refract texmap is read as the class of its kind: its source and its six bitmap names in the order the tab
// stores them (up, down, left, right, front, back), a name outside ASCII read as Windows-1252 and a null name as an
// empty one; the scene it is in writes the bytes it was read from, the parameters the class does not read and the
// chunks of the texmap the library does not decode included
TEST(PipelineMaxSceneEdits, AReflectRefractTexmapIsReadAndWrittenAsItIsStored)
{
	std::vector<TBytes> records;
	records.push_back(intRecord(0, 100));
	records.push_back(record(4, CParamBlock2::TYPE_FLOAT, 0x40, u32(0x43fa0000)));
	records.push_back(intRecord(5, CReflectRefract::SourceFromFile));
	records.push_back(record(10, CParamBlock2::TYPE_FILENAME | CParamBlock2::TYPE_TAB_FLAG, 0x40,
	    stringTab({ "R:\\t\\up.png", "R:\\t\\dn.png", "R:\\t\\lf.png", "R:\\t\\caf\xe9.png", nullptr, "R:\\t\\bk.png" })));
	records.push_back(record(11, CParamBlock2::TYPE_FILENAME, 0x40, u32(0xffffffffu)));
	TBytes cd, stream;
	sceneBytes(Version9, reflectRefractScene(0, records), cd, stream);
	CMemoryScene s(cd, stream);
	CReflectRefract *texmap = dynamic_cast<CReflectRefract *>(s.object(s_RrTexmap));
	ASSERT_TRUE(texmap) << "the object of class (0x250, 0) is not read as a Reflect/Refract";
	EXPECT_EQ(texmap->name(), "Map #27");
	EXPECT_EQ(texmap->paramsBlock(), s.object(s_RrBlock));
	sint32 source = -1;
	ASSERT_TRUE(texmap->source(source));
	EXPECT_EQ((sint32)CReflectRefract::SourceFromFile, source);
	std::vector<std::string> names;
	std::string why;
	ASSERT_TRUE(texmap->bitmapNames(names, why)) << why;
	ASSERT_EQ((size_t)CReflectRefract::NumFaces, names.size());
	EXPECT_EQ("R:\\t\\up.png", names[0]);
	EXPECT_EQ("R:\\t\\dn.png", names[1]);
	EXPECT_EQ("R:\\t\\lf.png", names[2]);
	EXPECT_EQ("R:\\t\\caf\xc3\xa9.png", names[3]);
	EXPECT_EQ("", names[4]);
	EXPECT_EQ("R:\\t\\bk.png", names[5]);
	EXPECT_EQ(s.write(), stream);
}

// A block that does not hold the bitmap names in the known layout gives no names, and says why: another block id, no
// parameter 10, a parameter 10 that is no tab of names, a tab that ends before its names
TEST(PipelineMaxSceneEdits, AReflectRefractWithoutTheBitmapNamesSaysWhy)
{
	const TBytes names = stringTab({ "a.png", "b.png" });
	TBytes cut = names;
	cut.resize(cut.size() - 3);
	const struct
	{
		uint16 Block;
		TBytes Record;
		const char *Words;
	} cases[] = {
		{ 1, record(10, CParamBlock2::TYPE_FILENAME | CParamBlock2::TYPE_TAB_FLAG, 0x40, names), "no parameter block of block id 0" },
		{ 0, intRecord(9, 1), "stores no parameter 10" },
		{ 0, record(10, CParamBlock2::TYPE_FILENAME, 0x40, u32(0xffffffffu)), "of type 0x9, not a tab of file names" },
		{ 0, record(10, CParamBlock2::TYPE_FILENAME | CParamBlock2::TYPE_TAB_FLAG, 0x40, cut), "ends before its 2 names" },
	};
	for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
	{
		SCOPED_TRACE(cases[c].Words);
		TBytes cd, stream;
		sceneBytes(Version9, reflectRefractScene(cases[c].Block, std::vector<TBytes>(1, cases[c].Record)), cd, stream);
		CMemoryScene s(cd, stream);
		CReflectRefract *texmap = dynamic_cast<CReflectRefract *>(s.object(s_RrTexmap));
		ASSERT_TRUE(texmap);
		std::vector<std::string> read;
		std::string why;
		EXPECT_FALSE(texmap->bitmapNames(read, why));
		EXPECT_TRUE(read.empty());
		EXPECT_NE(why.find(cases[c].Words), std::string::npos) << why;
		sint32 source;
		EXPECT_FALSE(texmap->source(source));
		EXPECT_EQ(s.write(), stream);
	}
}

/* end of file */
