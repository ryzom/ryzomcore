/**
 * \file pipeline_max_node_mesh.test.cpp
 * \brief A mesh given to a node in place of its object (pipeline_max/node_mesh.h, CEditableMesh), and the text form of a
 * mesh (pipeline_max_node_mesh/mesh_text.h)
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 *
 * On the test scene of the library's test folder:
 * - the content made for a new Editable Mesh is byte for byte what the modelling program stored for the meshes made in it;
 * - a node with a modifier on a primitive gets a mesh: the saved file is the tool's save of the file without an edit but
 *   for the reference of the node to its object and two objects more, and the mesh read back is the one given;
 * - what a node is not given a mesh for leaves the scene as it was, and says why and the remedy.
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
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "../../pipeline_max/class_directory_3.h"
#include "../../pipeline_max/max_document.h"
#include "../../pipeline_max/node_mesh.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/scene_class.h"
#include "../../pipeline_max/tool_save_compare.h"
#include "../../pipeline_max/builtin/control_transform.h"
#include "../../pipeline_max/builtin/derived_object.h"
#include "../../pipeline_max/builtin/node_impl.h"
#include "../../pipeline_max/builtin/storage/geom_buffers.h"
#include "../../pipeline_max/update1/editable_mesh.h"
#include "../../pipeline_max_node_mesh/mesh_text.h"

namespace TOOLSAVE = PIPELINE::MAX::TOOLSAVE;

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using PIPELINE::MAX::UPDATE1::CEditableMesh;

namespace {

typedef std::vector<uint8> TBytes;

std::string scratch(const std::string &name)
{
	const std::string dir = std::string(PIPELINE_MAX_TEST_SCRATCH) + "/node_mesh/";
	NLMISC::CFile::createDirectoryTree(dir);
	const std::string path = dir + name;
	if (NLMISC::CFile::fileExists(path)) NLMISC::CFile::deleteFile(path);
	return path;
}

CNodeImpl *findNode(CMaxDocument &doc, const std::string &name)
{
	CSceneClassContainer *container = doc.scene()->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		if (CNodeImpl *node = dynamic_cast<CNodeImpl *>(container->getByStorageIndex(i)))
			if (ucstring(node->userName()).toUtf8() == name) return node;
	return nullptr;
}

uint32 indexOf(CMaxDocument &doc, const CSceneClass *object)
{
	uint32 index = 0xffffffff;
	doc.scene()->container()->findStorageIndex(object, index);
	return index;
}

// The bytes of a chunk at a position (its header with them), and where its content begins
TBytes chunkAt(const TBytes &bytes, size_t at, size_t &content, size_t &end)
{
	uint32 size;
	memcpy(&size, &bytes[at + 2], 4);
	content = at + 6;
	size_t whole = size & 0x7fffffffu;
	if (size == 0)
	{
		uint64 wide;
		memcpy(&wide, &bytes[at + 6], 8);
		whole = (size_t)(wide & 0x7fffffffffffffffULL);
		content = at + 14;
	}
	end = at + whole;
	return TBytes(bytes.begin() + at, bytes.begin() + end);
}

// The bytes of every object of a Scene stream, its header with them, in their order
std::vector<TBytes> objectsOf(const TBytes &scene)
{
	std::vector<TBytes> objects;
	size_t content, end;
	chunkAt(scene, 0, content, end);
	for (size_t at = content; at < end;)
	{
		size_t inner, next;
		objects.push_back(chunkAt(scene, at, inner, next));
		at = next;
	}
	return objects;
}

TBytes contentOf(const TBytes &object)
{
	size_t content, end;
	chunkAt(object, 0, content, end);
	return TBytes(object.begin() + content, object.begin() + end);
}

CEditableMesh::SFace face(uint32 a, uint32 b, uint32 c, uint16 material, uint32 smoothing, uint8 edges)
{
	CEditableMesh::SFace f;
	f.V[0] = a;
	f.V[1] = b;
	f.V[2] = c;
	f.MaterialId = material;
	f.SmoothingGroups = smoothing;
	f.VisibleEdges = edges;
	return f;
}

// Five vertices and four faces: a floor in two triangles and two walls, each value of a face in another state
CEditableMesh::SMesh smallMesh()
{
	CEditableMesh::SMesh m;
	m.Verts.push_back(NLMISC::CVector(0.0f, 0.0f, -4.2247467f));
	m.Verts.push_back(NLMISC::CVector(1.25f, 0.0f, 0.1f));
	m.Verts.push_back(NLMISC::CVector(1.25f, -1.0f / 3.0f, 0.0f));
	m.Verts.push_back(NLMISC::CVector(-0.0f, 2.0f, 1.0e-20f));
	m.Verts.push_back(NLMISC::CVector(0.5f, 0.5f, 3.0f));
	m.Faces.push_back(face(0, 1, 2, 51, 0, 3));
	m.Faces.push_back(face(2, 3, 0, 51, 1, 0));
	m.Faces.push_back(face(0, 1, 4, 52, 0x80000004u, 5));
	m.Faces.push_back(face(1, 2, 4, 65535, 0xffffffffu, 7));
	return m;
}

bool sameMesh(const CEditableMesh::SMesh &a, const CEditableMesh::SMesh &b)
{
	if (a.Verts.size() != b.Verts.size() || a.Faces.size() != b.Faces.size()) return false;
	for (size_t i = 0; i < a.Verts.size(); ++i)
		if (memcmp(&a.Verts[i], &b.Verts[i], sizeof(NLMISC::CVector)) != 0) return false;
	for (size_t i = 0; i < a.Faces.size(); ++i)
	{
		const CEditableMesh::SFace &f = a.Faces[i], &g = b.Faces[i];
		if (f.V[0] != g.V[0] || f.V[1] != g.V[1] || f.V[2] != g.V[2] || f.SmoothingGroups != g.SmoothingGroups || f.MaterialId != g.MaterialId
		    || f.VisibleEdges != g.VisibleEdges)
			return false;
	}
	return true;
}

// The save of a file through the document class without an edit
void nullSave(const std::string &path)
{
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
	ASSERT_TRUE(doc.saveCopy(path, err)) << err;
}

// An edit that is refused: why holds the text, and the scene a save writes is the one of the file
void expectRefused(CMaxDocument &doc, const std::string &node, const CEditableMesh::SMesh &mesh, const std::string &text)
{
	std::vector<CMaxDocument::TStream> before, after;
	std::string err, why;
	ASSERT_TRUE(doc.buildStreams(before, err)) << err;
	CNodeImpl *n = findNode(doc, node);
	ASSERT_TRUE(n) << node;
	SNodeMeshEdit made;
	EXPECT_FALSE(setNodeMesh(doc.scene(), doc.classDirectory(), n, mesh, made, why)) << node;
	EXPECT_NE(std::string::npos, why.find(text)) << node << ": " << why;
	ASSERT_TRUE(doc.buildStreams(after, err)) << err;
	EXPECT_TRUE(before == after) << node;
}

} /* anonymous namespace */

