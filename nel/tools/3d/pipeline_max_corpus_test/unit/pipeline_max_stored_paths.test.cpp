/**
 * \file pipeline_max_stored_paths.test.cpp
 * \brief The paths the export opens a file by as they are stored, and the textures (pipeline_max/stored_paths.h): which are
 * found in a scene, and what changes in the file when one is stored in place of another.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>

#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "../../pipeline_max/max_document.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/stored_paths.h"
#include "../../pipeline_max/tool_save_compare.h"
#include "../../pipeline_max/builtin/nel_objects.h"
#include "../../pipeline_max/builtin/node_impl.h"
#include "../../pipeline_max/builtin/param_block_2.h"
#include "../../pipeline_max/builtin/storage/app_data.h"
#include "../../pipeline_max_export_common/export_ids.h"

namespace TOOLSAVE = PIPELINE::MAX::TOOLSAVE;

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

typedef std::vector<uint8> TBytes;

// The paths of the scene the tests make: two forms of the share, a bare name
const char *const s_ShareFile = "\\\\Amiga\\3D\\Database\\SFX\\buildings\\BrazierA.ps";
const char *const s_ShareInterface = "amiga\\3d\\database\\stuff\\interface.max";
const char *const s_GraphicsFile = "R:\\graphics\\SFX\\buildings\\BrazierA.ps";
const char *const s_GraphicsInterface = "R:\\graphics\\stuff\\interface.max";

std::string scratch(const std::string &name)
{
	const std::string dir = std::string(PIPELINE_MAX_TEST_SCRATCH) + "/stored_paths/";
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

CNelParticleSystem *systemOf(CMaxDocument &doc, const std::string &name)
{
	CNodeImpl *node = findNode(doc, name);
	return node ? dynamic_cast<CNelParticleSystem *>(node->getReference(1)) : nullptr;
}

uint32 indexOf(CMaxDocument &doc, const CSceneClass *object)
{
	uint32 index = 0xffffffff;
	doc.scene()->container()->findStorageIndex(object, index);
	return index;
}

const SStoredPath *pathOf(const std::vector<SStoredPath> &paths, const CSceneClass *object)
{
	for (size_t i = 0; i < paths.size(); ++i)
		if (paths[i].Object == object) return &paths[i];
	return nullptr;
}

// The bytes of every object of a Scene stream, its header with them, in their order
std::vector<TBytes> objectsOf(const TBytes &scene)
{
	std::vector<TBytes> objects;
	size_t at = 0, end = scene.size();
	bool root = true;
	while (at < end)
	{
		uint32 size;
		memcpy(&size, &scene[at + 2], 4);
		size_t whole = size & 0x7fffffffu, header = 6;
		if (size == 0)
		{
			uint64 wide;
			memcpy(&wide, &scene[at + 6], 8);
			whole = (size_t)(wide & 0x7fffffffffffffffULL);
			header = 14;
		}
		if (!root) objects.push_back(TBytes(scene.begin() + at, scene.begin() + at + whole));
		at += root ? header : whole;
		root = false;
	}
	return objects;
}

std::set<uint32> differing(const std::vector<TBytes> &a, const std::vector<TBytes> &b)
{
	std::set<uint32> indices;
	for (size_t i = 0; i < a.size() && i < b.size(); ++i)
		if (a[i] != b[i]) indices.insert((uint32)i);
	return indices;
}

// A copy of the test scene in which the particle system ps_a stores the path of the share, with the entry that repeats it,
// ps_plain the same path without that entry, ps_noname the same path with an entry that holds another text, and the node
// col_int an interface file
void prepare(const std::string &path)
{
	CMaxDocument doc;
	std::string err, why;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
	CNelParticleSystem *a = systemOf(doc, "ps_a"), *plain = systemOf(doc, "ps_plain"), *other = systemOf(doc, "ps_noname");
	CNodeImpl *node = findNode(doc, "col_int");
	ASSERT_TRUE(a && plain && other && node);
	ASSERT_TRUE(a->setFileName(s_ShareFile, why)) << why;
	ASSERT_TRUE(plain->paramBlock()->setString(CNelParticleSystem::ParamFileName, s_ShareFile, why)) << why;
	ASSERT_FALSE(plain->existingAppData() && plain->existingAppData()->hasScriptEntry(CNelParticleSystem::InstanceShapeEntry));
	ASSERT_TRUE(other->setFileName(s_ShareFile, why)) << why;
	ASSERT_TRUE(other->appData()->setScriptText(CNelParticleSystem::InstanceShapeEntry, "other.ps"));
	ASSERT_TRUE(node->appData()->setScriptText(MeshInterfaceFileEntry, s_ShareInterface));
	ASSERT_TRUE(doc.saveCopy(path, err)) << err;
}

} /* anonymous namespace */

