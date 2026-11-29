/**
 * \file ut_mtled_doc_scene.test.cpp
 * \brief The scene of a document: its node tree, the material list with the uses of each material, the
 * selection of nodes and the current material, and assigning materials to nodes, with the fake backend,
 * the repository's street.max and files of the graphics checkout (saved on copies, reloaded, exported).
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The property test over the graphics folder is disabled by default: --gtest_also_run_disabled_tests
 * --gtest_filter=*AssignProperty*, with MTLED_ASSIGN_PROPERTY set to "count=<files>;seed=<seed>"
 * (defaults 300, 1). It prints one line per file and a summary. NL_MTLED_SCENE_TIMING=1 times the scene
 * read of the largest scenes of the folder.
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

#include <QUndoStack>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/shape.h>
#include <nel/pipeline/asset_paths.h>

#include "doc/commands.h"
#include "doc/document.h"
#include "doc/session.h"

#include "doc_test_util.h"
#include "fake_backend.h"

#ifdef NL_MTLED_WITH_MAX
#include "doc/backend_max.h"
#include "../../../pipeline_max/max_document.h"
#include "../../../pipeline_max/scene.h"
#include "../../../pipeline_max/builtin/multi_mtl.h"
#include "../../../pipeline_max/builtin/node_impl.h"
#endif

using namespace NLMTL;
using namespace NLMTLDOC;
using namespace MTLEDTEST;

namespace {

// ---------------------------------------------------------------------------------------------
// The fake backend's scene

class CUTMtledDocScene : public testing::Test
{
protected:
	CUTMtledDocScene()
	    : m_Project("doc_scene")
	    , m_Fake(nullptr)
	    , m_Doc(nullptr)
	{
	}

	void SetUp() override
	{
		ASSERT_TRUE(m_Project.initSession(m_Session));
		m_Fake = new CFakeBackend();
		m_Doc = m_Session.openWithBackend(QString::fromStdString(m_Project.graphics() + "/fake.model"), std::unique_ptr<IBackend>(m_Fake));
		ASSERT_TRUE(m_Doc);
		ASSERT_TRUE(m_Doc->isLoaded()) << m_Doc->lastMessage().toStdString();
	}

	CScratchProject m_Project;
	CSession m_Session;
	CFakeBackend *m_Fake;
	CDocument *m_Doc;
};

} // namespace

TEST_F(CUTMtledDocScene, TheTree)
{
	EXPECT_EQ(9u, m_Doc->sceneNodeIds().size());
	const std::vector<TSceneNodeId> top = m_Doc->sceneTopLevel();
	ASSERT_EQ(8u, top.size());
	EXPECT_EQ((TSceneNodeId)CFakeBackend::SceneHelper, top[5]);
	const SSceneNode *helper = m_Doc->sceneNode(CFakeBackend::SceneHelper);
	ASSERT_TRUE(helper);
	EXPECT_EQ(SceneNodeHelper, helper->Kind);
	ASSERT_EQ(1u, helper->Children.size());
	EXPECT_EQ(1u, helper->Children[0]);
	EXPECT_EQ((TSceneNodeId)CFakeBackend::SceneHelper, m_Doc->sceneNode(1)->Parent);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeWood, m_Doc->sceneNode(1)->Material);
	// the view objects of a node and back
	EXPECT_EQ(1u, m_Doc->nodeOfShape(0));
	ASSERT_EQ(1u, m_Doc->nodesOfShape(4).size());
	EXPECT_EQ(5u, m_Doc->nodesOfShape(4)[0]);
	EXPECT_EQ(NoSceneNode, m_Doc->nodeOfShape(99));
	EXPECT_STREQ("helper", sceneNodeKindName(helper->Kind));
	std::vector<const char *> names = sceneExportNames(ExportShape | ExportLod | ExportInstanceGroup);
	ASSERT_EQ(3u, names.size());
	EXPECT_STREQ("instance_group", names[2]);
	// the two nodes that show one mesh: the materials of its primitives
	const SSceneNode *share = m_Doc->sceneNode(CFakeBackend::SceneShareA);
	ASSERT_EQ(2u, share->Primitives.size());
	std::vector<TNodeId> materials = share->materials();
	ASSERT_EQ(2u, materials.size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeStone, materials[1]);
	QString difference;
	EXPECT_TRUE(m_Doc->sceneEquals(*m_Doc, &difference)) << difference.toStdString();
}

TEST_F(CUTMtledDocScene, TheMaterialListAndTheUses)
{
	const std::vector<TNodeId> list = m_Doc->materialList();
	const TNodeId expected[] = { CFakeBackend::NodeWood, CFakeBackend::NodeStone, CFakeBackend::NodeGlass, CFakeBackend::NodeWater, CFakeBackend::NodeMulti,
		CFakeBackend::NodeSubA, CFakeBackend::NodeSubB, CFakeBackend::NodeStandard };
	ASSERT_EQ(sizeof(expected) / sizeof(expected[0]), list.size());
	for (size_t i = 0; i < list.size(); ++i)
		EXPECT_EQ(expected[i], list[i]) << i;
	// the entry of a sub-material is the node of the slot
	EXPECT_EQ(m_Doc->node(CFakeBackend::NodeMulti)->subSlots()[0].Child, list[5]);

	std::vector<SMaterialUse> uses = m_Doc->materialUses(CFakeBackend::NodeWood);
	ASSERT_EQ(3u, uses.size()) << "node0 and the first primitive of the mesh both shared nodes show";
	EXPECT_EQ(SMaterialUse::UseNode, uses[0].Kind);
	EXPECT_EQ(1u, uses[0].Node);
	EXPECT_EQ(-1, uses[0].Primitive);
	EXPECT_EQ(0, uses[1].Primitive);
	EXPECT_EQ("on 3 nodes", m_Doc->materialUseText(CFakeBackend::NodeWood).toStdString());
	uses = m_Doc->materialUses(CFakeBackend::NodeSubB);
	ASSERT_EQ(1u, uses.size());
	EXPECT_EQ(SMaterialUse::UseSubMaterial, uses[0].Kind);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeMulti, uses[0].Multi);
	EXPECT_EQ(1, uses[0].Position);
	EXPECT_EQ("sub-material 2 of 'Multi'", m_Doc->materialUseText(CFakeBackend::NodeSubB).toStdString());
	uses = m_Doc->materialUses(CFakeBackend::NodeStandard);
	ASSERT_EQ(2u, uses.size());
	EXPECT_EQ(SMaterialUse::UseHeld, uses[1].Kind);
	EXPECT_EQ("the fake material editor", uses[1].Holder.toStdString());
	EXPECT_EQ("on 'node5'", m_Doc->materialUseText(CFakeBackend::NodeStandard).toStdString());
	EXPECT_TRUE(m_Doc->materialUses(NoNode).empty());
}

TEST_F(CUTMtledDocScene, SelectionAndTheCurrentMaterial)
{
	int selection = 0, current = 0;
	QObject::connect(m_Doc, &CDocument::selectionChanged, [&selection]() { ++selection; });
	QObject::connect(m_Doc, &CDocument::currentMaterialChanged, [&current](TNodeId) { ++current; });
	EXPECT_EQ(NoNode, m_Doc->currentMaterial());
	m_Doc->selectNodes(std::vector<TSceneNodeId>(1, 2));
	EXPECT_EQ(1, selection);
	EXPECT_EQ(1, current);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeStone, m_Doc->currentMaterial());
	EXPECT_TRUE(m_Doc->isSelected(2));
	// the same selection again: nothing changes
	m_Doc->selectNodes(std::vector<TSceneNodeId>(1, 2));
	EXPECT_EQ(1, selection);
	EXPECT_EQ(1, current);
	// a pick on a face of the Multi/Sub-Object node: the node and the sub-material of the face
	m_Doc->selectNodes(std::vector<TSceneNodeId>(1, 5), CFakeBackend::NodeSubB);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeSubB, m_Doc->currentMaterial());
	// a node without a material keeps the current one; unknown ids are left out
	std::vector<TSceneNodeId> nodes;
	nodes.push_back(CFakeBackend::SceneHelper);
	nodes.push_back(77);
	nodes.push_back(CFakeBackend::SceneHelper);
	m_Doc->selectNodes(nodes);
	ASSERT_EQ(1u, m_Doc->selectedNodes().size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeSubB, m_Doc->currentMaterial());
	// several nodes: the material of the first that has one
	nodes.push_back(3);
	m_Doc->selectNodes(nodes);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeGlass, m_Doc->currentMaterial());
	m_Doc->selectNodes(std::vector<TSceneNodeId>());
	EXPECT_TRUE(m_Doc->selectedNodes().empty());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeGlass, m_Doc->currentMaterial());
	m_Doc->setCurrentMaterial(CFakeBackend::NodeWater);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeWater, m_Doc->currentMaterial());
	m_Doc->setCurrentMaterial(999);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeWater, m_Doc->currentMaterial()) << "an unknown material is not current";
	// the selection is not an edit
	EXPECT_FALSE(m_Doc->isDirty());
	EXPECT_EQ(0, m_Doc->undoStack()->count());
	// a revert starts without a selection
	m_Doc->selectNodes(std::vector<TSceneNodeId>(1, 2));
	QString error;
	ASSERT_TRUE(m_Doc->revert(&error)) << error.toStdString();
	EXPECT_TRUE(m_Doc->selectedNodes().empty());
	EXPECT_EQ(NoNode, m_Doc->currentMaterial());
}

TEST_F(CUTMtledDocScene, AssignAndUndo)
{
	std::vector<SMaterialChange> changes;
	QObject::connect(m_Doc, &CDocument::materialChanged, [&changes](const SMaterialChange &c) { changes.push_back(c); });
	int assigned = 0;
	QObject::connect(m_Doc, &CDocument::assignmentChanged, [&assigned](const QList<quint32> &) { ++assigned; });
	QString error;
	ASSERT_TRUE(m_Doc->assignMaterial(std::vector<TSceneNodeId>(1, 1), CFakeBackend::NodeGlass, -1, &error)) << error.toStdString();
	EXPECT_EQ("Assign 'Glass' to 'node0'", m_Doc->undoStack()->undoText().toStdString());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeGlass, m_Doc->sceneNode(1)->Material);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeWood, m_Doc->loadedSceneNode(1)->Material);
	EXPECT_TRUE(m_Doc->isDirty());
	EXPECT_EQ(1, assigned);
	// the old and the new material changed their uses
	ASSERT_EQ(2u, changes.size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeWood, changes[0].Node);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeGlass, changes[1].Node);
	EXPECT_TRUE((changes[0].Rebuild & RebuildShape) != 0);
	// the shape of the node is built again with it
	EXPECT_TRUE(m_Doc->rebuildPending());
	ASSERT_TRUE(m_Doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_EQ(1u, m_Fake->LastRebuildSceneNodes.size());
	EXPECT_EQ(1u, m_Fake->LastRebuildSceneNodes[0]);
	ASSERT_EQ(1u, m_Doc->shapes()[0].Materials.size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeGlass, m_Doc->shapes()[0].Materials[0]);
	std::vector<SMaterialAssignment> since = m_Doc->assignmentsSinceLoad();
	ASSERT_EQ(1u, since.size());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeGlass, since[0].Material);
	// the same material again is no command
	ASSERT_TRUE(m_Doc->assignMaterial(std::vector<TSceneNodeId>(1, 1), CFakeBackend::NodeGlass, -1, &error));
	EXPECT_EQ(1, m_Doc->undoStack()->count());
	// several nodes, one command; taking the material away
	std::vector<TSceneNodeId> two;
	two.push_back(2);
	two.push_back(3);
	ASSERT_TRUE(m_Doc->assignMaterial(two, CFakeBackend::NodeMulti, -1, &error)) << error.toStdString();
	EXPECT_EQ("Assign 'Multi' to 2 nodes", m_Doc->undoStack()->undoText().toStdString());
	ASSERT_TRUE(m_Doc->assignMaterial(std::vector<TSceneNodeId>(1, 4), NoNode, -1, &error)) << error.toStdString();
	EXPECT_EQ("Remove the material of 'node3'", m_Doc->undoStack()->undoText().toStdString());
	ASSERT_TRUE(m_Doc->flushRebuild(&error));
	EXPECT_EQ(2u, m_Doc->shapes()[2].Materials.size()) << "the Multi/Sub-Object's slots";
	EXPECT_EQ("on 3 nodes", m_Doc->materialUseText(CFakeBackend::NodeMulti).toStdString());
	// undo all: as loaded
	while (m_Doc->undoStack()->canUndo())
		m_Doc->undoStack()->undo();
	EXPECT_FALSE(m_Doc->isDirty());
	EXPECT_TRUE(m_Doc->assignmentsSinceLoad().empty());
	for (TSceneNodeId id : m_Doc->sceneNodeIds())
	{
		QString difference;
		EXPECT_TRUE(m_Doc->sceneNode(id)->sameContent(*m_Doc->loadedSceneNode(id), &difference)) << difference.toStdString();
	}
	m_Doc->undoStack()->redo();
	EXPECT_EQ((TNodeId)CFakeBackend::NodeGlass, m_Doc->sceneNode(1)->Material);
}

TEST_F(CUTMtledDocScene, RefusalsAndSharedMeshes)
{
	QString error;
	// the backend's refusal, with its reason, and nothing assigned
	EXPECT_FALSE(m_Doc->canAssignMaterial(1, -1, CFakeBackend::NodeStandard, &error));
	EXPECT_EQ("the fake file does not take the Standard material on node0", error.toStdString());
	std::vector<TSceneNodeId> both;
	both.push_back(2);
	both.push_back(1);
	EXPECT_FALSE(m_Doc->assignMaterial(both, CFakeBackend::NodeStandard, -1, &error));
	EXPECT_EQ("'node0': the fake file does not take the Standard material on node0", error.toStdString());
	EXPECT_EQ(0, m_Doc->undoStack()->count());
	// a node without a surface, an unknown node, an unknown material, a primitive of a node without them
	EXPECT_FALSE(m_Doc->canAssignMaterial(CFakeBackend::SceneHelper, -1, CFakeBackend::NodeWood, &error));
	EXPECT_EQ("'Helper' is a helper: it has no surface to take a material.", error.toStdString());
	EXPECT_FALSE(m_Doc->canAssignMaterial(55, -1, CFakeBackend::NodeWood, &error));
	EXPECT_FALSE(m_Doc->canAssignMaterial(1, -1, 99, &error));
	EXPECT_FALSE(m_Doc->canAssignMaterial(1, 0, CFakeBackend::NodeWood, &error));
	EXPECT_FALSE(m_Doc->canAssignMaterial(CFakeBackend::SceneShareA, 2, CFakeBackend::NodeWood, &error));
	// a primitive of a shared mesh: both nodes take it, the command says so
	ASSERT_TRUE(m_Doc->assignMaterial(std::vector<TSceneNodeId>(1, CFakeBackend::SceneShareA), CFakeBackend::NodeGlass, 1, &error)) << error.toStdString();
	EXPECT_EQ("Assign 'Glass' to primitive 1 of 'shareA' (the mesh is shared: 'shareB' takes it too)", m_Doc->undoStack()->undoText().toStdString());
	EXPECT_EQ((TNodeId)CFakeBackend::NodeGlass, m_Doc->sceneNode(CFakeBackend::SceneShareB)->Primitives[1].Material);
	EXPECT_EQ((TNodeId)CFakeBackend::NodeWood, m_Doc->sceneNode(CFakeBackend::SceneShareB)->Primitives[0].Material);
	// a whole node: every primitive
	ASSERT_TRUE(m_Doc->assignMaterial(std::vector<TSceneNodeId>(1, CFakeBackend::SceneShareB), CFakeBackend::NodeWater, -1, &error)) << error.toStdString();
	for (size_t p = 0; p < 2; ++p)
		EXPECT_EQ((TNodeId)CFakeBackend::NodeWater, m_Doc->sceneNode(CFakeBackend::SceneShareA)->Primitives[p].Material);
	EXPECT_EQ(4u, m_Doc->assignmentsSinceLoad().size());
	m_Doc->undoStack()->undo();
	EXPECT_EQ((TNodeId)CFakeBackend::NodeGlass, m_Doc->sceneNode(CFakeBackend::SceneShareA)->Primitives[1].Material);
	// a read-only document takes none
	QString reason;
	m_Doc->undoStack()->undo();
	EXPECT_TRUE(m_Doc->canAssignMaterial(1, -1, CFakeBackend::NodeGlass, &reason)) << reason.toStdString();
}

// ---------------------------------------------------------------------------------------------
// .max files

#ifdef NL_MTLED_WITH_MAX

namespace {

const std::string s_Street = std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";

#define SCENE_MULTI_SUB "stuff/fyros/decors/constructions/work/fy_acc_jukeboxbar_a.max"
#define SCENE_STATIC "stuff/tryker/decors/constructions/tr_coffre.max"
#define SCENE_NESTED "stuff/generique/agents/actors/visages/wip/ge_hom_casque04.max"
#define SCENE_CHARACTER "stuff/matis/agents/actors/female/ma_hof_caster01.max"

std::vector<uint8> bytesOf(const std::string &path)
{
	std::vector<uint8> b;
	std::string err;
	PIPELINE::MAX::readFileBytes(path, b, err);
	return b;
}

bool copyTo(const std::string &src, const std::string &dst)
{
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(dst));
	if (NLMISC::CFile::fileExists(dst)) NLMISC::CFile::deleteFile(dst);
	if (NLMISC::CFile::fileExists(dst + ".bak")) NLMISC::CFile::deleteFile(dst + ".bak");
	return NLMISC::CFile::copyFile(dst, src);
}

void removeCopy(const std::string &copy)
{
	if (NLMISC::CFile::fileExists(copy)) NLMISC::CFile::deleteFile(copy);
	if (NLMISC::CFile::fileExists(copy + ".bak")) NLMISC::CFile::deleteFile(copy + ".bak");
}

NLMISC::CSmartPtr<NL3D::IShape> loadShape(const std::string &bytes)
{
	NLMISC::CMemStream s(true);
	s.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
	NL3D::CShapeStream stream;
	try
	{
		stream.serial(s);
	}
	catch (const NLMISC::EStream &)
	{
		return NLMISC::CSmartPtr<NL3D::IShape>();
	}
	return NLMISC::CSmartPtr<NL3D::IShape>(stream.getShapePointer());
}

CMaxBackend *maxBackend(CDocument *doc)
{
	return doc ? dynamic_cast<CMaxBackend *>(doc->backend()) : nullptr;
}

/// The tree of a document is consistent: parents and children agree, the top is the nodes without a
/// parent, every shape has a node, the materials of the nodes are materials of the document.
void expectConsistentScene(const CDocument &doc)
{
	const std::vector<TSceneNodeId> ids = doc.sceneNodeIds();
	std::set<TSceneNodeId> top(doc.sceneTopLevel().begin(), doc.sceneTopLevel().end());
	for (TSceneNodeId id : ids)
	{
		const SSceneNode *n = doc.sceneNode(id);
		ASSERT_TRUE(n);
		EXPECT_EQ(id, n->Id);
		if (n->Parent == NoSceneNode)
		{
			EXPECT_TRUE(top.count(id)) << toUtf8(n->Name);
		}
		else
		{
			const SSceneNode *p = doc.sceneNode(n->Parent);
			ASSERT_TRUE(p) << toUtf8(n->Name);
			EXPECT_TRUE(std::find(p->Children.begin(), p->Children.end(), id) != p->Children.end()) << toUtf8(n->Name);
		}
		for (TSceneNodeId child : n->Children)
			EXPECT_EQ(id, doc.sceneNode(child)->Parent);
		for (TNodeId m : n->materials())
			EXPECT_TRUE(doc.node(m)) << toUtf8(n->Name);
		for (int s : n->Shapes)
			EXPECT_TRUE(s >= 0 && s < (int)doc.shapes().size());
		if (!n->TakesMaterial)
			EXPECT_FALSE(n->MaterialUnavailable.isEmpty()) << toUtf8(n->Name);
	}
	for (size_t s = 0; s < doc.shapes().size(); ++s)
		EXPECT_NE(NoSceneNode, doc.nodeOfShape((int)s)) << "shape " << s << " " << toUtf8(doc.shapes()[s].Name);
	// every material of the document is listed once
	const std::vector<TNodeId> list = doc.materialList();
	std::set<TNodeId> listed(list.begin(), list.end());
	EXPECT_EQ(list.size(), listed.size());
	EXPECT_EQ(doc.nodeIds().size(), list.size());
}

class CUTMtledDocSceneMax : public testing::Test
{
protected:
	CUTMtledDocSceneMax()
	    : m_Scratch("doc_scene_max")
	{
	}

	void SetUp() override
	{
		m_Graphics = graphicsDir();
		if (!m_Graphics.empty())
			m_Root = NLPIPELINE::CAssetPaths::findProjectRoot(m_Graphics);
	}

	bool init(CSession &session)
	{
		session.setProbing(false);
		QString error;
		bool ok = session.init(QString::fromStdString(m_Root), QString::fromStdString(m_Graphics), &error);
		EXPECT_TRUE(ok) << error.toStdString();
		return ok;
	}

	CDocument *openCopy(CSession &session, const std::string &source, std::string &copy, const std::string &prefix = std::string())
	{
		copy = m_Scratch.dir() + "files/" + prefix + NLMISC::CFile::getFilename(source);
		if (!copyTo(source, copy))
		{
			ADD_FAILURE() << "cannot copy " << source;
			return nullptr;
		}
		CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
		EXPECT_TRUE(doc && doc->isLoaded()) << source << ": " << (doc ? doc->lastMessage().toStdString() : std::string());
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	/// The saved file in a session of its own: the materials, the scene and the uses of the document
	bool reloadEquals(CDocument *doc, std::string &difference)
	{
		CSession other;
		init(other);
		CDocument *reloaded = other.open(doc->path(), OpenBlocking);
		if (!reloaded || !reloaded->isLoaded())
		{
			difference = "the saved file does not load";
			return false;
		}
		QString why;
		bool same = reloaded->contentEquals(*doc, &why) && reloaded->sceneEquals(*doc, &why);
		for (size_t i = 0; same && i < doc->materialList().size(); ++i)
		{
			const TNodeId id = doc->materialList()[i];
			if (reloaded->materialUseText(id) != doc->materialUseText(id))
			{
				same = false;
				why = QString("the uses of material %1 differ: '%2' / '%3'").arg(id).arg(reloaded->materialUseText(id), doc->materialUseText(id));
			}
		}
		difference = toUtf8(why);
		other.close(reloaded);
		return same;
	}

	std::string m_Graphics;
	std::string m_Root;
	NLUTPIPELINE::CScratchDir m_Scratch;
};

} // namespace

TEST_F(CUTMtledDocSceneMax, StreetTheTreeAndAnAssignment)
{
	CScratchProject project("doc_scene_street");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	const std::string copy = project.scratch().dir() + "street.max";
	ASSERT_TRUE(copyTo(s_Street, copy));
	const std::vector<uint8> original = bytesOf(copy);
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	expectConsistentScene(*doc);
	std::cout << "street.max: " << doc->sceneNodeIds().size() << " nodes, " << doc->sceneTopLevel().size() << " at the top, " << doc->materialList().size()
	          << " materials, " << doc->shapes().size() << " shapes" << std::endl;
	ASSERT_FALSE(doc->sceneNodeIds().empty());
	// the materials no node uses: the sample slots of the material editor
	TNodeId held = NoNode;
	for (TNodeId id : doc->materialList())
	{
		const std::vector<SMaterialUse> uses = doc->materialUses(id);
		bool onNode = false;
		for (const SMaterialUse &u : uses)
			onNode = onNode || u.Kind != SMaterialUse::UseHeld;
		if (!onNode && held == NoNode)
			held = id;
	}
	ASSERT_NE(NoNode, held) << "street.max holds materials in the material editor's sample slots";
	std::cout << "  material " << held << " '" << toUtf8(doc->node(held)->name()) << "': " << toUtf8(doc->materialUseText(held)) << std::endl;
	EXPECT_TRUE(doc->materialUseText(held).startsWith("not on a node: held by the material editor's sample slots"));
	// a material's id is its storage index + 1
	uint32 index;
	ASSERT_TRUE(maxBackend(doc)->storageIndex(held, index));
	EXPECT_EQ(held, (TNodeId)index + 1);

	// a file of Scene version 0x2004 (Max 3) saves as it was loaded: its nodes take no material
	TSceneNodeId mesh = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Kind == SceneNodeMesh && !doc->sceneNode(id)->Shapes.empty() && mesh == NoSceneNode)
			mesh = id;
	ASSERT_NE(NoSceneNode, mesh);
	QString error;
	EXPECT_FALSE(doc->canAssignMaterial(mesh, -1, held, &error));
	EXPECT_TRUE(error.contains("0x2004")) << error.toStdString();
	EXPECT_FALSE(doc->assignMaterial(std::vector<TSceneNodeId>(1, mesh), held, -1, &error));
	EXPECT_EQ(0, doc->undoStack()->count());
	EXPECT_TRUE(bytesOf(copy) == original);
	// a light, a helper take none; a primitive is not a part of a .max node
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *n = doc->sceneNode(id);
		if (n->Kind == SceneNodeLight || n->Kind == SceneNodeHelper || n->Kind == SceneNodeCamera)
		{
			EXPECT_FALSE(n->TakesMaterial);
			EXPECT_FALSE(doc->canAssignMaterial(id, -1, held, &error));
			EXPECT_FALSE(error.isEmpty());
		}
	}
}

namespace {

/// A material of the document that a node can take, other than the one it has: one of the top level when
/// prefer is set, else the first held one, else any.
TNodeId otherMaterial(CDocument *doc, TSceneNodeId node, bool preferNodeMaterial)
{
	const TNodeId current = doc->sceneNode(node)->Material;
	TNodeId fallback = NoNode;
	for (TNodeId id : doc->materialList())
	{
		if (id == current || !doc->canAssignMaterial(node, -1, id))
			continue;
		const bool onNode = std::find(doc->topLevel().begin(), doc->topLevel().end(), id) != doc->topLevel().end();
		if (onNode == preferNodeMaterial)
			return id;
		if (fallback == NoNode)
			fallback = id;
	}
	return fallback;
}

} // namespace

TEST_F(CUTMtledDocSceneMax, AssignSaveReloadExportUndo)
{
	if (m_Graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const char *files[] = { SCENE_STATIC, SCENE_MULTI_SUB };
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		CSession session;
		ASSERT_TRUE(init(session));
		std::string copy;
		CDocument *doc = openCopy(session, m_Graphics + files[f], copy);
		ASSERT_TRUE(doc);
		expectConsistentScene(*doc);
		const std::vector<uint8> original = bytesOf(copy);
		// two mesh nodes with shapes: the first takes the material of the second, the second one no node uses
		std::vector<TSceneNodeId> meshes;
		for (TSceneNodeId id : doc->sceneNodeIds())
			if (doc->sceneNode(id)->TakesMaterial && !doc->sceneNode(id)->Shapes.empty() && (doc->sceneNode(id)->Export & ExportShape))
				meshes.push_back(id);
		ASSERT_GE(meshes.size(), 1u);
		const TSceneNodeId a = meshes[0];
		const TNodeId toA = otherMaterial(doc, a, true);
		const TNodeId held = otherMaterial(doc, meshes.back(), false);
		ASSERT_NE(NoNode, toA);
		ASSERT_NE(NoNode, held);
		QString error;
		ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, a), toA, -1, &error)) << error.toStdString();
		ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, meshes.back()), held, -1, &error)) << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		std::cout << "  '" << toUtf8(doc->sceneNode(a)->Name) << "' takes '" << toUtf8(doc->node(toA)->name()) << "', '"
		          << toUtf8(doc->sceneNode(meshes.back())->Name) << "' takes '" << toUtf8(doc->node(held)->name()) << "' ("
		          << toUtf8(doc->materialUseText(held)) << ")" << std::endl;
		// the shapes show them
		for (TSceneNodeId id : { a, meshes.back() })
		{
			const TNodeId m = doc->sceneNode(id)->Material;
			const CMaterialNode *mn = doc->node(m);
			const SDocShape &shape = doc->shapes()[doc->sceneNode(id)->Shapes[0]];
			bool shows = false;
			for (TNodeId k : shape.Materials)
				shows = shows || k == m || (mn->kind() == NodeMultiSub && std::find(doc->parents(k).begin(), doc->parents(k).end(), m) != doc->parents(k).end());
			EXPECT_TRUE(shows || shape.Materials.empty()) << "the shape of '" << toUtf8(doc->sceneNode(id)->Name) << "' shows its new material";
		}
		// the in-memory shapes before the save, against what the shape exporter makes of the saved file
		std::map<std::string, std::string> built;
		for (TSceneNodeId id : { a, meshes.back() })
		{
			const SDocShape &shape = doc->shapes()[doc->sceneNode(id)->Shapes[0]];
			if (shape.Shape && !shape.Skinned)
				built[NLMISC::toLowerAscii(toUtf8(shape.Name)) + ".shape"] = shapeBytes(shape.Shape);
		}
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		std::string difference;
		EXPECT_TRUE(reloadEquals(doc, difference)) << difference;
#ifdef MTLED_SHAPE_EXPORT_EXE
		{
			const std::string out = m_Scratch.dir() + "export/";
			NLUTPIPELINE::removeTree(out);
			NLMISC::CFile::createDirectoryTree(out);
			QStringList args;
			args << "--db" << QString::fromStdString(m_Graphics.substr(0, m_Graphics.size() - 1)) << "--no-lighting" << QString::fromStdString(copy)
			     << QString::fromStdString(out);
			QString output;
			EXPECT_EQ(0, runProgram(QString(MTLED_SHAPE_EXPORT_EXE), args, &output, 900000)) << output.toStdString();
			uint compared = 0;
			for (std::map<std::string, std::string>::const_iterator it = built.begin(); it != built.end(); ++it)
			{
				std::vector<std::string> found;
				NLMISC::CPath::getPathContent(out, false, false, true, found);
				for (const std::string &file : found)
				{
					if (NLMISC::toLowerAscii(NLMISC::CFile::getFilename(file)) != it->first)
						continue;
					++compared;
					// the exporter writes the stream versions of the game's older readers: read it, and write it
					// as this process writes the shape it built
					NLMISC::CSmartPtr<NL3D::IShape> exported = loadShape(fileText(file));
					ASSERT_TRUE(exported) << file;
					EXPECT_TRUE(shapeBytes(exported) == it->second) << it->first << ": the exporter's shape of the saved file is not the shape the editor built";
				}
			}
			std::cout << "  exporter: " << compared << " shape(s) of the reassigned nodes compared byte for byte" << std::endl;
			EXPECT_EQ(built.size(), (size_t)compared);
			NLUTPIPELINE::removeTree(out);
		}
#endif
		// undo all and save: the original bytes
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_TRUE(bytesOf(copy) == original) << "undoing the assignments and saving gives the original file";
		session.close(doc);
		removeCopy(copy);
	}
}

#endif // NL_MTLED_WITH_MAX