TEST(PipelineMaxNodeMesh, ANewEditableMeshIsStoredAsTheProgramStoresOne)
{
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
	const std::vector<TBytes> objects = objectsOf(*doc.stream("Scene"));
	// meshes made in the program from nothing, without map channels and without a modifier that shows a selection
	const char *nodes[] = { "case_A_rot_scale", "case_B_world_scale", "case_B2_general_axis", "case_C_mirror", "case_D_parent", "case_D_child",
		"case_E_offset", "case_G_door_0", "case_G_door_90" };
	for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); ++i)
	{
		CNodeImpl *node = findNode(doc, nodes[i]);
		ASSERT_TRUE(node) << nodes[i];
		const CEditableMesh *object = dynamic_cast<CEditableMesh *>(node->getReference(1));
		ASSERT_TRUE(object) << nodes[i];
		CEditableMesh::SMesh mesh;
		std::string why;
		ASSERT_TRUE(object->mesh(mesh, why)) << why;
		EXPECT_EQ(8u, mesh.Verts.size());
		EXPECT_EQ(12u, mesh.Faces.size());
		// (its controller: of the class and the form a new one is given)
		CSceneClass *controller = object->getReference(0);
		ASSERT_TRUE(controller);
		EXPECT_EQ(CEditableMesh::MasterPointControllerClassId, controller->classDesc()->classId());
		EXPECT_EQ(CEditableMesh::MasterPointControllerSuperClassId, controller->classDesc()->superClassId());
		EXPECT_FALSE(controller->writeAsContainer());
		TBytes content;
		ASSERT_TRUE(CEditableMesh::buildContent(doc.sceneVersion(), object->chunksWere64Bit(), (sint32)indexOf(doc, controller), mesh, content, why)) << why;
		EXPECT_TRUE(content == contentOf(objects[indexOf(doc, object)])) << nodes[i];
	}
	// another version of the scene
	TBytes content;
	std::string why;
	EXPECT_FALSE(CEditableMesh::buildContent(Version2010, true, 0, smallMesh(), content, why));
	EXPECT_EQ("an Editable Mesh is made for files of the Scene version 0x200e, this file is 0x2012", why);
	EXPECT_TRUE(content.empty());
}