TEST(PipelineMaxStoredPaths, ThePathsOfTheShareAreKnownInEveryFormTheyAreStoredIn)
{
	std::string rest;
	EXPECT_TRUE(isDatabaseSharePath("\\\\Amiga\\3D\\Database\\SFX\\buildings\\BrazierA.ps", rest));
	EXPECT_EQ("SFX\\buildings\\BrazierA.ps", rest);
	EXPECT_TRUE(isDatabaseSharePath("//amiga/3d/database/SFX/Brazier.ps", rest));
	EXPECT_EQ("SFX/Brazier.ps", rest);
	EXPECT_TRUE(isDatabaseSharePath("\\amiga\\3d\\database\\stuff\\a.max", rest));
	EXPECT_EQ("stuff\\a.max", rest);
	EXPECT_TRUE(isDatabaseSharePath("amiga\\3d\\database\\stuff\\a.max", rest));
	EXPECT_EQ("stuff\\a.max", rest);
	const char *others[] = { "", "\\\\", "\\\\Amiga\\3D\\Database\\", "\\\\Amiga\\3D\\", "\\\\\\Amiga\\3D\\Database\\a.ps", "R:\\graphics\\a.ps", "W:\\database\\a.ps", "BrazierA.ps",
		"\\\\Amiga\\3D\\Databases\\a.ps", "R:\\amiga\\3d\\database\\a.ps" };
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); ++i)
		EXPECT_FALSE(isDatabaseSharePath(others[i], rest)) << others[i];
	EXPECT_EQ("R:\\graphics\\SFX\\buildings\\BrazierA.ps", graphicsFolderPath("SFX\\buildings\\BrazierA.ps"));
	EXPECT_EQ((uint32)NEL3D_APPDATA_INTERFACE_FILE, MeshInterfaceFileEntry);
}

TEST(PipelineMaxStoredPaths, ThePathsTheExportOpensAFileByAreFound)
{
	const std::string prepared = scratch("prepared.max");
	prepare(prepared);
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(prepared, err)) << err;
	std::vector<SStoredPath> paths;
	storedPaths(doc.scene(), paths);
	const char *systems[] = { "ps_a", "ps_plain", "ps_noname" };
	for (size_t i = 0; i < 3; ++i)
	{
		const SStoredPath *path = pathOf(paths, systemOf(doc, systems[i]));
		ASSERT_TRUE(path) << systems[i];
		EXPECT_EQ(SStoredPath::ParticleSystem, path->Kind);
		EXPECT_EQ(s_ShareFile, path->Path);
		EXPECT_EQ(indexOf(doc, path->Object), path->Index);
		EXPECT_EQ(std::vector<std::string>(1, systems[i]), path->Nodes);
	}
	const SStoredPath *path = pathOf(paths, findNode(doc, "col_int"));
	ASSERT_TRUE(path);
	EXPECT_EQ(SStoredPath::MeshInterface, path->Kind);
	EXPECT_EQ(s_ShareInterface, path->Path);
	EXPECT_EQ(std::vector<std::string>(1, "col_int"), path->Nodes);
	for (size_t i = 1; i < paths.size(); ++i)
		EXPECT_LT(paths[i - 1].Index, paths[i].Index);

	// a system without a file (ps_noname of the scene as it is) is not among them
	CMaxDocument plain;
	ASSERT_TRUE(plain.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
	storedPaths(plain.scene(), paths);
	EXPECT_TRUE(pathOf(paths, systemOf(plain, "ps_a")));
	EXPECT_FALSE(pathOf(paths, systemOf(plain, "ps_noname")));
	EXPECT_FALSE(pathOf(paths, findNode(plain, "col_int")));
}