TEST(PipelineMaxNodeMesh, ANodeGetsAMeshInPlaceOfItsObjectAndNothingElseChanges)
{
	// an Unwrap UVW modifier on a Box
	const std::string name = "unwrap_box", edited = scratch("edited.max"), plain = scratch("plain.max");
	nullSave(plain);
	const CEditableMesh::SMesh mesh = smallMesh();
	SNodeMeshEdit made;
	uint32 nodeIndex = 0, wrapperIndex = 0, boxIndex = 0, count = 0;
	{
		CMaxDocument doc;
		std::string err, why;
		ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
		CNodeImpl *node = findNode(doc, name);
		ASSERT_TRUE(node);
		CDerivedObject *wrapper = dynamic_cast<CDerivedObject *>(node->getReference(1));
		ASSERT_TRUE(wrapper);
		nodeIndex = indexOf(doc, node);
		wrapperIndex = indexOf(doc, wrapper);
		boxIndex = indexOf(doc, wrapper->baseObject());
		count = doc.scene()->container()->storageObjectCount();
		ASSERT_TRUE(setNodeMesh(doc.scene(), doc.classDirectory(), node, mesh, made, why)) << why;
		EXPECT_EQ("Box", made.Object);
		ASSERT_EQ(1u, made.Modifiers.size());
		EXPECT_EQ("Unwrap UVW", made.Modifiers[0]);
		EXPECT_EQ(count - 1, made.ControllerIndex);
		EXPECT_EQ(count, made.MeshIndex);
		// the wrapper, the modifier, the box, its parameter block and what the modifier holds: a run in the file
		ASSERT_FALSE(made.Unused.empty());
		EXPECT_EQ(wrapperIndex, made.Unused.back());
		EXPECT_EQ(wrapperIndex - made.Unused.front() + 1, made.Unused.size());
		EXPECT_LT(made.Unused.front(), boxIndex);
		ASSERT_TRUE(doc.saveCopy(edited, err)) << err;
	}
	TOOLSAVE::SFileStreams a, b;
	std::string err;
	ASSERT_TRUE(TOOLSAVE::readFile(plain, a, err)) << err;
	ASSERT_TRUE(TOOLSAVE::readFile(edited, b, err)) << err;
	// every stream but the Scene as the save without an edit writes it
	EXPECT_TRUE(TOOLSAVE::compare(a, b, false, "the save without an edit", err)) << err;
	const std::vector<TBytes> was = objectsOf(*TOOLSAVE::findStream(a, "Scene")), is = objectsOf(*TOOLSAVE::findStream(b, "Scene"));
	ASSERT_EQ(count, was.size());
	ASSERT_EQ(count + 2, is.size());
	for (uint32 i = 0; i + 1 < count; ++i)
		if (i != nodeIndex) EXPECT_TRUE(was[i] == is[i]) << "object " << i;
	EXPECT_TRUE(was.back() == is.back());
	// the node: the four bytes of the index of its object
	ASSERT_EQ(was[nodeIndex].size(), is[nodeIndex].size());
	size_t first = was[nodeIndex].size(), last = 0;
	for (size_t i = 0; i < was[nodeIndex].size(); ++i)
	{
		if (was[nodeIndex][i] == is[nodeIndex][i]) continue;
		first = std::min(first, i);
		last = i;
	}
	ASSERT_LT(last - first, 4u);
	bool found = false;
	for (size_t at = first >= 3 ? first - 3 : 0; at <= first && !found; ++at)
	{
		uint32 x, y;
		memcpy(&x, &was[nodeIndex][at], 4);
		memcpy(&y, &is[nodeIndex][at], 4);
		found = x == wrapperIndex && y == made.MeshIndex;
	}
	EXPECT_TRUE(found);
	// the controller as the ones of the file are stored
	{
		CMaxDocument doc;
		ASSERT_TRUE(doc.load(edited, err)) << err;
		CNodeImpl *node = findNode(doc, name);
		ASSERT_TRUE(node);
		const CEditableMesh *object = dynamic_cast<CEditableMesh *>(node->getReference(1));
		ASSERT_TRUE(object);
		EXPECT_EQ(made.MeshIndex, indexOf(doc, object));
		EXPECT_EQ(made.ControllerIndex, indexOf(doc, object->getReference(0)));
		CEditableMesh::SMesh back;
		ASSERT_TRUE(object->mesh(back, err)) << err;
		EXPECT_TRUE(sameMesh(mesh, back));
		std::vector<STORAGE::CGeomBuffers::CMapChannelView> channels;
		object->geomBuffers()->mapChannels(channels);
		EXPECT_TRUE(channels.empty());
		const CNodeImpl *other = findNode(doc, "case_A_rot_scale");
		const uint32 controller = indexOf(doc, dynamic_cast<CReferenceMaker *>(other->getReference(1))->getReference(0));
		EXPECT_TRUE(is[controller] == is[made.ControllerIndex]);
		// and the edit can be made again, on what it made
		SNodeMeshEdit again;
		std::string why;
		ASSERT_TRUE(setNodeMesh(doc.scene(), doc.classDirectory(), node, mesh, again, why)) << why;
		EXPECT_EQ("EditableMesh", again.Object);
		EXPECT_TRUE(again.Modifiers.empty());
		ASSERT_EQ(2u, again.Unused.size());
		EXPECT_EQ(made.ControllerIndex, again.Unused[0]);
		EXPECT_EQ(made.MeshIndex, again.Unused[1]);
	}
}