TEST(PipelineMaxStoredPaths, APathIsStoredInPlaceOfAnotherAndNothingElseChanges)
{
	const std::string prepared = scratch("prepared.max"), edited = scratch("edited.max"), back = scratch("back.max");
	prepare(prepared);
	std::string err, why;
	std::set<uint32> expected;
	{
		CMaxDocument doc;
		ASSERT_TRUE(doc.load(prepared, err)) << err;
		std::vector<SStoredPath> paths;
		storedPaths(doc.scene(), paths);
		for (size_t i = 0; i < paths.size(); ++i)
		{
			std::string rest;
			if (!isDatabaseSharePath(paths[i].Path, rest)) continue;
			ASSERT_TRUE(setStoredPath(paths[i], graphicsFolderPath(rest), why)) << why;
			EXPECT_EQ(paths[i].Kind == SStoredPath::ParticleSystem ? s_GraphicsFile : s_GraphicsInterface, paths[i].Path);
		}
		CNelParticleSystem *a = systemOf(doc, "ps_a"), *plain = systemOf(doc, "ps_plain"), *other = systemOf(doc, "ps_noname");
		// the parameter of each, the entry that repeats it, and the entry of the node
		expected.insert(indexOf(doc, a));
		expected.insert(indexOf(doc, a->paramBlock()));
		expected.insert(indexOf(doc, plain->paramBlock()));
		expected.insert(indexOf(doc, other->paramBlock()));
		expected.insert(indexOf(doc, findNode(doc, "col_int")));
		std::string text;
		EXPECT_TRUE(a->fileName(text));
		EXPECT_EQ(s_GraphicsFile, text);
		EXPECT_TRUE(a->existingAppData()->getScriptText(CNelParticleSystem::InstanceShapeEntry, text));
		EXPECT_EQ(s_GraphicsFile, text);
		EXPECT_TRUE(plain->fileName(text));
		EXPECT_EQ(s_GraphicsFile, text);
		EXPECT_FALSE(plain->existingAppData() && plain->existingAppData()->hasScriptEntry(CNelParticleSystem::InstanceShapeEntry));
		EXPECT_TRUE(other->fileName(text));
		EXPECT_EQ(s_GraphicsFile, text);
		EXPECT_TRUE(other->existingAppData()->getScriptText(CNelParticleSystem::InstanceShapeEntry, text));
		EXPECT_EQ("other.ps", text);
		ASSERT_TRUE(doc.saveCopy(edited, err)) << err;
	}
	TOOLSAVE::SFileStreams read, plainSave, written;
	ASSERT_TRUE(TOOLSAVE::readFile(prepared, read, err) && TOOLSAVE::asAToolSavesIt(read, plainSave, err) && TOOLSAVE::readFile(edited, written, err)) << err;
	EXPECT_TRUE(TOOLSAVE::compare(plainSave, written, false, TOOLSAVE::AgainstToolSave, err)) << err;
	const std::vector<TBytes> was = objectsOf(*TOOLSAVE::findStream(plainSave, "Scene")), is = objectsOf(*TOOLSAVE::findStream(written, "Scene"));
	ASSERT_EQ(was.size(), is.size());
	EXPECT_EQ(expected, differing(was, is));

	// the paths stored back: every byte of the scene is the one it was, so nothing but the paths was other
	{
		CMaxDocument doc;
		ASSERT_TRUE(doc.load(edited, err)) << err;
		std::vector<SStoredPath> paths;
		storedPaths(doc.scene(), paths);
		for (size_t i = 0; i < paths.size(); ++i)
		{
			if (paths[i].Path == s_GraphicsFile)
				ASSERT_TRUE(setStoredPath(paths[i], s_ShareFile, why)) << why;
			else if (paths[i].Path == s_GraphicsInterface)
				ASSERT_TRUE(setStoredPath(paths[i], s_ShareInterface, why)) << why;
		}
		ASSERT_TRUE(doc.saveCopy(back, err)) << err;
	}
	ASSERT_TRUE(TOOLSAVE::readFile(back, written, err)) << err;
	EXPECT_TRUE(TOOLSAVE::compare(plainSave, written, true, TOOLSAVE::AgainstToolSave, err)) << err;
}