TEST(PipelineMaxNodeMesh, WhatANodeIsNotGivenAMeshFor)
{
	CMaxDocument doc;
	std::string err, why;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
	const CEditableMesh::SMesh mesh = smallMesh();
	// a mesh that is none
	{
		CEditableMesh::SMesh bad;
		expectRefused(doc, "unwrap_box", bad, "the mesh has no vertices");
		bad = mesh;
		bad.Faces.clear();
		expectRefused(doc, "unwrap_box", bad, "the mesh has no faces");
		bad = mesh;
		bad.Verts[3].y = std::numeric_limits<float>::quiet_NaN();
		expectRefused(doc, "unwrap_box", bad, "a coordinate of the vertex 3 is no finite number");
		bad = mesh;
		bad.Faces[2].V[1] = 5;
		expectRefused(doc, "unwrap_box", bad, "the face 2 has the vertex 5, the mesh has 5 (0 to 4)");
		bad = mesh;
		bad.Faces[1].V[2] = 2;
		expectRefused(doc, "unwrap_box", bad, "the face 1 has a vertex twice (2, 3, 2)");
		bad = mesh;
		bad.Faces[0].VisibleEdges = 8;
		expectRefused(doc, "unwrap_box", bad, "the visible edges of the face 0 are 0x8");
	}
	// no geometry
	expectRefused(doc, "light_omni", mesh, "is no geometry");
	expectRefused(doc, "dummy_a", mesh, "is no geometry");
	// an object that works by other nodes: a skin and a morpher
	expectRefused(doc, "skin_mesh", mesh, "works by the node 'Bip01");
	expectRefused(doc, "morph_base", mesh, "works by the node 'morph_t");
	// a node of another scene
	{
		CMaxDocument other;
		ASSERT_TRUE(other.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
		SNodeMeshEdit made;
		EXPECT_FALSE(setNodeMesh(doc.scene(), doc.classDirectory(), findNode(other, "unwrap_box"), mesh, made, why));
		EXPECT_EQ("the node is none of this scene", why);
	}
	// an object two nodes show
	{
		CNodeImpl *a = findNode(doc, "case_A_rot_scale"), *b = findNode(doc, "case_C_mirror");
		CReferenceMaker *own = b->getReference(1);
		ASSERT_TRUE(b->replaceReference(1, a->getReference(1), why)) << why;
		expectRefused(doc, "case_A_rot_scale", mesh, "is also the object of the node 'case_C_mirror', which would keep the old one. Make the object of the node unique");
		a = findNode(doc, "case_A_rot_scale");
		b = findNode(doc, "case_C_mirror");
		EXPECT_EQ(a->getReference(1), b->getReference(1));
		ASSERT_TRUE(b->replaceReference(1, own, why)) << why;
	}
	// a modifier two stacks hold (the XForm of each)
	{
		CDerivedObject *a = dynamic_cast<CDerivedObject *>(findNode(doc, "case_F_xform")->getReference(1));
		CDerivedObject *b = dynamic_cast<CDerivedObject *>(findNode(doc, "pacs_box_mod")->getReference(1));
		ASSERT_TRUE(a && b);
		CReferenceMaker *own = b->getReference(0);
		ASSERT_TRUE(b->replaceReference(0, a->getReference(0), why)) << why;
		expectRefused(doc, "case_F_xform", mesh, "a modifier of the node (XForm) is used by an object of the class");
		ASSERT_TRUE(b->replaceReference(0, own, why)) << why;
	}
	// an object under the modifiers another node shows without them
	{
		CDerivedObject *a = dynamic_cast<CDerivedObject *>(findNode(doc, "case_F_xform")->getReference(1));
		CNodeImpl *b = findNode(doc, "case_C_mirror");
		CReferenceMaker *own = b->getReference(1);
		ASSERT_TRUE(b->replaceReference(1, a->getReference(1), why)) << why;
		expectRefused(doc, "case_F_xform", mesh, "the object under the modifiers of the node (EditableMesh) is used by the node 'case_C_mirror' too");
		ASSERT_TRUE(b->replaceReference(1, own, why)) << why;
	}
	// a gizmo of a modifier with keys, and with a controller the library does not read
	{
		CReferenceMaker *modifier = dynamic_cast<CDerivedObject *>(findNode(doc, "case_F_xform")->getReference(1))->getReference(0);
		CControlPRS *gizmo = dynamic_cast<CControlPRS *>(modifier->getReference(0));
		CControlPRS *moving = dynamic_cast<CControlPRS *>(findNode(doc, "anim_box")->getReference(0));
		ASSERT_TRUE(gizmo && moving);
		CReferenceMaker *own = gizmo->getReference(0);
		ASSERT_TRUE(gizmo->replaceReference(0, moving->getReference(0), why)) << why;
		expectRefused(doc, "case_F_xform", mesh, "the object of the node is animated (its Bezier Position controller has keys)");
		ASSERT_TRUE(gizmo->replaceReference(0, own, why)) << why;
		CReferenceMaker *link = findNode(doc, "dummy_link")->getReference(0);
		ASSERT_TRUE(modifier->replaceReference(0, link, why)) << why;
		expectRefused(doc, "case_F_xform", mesh, "controller of the class Link Constraint");
		ASSERT_TRUE(modifier->replaceReference(0, gizmo, why)) << why;
	}
	// the scene is the one of the file again, and takes the edits that were refused
	{
		std::vector<CMaxDocument::TStream> now;
		ASSERT_TRUE(doc.buildStreams(now, err)) << err;
		for (size_t i = 0; i < now.size(); ++i)
			if (now[i].first == "Scene") EXPECT_TRUE(now[i].second == *doc.stream("Scene"));
		SNodeMeshEdit made;
		EXPECT_TRUE(setNodeMesh(doc.scene(), doc.classDirectory(), findNode(doc, "case_F_xform"), mesh, made, why)) << why;
	}
	// a file without an Editable Mesh, and one of another version
	{
		CMaxDocument boxes;
		ASSERT_TRUE(boxes.load(PIPELINE_MAX_TEST_KEYED_50, err)) << err;
		expectRefused(boxes, "K5_nokeys", mesh, "the file holds no Editable Mesh, and so no class entry for one. Add any Editable Mesh");
		CMaxDocument old;
		ASSERT_TRUE(old.load(PIPELINE_MAX_TEST_SAMPLE, err)) << err;
		expectRefused(old, "Box02", mesh, "this file is 0x2004");
	}
}

TEST(PipelineMaxNodeMesh, TheTextOfAMeshGivesItBackToTheBit)
{
	const CEditableMesh::SMesh mesh = smallMesh();
	const std::string text = MESHTEXT::write(mesh);
	EXPECT_EQ(0u, text.find("node_mesh 1 5 4\nv 0 0 0 -4.2247467\n"));
	EXPECT_NE(std::string::npos, text.find("\nf 2 0 1 4 52 0x80000004 1 0 1\n"));
	CEditableMesh::SMesh back;
	std::string why;
	ASSERT_TRUE(MESHTEXT::read(text, back, why)) << why;
	EXPECT_TRUE(sameMesh(mesh, back));
	// comments, empty lines, tabs, the line ends of either kind, a mask in decimal digits
	ASSERT_TRUE(MESHTEXT::read("# a mesh\r\n\r\nnode_mesh\t1 3 1 # three\r\nv 0 0 0 0 # first\r\nv\t1\t1e0 0 0\nv 2 0 1.5 -2\n\n  f 0  2 1 0 7 2147483649 0 1 0", back, why)) << why;
	ASSERT_EQ(3u, back.Verts.size());
	ASSERT_EQ(1u, back.Faces.size());
	EXPECT_EQ(NLMISC::CVector(0.0f, 1.5f, -2.0f), back.Verts[2]);
	EXPECT_EQ(2u, back.Faces[0].V[0]);
	EXPECT_EQ(7u, back.Faces[0].MaterialId);
	EXPECT_EQ(0x80000001u, back.Faces[0].SmoothingGroups);
	EXPECT_EQ(2u, back.Faces[0].VisibleEdges);
}

TEST(PipelineMaxNodeMesh, ATextThatIsNoMeshSaysWhere)
{
	struct
	{
		const char *Text;
		const char *Why;
	} const cases[] = {
		{ "", "the text is empty: it begins with 'node_mesh 1 <vertices> <faces>'" },
		{ "# nothing\n", "the text is empty" },
		{ "v 0 0 0 0\n", "line 1: the text begins with 'node_mesh 1 <vertices> <faces>', this is 'v'" },
		{ "node_mesh 2 3 1\n", "line 1: the text is of the version '2' of the form, the version 1 is read" },
		{ "node_mesh 1 3 -1\n", "line 1: the number of the vertices and that of the faces are whole numbers" },
		{ "node_mesh 1 3 1\nv 0 0 0\n", "line 2: a vertex is 'v <index> <x> <y> <z>'" },
		{ "node_mesh 1 3 1\nv 0 0 0 1,5\n", "line 2: a vertex is" },
		{ "node_mesh 1 3 1\nv 0 0 0 1e39\n", "line 2: a vertex is" },
		{ "node_mesh 1 3 1\nv 0 0 0 nan\n", "line 2: a vertex is" },
		{ "node_mesh 1 3 1\nv 1 0 0 0\n", "line 2: the vertex 1 is given where the vertex 0 belongs" },
		{ "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 1 0 1 2 0 0 1 1 1\n", "line 5: the face 1 is given where the face 0 belongs" },
		{ "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 2 65536 0 1 1 1\n", "line 5: a face is 'f <index>" },
		{ "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 2 0 0x100000000 1 1 1\n", "line 5: a face is" },
		{ "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 2 0 4294967296 1 1 1\n", "line 5: a face is" },
		{ "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 2 0 0 1 2 1\n", "line 5: a face is" },
		{ "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 2 0 0 1 1\n", "line 5: a face is" },
		{ "node_mesh 1 4 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 2 0 0 1 1 1\nv 3 0 0 1\n", "line 6: a vertex after the first face" },
		{ "node_mesh 1 3 1\nvt 0 0 0 0\n", "line 2: a line is a vertex ('v') or a face ('f'), this is 'vt'" },
		{ "node_mesh 1 3 2\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 2 0 0 1 1 1\n", "the text says 3 vertices and 2 faces, and holds 3 and 1" },
		{ "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 3 0 0 1 1 1\n", "the face 0 has the vertex 3, the mesh has 3 (0 to 2)" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		CEditableMesh::SMesh mesh;
		std::string why;
		EXPECT_FALSE(MESHTEXT::read(cases[i].Text, mesh, why)) << cases[i].Text;
		EXPECT_EQ(0u, why.find(cases[i].Why)) << cases[i].Text << why;
	}
}

/* end of file */