// The textures of the test scene: the path of a bitmap with its older name record, a name of a NeL Multi Bitmap, the first
// texture of a flare. Each stored by another path, then back: every byte is again the one of a tool's save of the scene
TEST(PipelineMaxStoredPaths, TheTexturesAreFoundAndStored)
{
	const std::string edited = scratch("textures.max"), back = scratch("textures_back.max");
	const struct
	{
		SStoredPath::TKind Kind;
		uint Slot;
		const char *Was, *Is;
	} cases[] = {
		{ SStoredPath::Bitmap, 0, "R:\\graphics\\test_scene\\hall_1.tga", "R:\\graphics\\other\\folder\\hall_1.png" },
		{ SStoredPath::MultiBitmap, 1, "R:\\graphics\\test_scene\\multi_c.tga", "multi_c.png" },
		{ SStoredPath::Flare, 0, "R:\\graphics\\test_scene\\flare.tga", "R:\\graphics\\f.png" },
	};
	const size_t count = sizeof(cases) / sizeof(cases[0]);
	std::string err, why;
	for (uint pass = 0; pass < 2; ++pass)
	{
		CMaxDocument doc;
		ASSERT_TRUE(doc.load(pass ? edited : std::string(PIPELINE_MAX_TEST_SCENE), err)) << err;
		std::vector<SStoredPath> textures;
		storedTextures(doc.scene(), textures);
		for (size_t c = 0; c < count; ++c)
		{
			const std::string from = pass ? cases[c].Is : cases[c].Was, to = pass ? cases[c].Was : cases[c].Is;
			uint found = 0;
			for (size_t i = 0; i < textures.size(); ++i)
			{
				if (textures[i].Path != from || textures[i].Kind != cases[c].Kind) continue;
				EXPECT_EQ(cases[c].Slot, textures[i].Slot) << from;
				EXPECT_EQ(indexOf(doc, textures[i].Object), textures[i].Index) << from;
				if (cases[c].Kind == SStoredPath::MultiBitmap)
				{
					EXPECT_FALSE(setStoredPath(textures[i], to, why));
					EXPECT_EQ("the definition of the NeL Multi Bitmap script is not read (the Config stream of the file)", why);
				}
				ASSERT_TRUE(setStoredPath(textures[i], to, why, doc.config())) << from << ": " << why;
				EXPECT_EQ(to, textures[i].Path);
				++found;
			}
			EXPECT_EQ(1u, found) << from;
		}
		ASSERT_TRUE(doc.saveCopy(pass ? back : edited, err)) << err;
	}
	TOOLSAVE::SFileStreams read, plainSave, written;
	ASSERT_TRUE(TOOLSAVE::readFile(PIPELINE_MAX_TEST_SCENE, read, err) && TOOLSAVE::asAToolSavesIt(read, plainSave, err)) << err;
	ASSERT_TRUE(TOOLSAVE::readFile(edited, written, err)) << err;
	EXPECT_TRUE(TOOLSAVE::compare(plainSave, written, false, TOOLSAVE::AgainstToolSave, err)) << err;
	// one parameter block each: of the bitmap (its path and its older name), of the multi bitmap, of the flare
	EXPECT_EQ(count, differing(objectsOf(*TOOLSAVE::findStream(plainSave, "Scene")), objectsOf(*TOOLSAVE::findStream(written, "Scene"))).size());
	ASSERT_TRUE(TOOLSAVE::readFile(back, written, err)) << err;
	EXPECT_TRUE(TOOLSAVE::compare(plainSave, written, true, TOOLSAVE::AgainstToolSave, err)) << err;
}

TEST(PipelineMaxStoredPaths, APathTheFileCannotHoldIsRefused)
{
	CMaxDocument doc;
	std::string err, why;
	ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
	std::vector<CMaxDocument::TStream> before, after;
	ASSERT_TRUE(doc.buildStreams(before, err)) << err;
	std::vector<SStoredPath> paths;
	storedPaths(doc.scene(), paths);
	const SStoredPath *found = pathOf(paths, systemOf(doc, "ps_a"));
	ASSERT_TRUE(found);
	SStoredPath path = *found;
	EXPECT_FALSE(setStoredPath(path, "", why));
	EXPECT_EQ("the path is empty", why);
	EXPECT_FALSE(setStoredPath(path, "R:\\graphics\\\xc5\x82.ps", why));
	EXPECT_EQ("the path 'R:\\graphics\\\xc5\x82.ps' has characters the file cannot hold: it stores the text in Windows-1252", why);
	path.Kind = SStoredPath::MeshInterface;
	EXPECT_FALSE(setStoredPath(path, s_GraphicsInterface, why));
	EXPECT_EQ("the object is no node with an interface file", why);
	ASSERT_TRUE(doc.buildStreams(after, err)) << err;
	EXPECT_TRUE(before == after);
}

/* end of file */
