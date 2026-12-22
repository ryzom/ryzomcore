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

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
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
#include <nel/3d/flare_shape.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_file.h>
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

// Two descriptions of a node that differ in whether it is a light of the file, or in why the view draws nothing for it,
// are not the same content
TEST(CUTMtledDocSceneNode, TheSameContentComparesWhatTheViewDrawsOfANode)
{
	SSceneNode a, b;
	a.Id = b.Id = 3;
	a.Name = b.Name = "lamp";
	QString difference;
	EXPECT_FALSE(a.FileLight);
	EXPECT_TRUE(a.sameContent(b, &difference)) << difference.toStdString();
	b.FileLight = true;
	EXPECT_FALSE(a.sameContent(b, &difference));
	EXPECT_TRUE(difference.contains("light of the file")) << difference.toStdString();
	b.FileLight = false;
	b.HelperProblem = "The PACS primitive of this node is under a modifier.";
	difference.clear();
	EXPECT_FALSE(a.sameContent(b, &difference));
	EXPECT_TRUE(difference.contains("under a modifier")) << difference.toStdString();
}

// A kind of file that stores no NeL properties on its nodes says so before anything about the nodes: in the answer of
// whether a row takes edits, in the refusal of an edit and in its check
TEST_F(CUTMtledDocScene, AKindOfFileThatStoresNoNodePropertiesSaysSoFirst)
{
	ASSERT_FALSE(m_Doc->capabilities().CanEditNodeProps);
	const std::vector<TSceneNodeId> node(1, (TSceneNodeId)1);
	QString why;
	EXPECT_FALSE(m_Doc->canEditNodeProp(1, NLSCENEPROPS::LodDistMax, &why));
	EXPECT_TRUE(why.contains("stores no NeL properties")) << why.toStdString();
	why.clear();
	EXPECT_FALSE(m_Doc->setNodeProp(node, NLSCENEPROPS::LodDistMax, NLSCENEPROPS::CPropValue::fromFloat(150.f), 0, &why));
	EXPECT_TRUE(why.contains("stores no NeL properties")) << why.toStdString();
	EXPECT_FALSE(why.contains("does not read")) << why.toStdString();
	why.clear();
	const NLSCENEPROPS::CPropValue value = NLSCENEPROPS::CPropValue::fromFloat(150.f);
	EXPECT_FALSE(m_Doc->checkNodePropEdit(node, NLSCENEPROPS::LodDistMax, &value, &why));
	EXPECT_TRUE(why.contains("stores no NeL properties")) << why.toStdString();
	why.clear();
	EXPECT_FALSE(m_Doc->resetNodeProp(node, NLSCENEPROPS::LodDistMax, &why));
	EXPECT_TRUE(why.contains("stores no NeL properties")) << why.toStdString();
	EXPECT_FALSE(m_Doc->undoStack()->canUndo());
}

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
	EXPECT_TRUE(error.contains("there is no primitive 3 (they are counted from 1)")) << error.toStdString();
	// a primitive of a shared mesh: both nodes take it, the command says so
	ASSERT_TRUE(m_Doc->assignMaterial(std::vector<TSceneNodeId>(1, CFakeBackend::SceneShareA), CFakeBackend::NodeGlass, 1, &error)) << error.toStdString();
	// the primitives counted from 1 in the text, as the window shows them
	EXPECT_EQ("Assign 'Glass' to primitive 2 of 'shareA' (the mesh is shared: 'shareB' takes it too)", m_Doc->undoStack()->undoText().toStdString());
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
	// a material that is not on a node itself comes after a Multi/Sub-Object that holds it (whatever its id)
	const std::vector<TNodeId> &onNodes = doc.topLevel();
	for (size_t i = 0; i < list.size(); ++i)
	{
		const std::vector<TNodeId> parents = doc.parents(list[i]);
		if (parents.empty() || std::find(onNodes.begin(), onNodes.end(), list[i]) != onNodes.end())
			continue;
		bool after = false;
		for (TNodeId parent : parents)
			after = after || std::find(list.begin(), list.begin() + i, parent) != list.begin() + i;
		EXPECT_TRUE(after) << toUtf8(doc.node(list[i])->name()) << " is listed before every Multi/Sub-Object that holds it";
	}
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
		bool ok = session.useProject(QString::fromStdString(m_Root), QString::fromStdString(m_Graphics), &error);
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

	/// The saved file in a session of its own: the materials, the scene and the uses of the document. What the
	/// export makes of a node whose material changed may follow the material (a water or remanence material
	/// gives another kind of shape, or none): the document keeps the load's words for it, the reload says it
	/// anew; those nodes are listed in exportFollows and are not differences.
	bool reloadEquals(CDocument *doc, const std::set<TSceneNodeId> &touched, std::string &difference, std::vector<std::string> &exportFollows)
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
		bool same = reloaded->contentEquals(*doc, &why) && reloaded->sceneTopLevel() == doc->sceneTopLevel()
		    && reloaded->sceneNodeIds() == doc->sceneNodeIds();
		if (!same && why.isEmpty())
			why = QString("the scenes differ: %1 nodes (%2 at the top) and %3 (%4 at the top)")
			          .arg(reloaded->sceneNodeIds().size())
			          .arg(reloaded->sceneTopLevel().size())
			          .arg(doc->sceneNodeIds().size())
			          .arg(doc->sceneTopLevel().size());
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			if (!same)
				break;
			SSceneNode again = *reloaded->sceneNode(id);
			const SSceneNode &now = *doc->sceneNode(id);
			if (touched.count(id) && (again.Export != now.Export || again.ExportText != now.ExportText))
			{
				exportFollows.push_back(toUtf8(now.Name) + ": '" + toUtf8(now.ExportText) + "' -> '" + toUtf8(again.ExportText) + "'");
				again.Export = now.Export;
				again.ExportText = now.ExportText;
			}
			same = again.sameContent(now, &why);
		}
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
	EXPECT_TRUE(doc->materialUseText(held).startsWith("not on a node: held by the sample slots of the 3ds Max Material Editor"));
	// a material's id is its storage index + 1
	uint32 index;
	ASSERT_TRUE(maxBackend(doc)->storageIndex(held, index));
	EXPECT_EQ(held, (TNodeId)index + 1);

	// a file of Scene version 0x2004 (version 3) saves as it was loaded: its nodes take no material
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
		// the material no node used is in no material library of the scene: the notes say that the library
		// was not changed
		const QString notes = doc->saveNotes().join(" | ");
		std::cout << "  notes: " << toUtf8(notes) << std::endl;
		EXPECT_TRUE(notes.contains(QString("material '%1': the material is on the node; the scene's material library was not changed").arg(doc->node(held)->name())))
		    << toUtf8(notes);
		std::string difference;
		std::vector<std::string> follows;
		EXPECT_TRUE(reloadEquals(doc, std::set<TSceneNodeId>(), difference, follows)) << difference;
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
		EXPECT_TRUE(savedByATool(copy, original)) << "undoing the assignments and saving gives the original file";
		session.close(doc);
		removeCopy(copy);
	}
}

TEST_F(CUTMtledDocSceneMax, NestedAndSharedSubMaterials)
{
	if (m_Graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, m_Graphics + SCENE_NESTED, copy);
	ASSERT_TRUE(doc);
	expectConsistentScene(*doc);
	// a Multi/Sub-Object in a slot of another: an entry of its own, its slots reachable, built as one
	// material where it is nested
	TNodeId outer = NoNode, inner = NoNode;
	for (TNodeId id : doc->materialList())
	{
		const CMaterialNode *n = doc->node(id);
		if (n->kind() != NodeMultiSub)
			continue;
		for (const SSubSlot &slot : n->subSlots())
			if (doc->node(slot.Child)->kind() == NodeMultiSub && inner == NoNode)
			{
				outer = id;
				inner = slot.Child;
			}
	}
	ASSERT_NE(NoNode, inner) << SCENE_NESTED << " has a Multi/Sub-Object in a slot of another";
	const std::vector<TNodeId> list = doc->materialList();
	const size_t at = std::find(list.begin(), list.end(), inner) - list.begin();
	ASSERT_LT(at, list.size());
	ASSERT_FALSE(doc->node(inner)->subSlots().empty());
	// its sub-materials are entries (after a Multi/Sub-Object that holds them), each with its use in it
	for (const SSubSlot &slot : doc->node(inner)->subSlots())
	{
		EXPECT_TRUE(std::find(list.begin(), list.end(), slot.Child) != list.end());
		bool inInner = false;
		for (const SMaterialUse &u : doc->materialUses(slot.Child))
			inInner = inInner || (u.Kind == SMaterialUse::UseSubMaterial && u.Multi == inner);
		EXPECT_TRUE(inInner) << toUtf8(doc->node(slot.Child)->name());
	}
	NL3D::CMaterial built;
	QString error;
	EXPECT_TRUE(doc->buildMaterial(inner, TexturesForPreview, built, &error)) << "the nested one builds as one material: " << error.toStdString();
	bool nestedNote = false;
	for (const SProblem &p : doc->node(inner)->problems())
		nestedNote = nestedNote || p.Text.contains("Inside another Multi/Sub-Object");
	EXPECT_TRUE(nestedNote);
	EXPECT_TRUE(doc->materialUseText(inner).contains(QString("of '%1'").arg(doc->node(outer)->name()))) << toUtf8(doc->materialUseText(inner));
	std::cout << "  nested: '" << toUtf8(doc->node(inner)->name()) << "' " << toUtf8(doc->materialUseText(inner)) << std::endl;

	// a sub-material the slot holds is the entry: an edit through it is the edit of the slot
	TNodeId nel = NoNode;
	for (TNodeId id : list)
		if (doc->node(id)->kind() == NodeNel && doc->canEditParam(id, CParamKey(P_bTwoSided)) && !doc->parents(id).empty() && nel == NoNode)
			nel = id;
	if (nel != NoNode)
	{
		const TNodeId parent = doc->parents(nel)[0];
		const bool before = doc->node(nel)->params().bTwoSided;
		ASSERT_TRUE(doc->setParam(nel, CParamKey(P_bTwoSided), CParamValue::fromBool(!before), 0, &error)) << error.toStdString();
		bool seen = false;
		for (const SSubSlot &slot : doc->node(parent)->subSlots())
			seen = seen || (slot.Child == nel && doc->node(slot.Child)->params().bTwoSided != before);
		EXPECT_TRUE(seen);
		doc->undoStack()->undo();
	}
	session.close(doc);
	removeCopy(copy);
}

#ifdef MTLED_SHAPE_EXPORT_EXE
namespace {

bool isSkinned(NL3D::IShape *shape)
{
	if (dynamic_cast<NL3D::CMeshMRMSkinned *>(shape))
		return true;
	if (NL3D::CMesh *mesh = dynamic_cast<NL3D::CMesh *>(shape))
		return mesh->getMeshGeom().isSkinned();
	if (NL3D::CMeshMRM *mrm = dynamic_cast<NL3D::CMeshMRM *>(shape))
		return mrm->getMeshGeom().isSkinned();
	return false;
}

/// The shapes the shape exporter makes of a file without lighting, against the bytes the editor built
/// (file name in lower case to bytes); returns how many were compared, the differing names in differ.
uint compareWithExporter(const std::string &graphics, const std::string &maxFile, const std::string &out, const std::map<std::string, std::string> &built,
    std::vector<std::string> &differ, int &code)
{
	NLUTPIPELINE::removeTree(out);
	NLMISC::CFile::createDirectoryTree(out);
	QStringList args;
	args << "--db" << QString::fromStdString(graphics.substr(0, graphics.size() - 1)) << "--no-lighting" << QString::fromStdString(maxFile)
	     << QString::fromStdString(out);
	code = runProgram(QString(MTLED_SHAPE_EXPORT_EXE), args, nullptr, 900000);
	std::vector<std::string> found;
	NLMISC::CPath::getPathContent(out, false, false, true, found);
	uint compared = 0;
	for (const std::string &file : found)
	{
		std::map<std::string, std::string>::const_iterator it = built.find(NLMISC::toLowerAscii(NLMISC::CFile::getFilename(file)));
		if (it == built.end())
			continue;
		NLMISC::CSmartPtr<NL3D::IShape> exported = loadShape(fileText(file));
		// the editor builds a skinned mesh rigid, for a view without a skeleton
		if (exported && isSkinned(exported))
			continue;
		++compared;
		if (!exported || shapeBytes(exported) != it->second)
			differ.push_back(it->first);
	}
	NLUTPIPELINE::removeTree(out);
	return compared;
}

struct SAssignOptions
{
	uint Count;
	uint32 Seed;
	/// only the files whose path holds it
	std::string Match;
	SAssignOptions()
	    : Count(300)
	    , Seed(1)
	{
	}
};

SAssignOptions assignOptions()
{
	SAssignOptions o;
	const char *v = getenv("MTLED_ASSIGN_PROPERTY");
	if (!v) return o;
	std::vector<std::string> parts;
	NLMISC::explode(std::string(v), std::string(";"), parts, true);
	for (size_t i = 0; i < parts.size(); ++i)
	{
		std::string::size_type eq = parts[i].find('=');
		if (eq == std::string::npos) continue;
		const std::string k = parts[i].substr(0, eq), val = parts[i].substr(eq + 1);
		if (k == "count") NLMISC::fromString(val, o.Count);
		else if (k == "seed") NLMISC::fromString(val, o.Seed);
		else if (k == "match") o.Match = val;
	}
	return o;
}

} // namespace

TEST_F(CUTMtledDocSceneMax, DISABLED_AssignProperty)
{
	if (m_Graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const SAssignOptions opt = assignOptions();
	std::vector<std::string> all;
	{
		std::vector<std::string> files;
		NLMISC::CPath::getPathContent(m_Graphics, true, false, true, files);
		for (size_t i = 0; i < files.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) == "max") all.push_back(files[i].substr(m_Graphics.size()));
		std::sort(all.begin(), all.end());
	}
	std::mt19937 pick(opt.Seed);
	std::shuffle(all.begin(), all.end(), pick);
	uint files = 0, assignable = 0, loadFailures = 0, notAssignable = 0, assignments = 0, removals = 0, saveFailures = 0, reloadFailures = 0,
	     undoFailures = 0, exported = 0, exportCompared = 0, exportDiffers = 0, exportFailed = 0, refusals = 0, exportFollows = 0;
	std::map<std::string, uint> refusalReasons;
	for (size_t f = 0; f < all.size() && assignable < opt.Count; ++f)
	{
		const std::string rel = all[f];
		if (!opt.Match.empty() && rel.find(opt.Match) == std::string::npos)
			continue;
		++files;
		CSession session;
		ASSERT_TRUE(init(session));
		std::string copy;
		const std::string prefix = NLMISC::toString("%u_", (uint32)f);
		CDocument *doc = nullptr;
		{
			copy = m_Scratch.dir() + "files/" + prefix + NLMISC::CFile::getFilename(rel);
			if (!copyTo(m_Graphics + rel, copy))
			{
				ADD_FAILURE() << rel << ": cannot copy";
				continue;
			}
			doc = session.open(QString::fromStdString(copy), OpenBlocking);
		}
		if (!doc || !doc->isLoaded())
		{
			++loadFailures;
			std::cout << "ASSIGN " << rel << " load-failed" << std::endl;
			removeCopy(copy);
			continue;
		}
		expectConsistentScene(*doc);
		// the nodes that take materials, and the materials of the list
		std::vector<TSceneNodeId> nodes;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			QString why;
			if (doc->canAssignMaterial(id, -1, NoNode, &why))
				nodes.push_back(id);
			else if (doc->sceneNode(id)->TakesMaterial)
			{
				++refusals;
				// counted without the names they quote
				std::string reason = toUtf8(why);
				std::string::size_type q = reason.find('\'');
				++refusalReasons[q == std::string::npos ? reason : reason.substr(0, q)];
			}
		}
		const std::vector<TNodeId> materials = doc->materialList();
		if (nodes.empty() || materials.empty())
		{
			++notAssignable;
			std::cout << "ASSIGN " << rel << " nothing-to-assign nodes=" << doc->sceneNodeIds().size()
			          << (doc->readOnly() ? " read-only: " + toUtf8(doc->readOnlyReason()) : std::string()) << std::endl;
			session.close(doc);
			removeCopy(copy);
			continue;
		}
		++assignable;
		const std::vector<uint8> original = bytesOf(copy);
		std::mt19937 rng(opt.Seed * 7919 + (uint32)f);
		const uint wanted = 1 + rng() % 5;
		std::set<TSceneNodeId> touched;
		std::string log;
		QString error;
		// the nodes that build shapes most of the time (the others are skeleton parts and the like)
		std::vector<TSceneNodeId> shown;
		for (TSceneNodeId id : nodes)
			if (!doc->sceneNode(id)->Shapes.empty())
				shown.push_back(id);
		for (uint tries = 0; tries < 40 && touched.size() < wanted; ++tries)
		{
			const std::vector<TSceneNodeId> &from = !shown.empty() && rng() % 10 < 7 ? shown : nodes;
			std::vector<TSceneNodeId> chosen(1, from[rng() % from.size()]);
			if (rng() % 4 == 0)
				chosen.push_back(from[rng() % from.size()]);
			const TNodeId material = rng() % 10 == 0 ? NoNode : materials[rng() % materials.size()];
			bool allowed = true;
			for (TSceneNodeId id : chosen)
				allowed = allowed && doc->canAssignMaterial(id, -1, material);
			const bool done = doc->assignMaterial(chosen, material, -1, &error);
			EXPECT_EQ(allowed, done) << rel << ": canAssignMaterial and assignMaterial disagree: " << toUtf8(error);
			if (!done)
				continue;
			for (TSceneNodeId id : chosen)
			{
				touched.insert(id);
				EXPECT_EQ(material, doc->sceneNode(id)->Material);
			}
			material == NoNode ? ++removals : ++assignments;
			log += " [" + toUtf8(doc->sceneNode(chosen[0])->Name) + (chosen.size() > 1 ? "+1" : "") + " <- " + (material == NoNode ? std::string("none") : toUtf8(doc->node(material)->name())) + "]";
		}
		if (!doc->isDirty())
		{
			std::cout << "ASSIGN " << rel << " no-change" << std::endl;
			session.close(doc);
			removeCopy(copy);
			continue;
		}
		ASSERT_TRUE(doc->flushRebuild(&error) || doc->rebuildQueued()) << rel << ": " << toUtf8(error);
		// the in-memory shapes of the nodes that changed (not skinned: the editor builds those rigid)
		std::map<std::string, std::string> built;
		for (TSceneNodeId id : touched)
			for (int s : doc->sceneNode(id)->Shapes)
				if (doc->shapes()[s].Shape && !doc->shapes()[s].Skinned)
					built[NLMISC::toLowerAscii(toUtf8(doc->shapes()[s].Name)) + ".shape"] = shapeBytes(doc->shapes()[s].Shape);
		if (doc->save(SaveIfUnchangedOnDisk, &error) != SaveOk)
		{
			++saveFailures;
			ADD_FAILURE() << rel << ": an allowed assignment did not save: " << toUtf8(error);
			std::cout << "ASSIGN " << rel << " save-failed " << toUtf8(error) << std::endl;
			session.close(doc);
			removeCopy(copy);
			continue;
		}
		std::string difference;
		std::vector<std::string> follows;
		const bool reloadOk = reloadEquals(doc, touched, difference, follows);
		if (!reloadOk)
		{
			++reloadFailures;
			ADD_FAILURE() << rel << ": the reloaded file differs: " << difference;
		}
		for (const std::string &line : follows)
		{
			++exportFollows;
			std::cout << "ASSIGN-EXPORT-FOLLOWS " << rel << " " << line << std::endl;
		}
		std::string exportNote;
		{
			std::vector<std::string> differ;
			int code = 0;
			const uint compared = compareWithExporter(m_Graphics, copy, m_Scratch.dir() + "export/", built, differ, code);
			++exported;
			exportCompared += compared;
			if (code != 0)
			{
				++exportFailed;
				exportNote = NLMISC::toString(" export-exit=%d", code);
			}
			for (const std::string &name : differ)
			{
				++exportDiffers;
				ADD_FAILURE() << rel << ": " << name << ": the exporter's shape of the saved file is not the shape the editor built";
				exportNote += " differs:" + name;
			}
			exportNote += NLMISC::toString(" shapes-compared=%u/%u", compared, (uint32)built.size());
		}
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		if (doc->save(SaveIfUnchangedOnDisk, &error) != SaveOk)
			ADD_FAILURE() << rel << ": the undo save failed: " << toUtf8(error);
		if (bytesOf(copy) != original)
		{
			++undoFailures;
			ADD_FAILURE() << rel << ": undoing every assignment and saving does not give the original file";
		}
		std::cout << "ASSIGN " << rel << " nodes=" << doc->sceneNodeIds().size() << " assignable=" << nodes.size() << " materials=" << materials.size()
		          << " touched=" << touched.size() << " reload=" << (reloadOk ? "ok" : "FAIL") << exportNote << std::endl;
		std::cout << "ASSIGN-EDITS" << log << std::endl;
		session.close(doc);
		removeCopy(copy);
	}
	std::cout << "ASSIGN SUMMARY seed=" << opt.Seed << " files=" << files << " assignable=" << assignable << " load-failed=" << loadFailures
	          << " nothing-to-assign=" << notAssignable << " assignments=" << assignments << " removals=" << removals << " save-failed=" << saveFailures
	          << " reload-failed=" << reloadFailures << " export-follows-material=" << exportFollows << " exported=" << exported << " export-exit-not-0=" << exportFailed << " shapes-compared=" << exportCompared
	          << " shapes-differ=" << exportDiffers << " undo-not-identical=" << undoFailures << " nodes-refused=" << refusals << std::endl;
	for (std::map<std::string, uint>::const_iterator it = refusalReasons.begin(); it != refusalReasons.end(); ++it)
		std::cout << "ASSIGN REFUSED " << it->second << " " << it->first << std::endl;
}
#endif // MTLED_SHAPE_EXPORT_EXE

TEST_F(CUTMtledDocSceneMax, LargestScenes)
{
	if (m_Graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	if (!getenv("NL_MTLED_SCENE_TIMING"))
		GTEST_SKIP() << "NL_MTLED_SCENE_TIMING is not set";
	// the largest scenes of the graphics checkout (the survey)
	const char *files[] = { "landscape/ligo/desert/max/zonematerial-converted-1_mz_city.max", "landscape/ligo/jungle/max/zonematerial-foret-18_village_a.max",
		"landscape/ligo/jungle/max/zonematerial-jungle-7_mz_ville_zorai.max", "stuff/fyros/city/newpositionville/fy_city.max" };
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		CSession session;
		ASSERT_TRUE(init(session));
		const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		CDocument *doc = session.open(QString::fromStdString(m_Graphics + files[f]), OpenBlocking);
		const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		ASSERT_TRUE(doc && doc->isLoaded()) << files[f];
		expectConsistentScene(*doc);
		uint held = 0;
		for (TNodeId id : doc->materialList())
		{
			bool used = false;
			for (const SMaterialUse &u : doc->materialUses(id))
				used = used || u.Kind != SMaterialUse::UseHeld;
			held += used ? 0 : 1;
		}
		std::cout << "SCENE-TIMING " << files[f] << ": " << doc->sceneNodeIds().size() << " nodes, " << doc->materialList().size() << " materials (" << held
		          << " on no node), " << doc->shapes().size() << " shapes; load " << seconds << " s, of it the scene and the held materials "
		          << maxBackend(doc)->sceneReadSeconds() << " s" << std::endl;
		// the assignment check of every node that takes a material, as the window asks it for a selection of all of them
		// (the last material listed: the objects of the file are looked up by their place, one far in)
		const std::vector<TNodeId> materials = doc->materialList();
		const TNodeId material = materials.empty() ? NoNode : materials.back();
		uint checked = 0, allowed = 0;
		const std::chrono::steady_clock::time_point checkStart = std::chrono::steady_clock::now();
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			if (!doc->sceneNode(id)->TakesMaterial)
				continue;
			++checked;
			allowed += doc->canAssignMaterial(id, -1, material, nullptr) ? 1 : 0;
		}
		const double checkSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - checkStart).count();
		std::cout << "SCENE-TIMING " << files[f] << ": the assignment check of " << checked << " nodes " << checkSeconds * 1000.0 << " ms (" << allowed
		          << " take the material)" << std::endl;
		session.close(doc);
	}
}

#endif // NL_MTLED_WITH_MAX

// ---------------------------------------------------------------------------------------------
// Models read through assimp

#ifdef NL_MTLED_WITH_ASSIMP

#include "doc/model_file_access.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

/// A glTF of three nodes: C shows mesh 0 (two primitives: Wood, and one without a material), A and B both
/// show mesh 1 (Stone); the material Unused is used by no primitive.
std::string sceneGltf()
{
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(1);
	std::string text = gltfText("{\"name\":\"C\",\"mesh\":0},{\"name\":\"A\",\"mesh\":1},{\"name\":\"B\",\"mesh\":1}",
	    "{\"name\":\"Wood\"},{\"name\":\"Stone\"},{\"name\":\"Unused\"}", meshMaterials, "0,1,2");
	const std::string first = "{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2,\"material\":0}]}";
	const std::string two = "{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2,\"material\":0},"
	                        "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2}]}";
	const std::string::size_type at = text.find(first);
	if (at != std::string::npos)
		text.replace(at, first.size(), two);
	return text;
}

std::string base64Decoded(const std::string &text)
{
	static const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	uint32 bits = 0;
	int count = 0;
	for (char c : text)
	{
		const std::string::size_type v = alphabet.find(c);
		if (v == std::string::npos)
			break;
		bits = (bits << 6) | (uint32)v;
		count += 6;
		if (count >= 8)
		{
			count -= 8;
			out += (char)((bits >> count) & 0xff);
		}
	}
	return out;
}

/// The JSON of a .glb: the buffer of the data URI goes into the binary chunk.
std::string glbJsonOf(const std::string &json, std::string &bin)
{
	const std::string prefix = "\"uri\":\"data:application/octet-stream;base64,";
	std::string out = json;
	const std::string::size_type at = out.find(prefix);
	const std::string::size_type end = at == std::string::npos ? at : out.find('"', at + prefix.size());
	if (at == std::string::npos || end == std::string::npos)
		return out;
	bin = base64Decoded(out.substr(at + prefix.size(), end - at - prefix.size()));
	// the comma before the member goes with it
	out.erase(at - 1, end + 1 - (at - 1));
	return out;
}

/// A .glb of the JSON and the binary chunk.
std::string glbOf(const std::string &json, const std::string &bin)
{
	std::string chunk = json, data = bin;
	while (chunk.size() % 4)
		chunk += ' ';
	while (data.size() % 4)
		data += '\0';
	std::string out = "glTF";
	const uint32 version = 2, length = (uint32)(12 + 8 + chunk.size() + 8 + data.size()), chunkLength = (uint32)chunk.size(), jsonType = 0x4E4F534A,
	             binLength = (uint32)data.size(), binType = 0x004E4942;
	out.append((const char *)&version, 4);
	out.append((const char *)&length, 4);
	out.append((const char *)&chunkLength, 4);
	out.append((const char *)&jsonType, 4);
	out += chunk;
	out.append((const char *)&binLength, 4);
	out.append((const char *)&binType, 4);
	out += data;
	return out;
}

TSceneNodeId nodeNamed(const CDocument &doc, const char *name)
{
	for (TSceneNodeId id : doc.sceneNodeIds())
		if (doc.sceneNode(id)->Name == name)
			return id;
	return NoSceneNode;
}

TNodeId materialNamed(const CDocument &doc, const char *name)
{
	for (TNodeId id : doc.materialList())
		if (doc.node(id)->name() == name)
			return id;
	return NoNode;
}

/// The names of the materials of the primitives of a node
std::string primitiveMaterials(const CDocument &doc, TSceneNodeId id)
{
	std::string s;
	for (const SScenePrimitive &p : doc.sceneNode(id)->Primitives)
		s += (s.empty() ? "" : ",") + (p.Material != NoNode && doc.node(p.Material) ? toUtf8(doc.node(p.Material)->name()) : std::string("-"));
	return s;
}

void assignAndSaveGltf(const char *fileName, bool binary)
{
	SCOPED_TRACE(fileName);
	CScratchProject project(std::string("doc_scene_") + fileName);
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	std::string bin;
	const std::string json = binary ? glbJsonOf(sceneGltf(), bin) : sceneGltf();
	const std::string original = binary ? glbOf(json, bin) : json;
	const std::string path = project.write(fileName, original);
	CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());

	// the tree: three meshes at the top, C with two primitives, A and B on one mesh of the file
	const TSceneNodeId c = nodeNamed(*doc, "C"), a = nodeNamed(*doc, "A"), b = nodeNamed(*doc, "B");
	ASSERT_NE(NoSceneNode, c);
	ASSERT_NE(NoSceneNode, a);
	ASSERT_NE(NoSceneNode, b);
	EXPECT_EQ(3u, doc->sceneTopLevel().size());
	ASSERT_EQ(2u, doc->sceneNode(c)->Primitives.size());
	EXPECT_EQ(0, doc->sceneNode(c)->Primitives[1].FileMesh);
	EXPECT_EQ(1, doc->sceneNode(c)->Primitives[1].FilePrimitive);
	EXPECT_EQ(1, doc->sceneNode(a)->Primitives[0].FileMesh);
	EXPECT_EQ(1, doc->sceneNode(b)->Primitives[0].FileMesh);
	EXPECT_EQ(SceneNodeMesh, doc->sceneNode(a)->Kind);
	EXPECT_FALSE(doc->sceneNode(a)->Shapes.empty());
	EXPECT_EQ("Stone", primitiveMaterials(*doc, a));
	// the material no primitive uses: the file holds it, assimp does not import it
	const TNodeId wood = materialNamed(*doc, "Wood"), stone = materialNamed(*doc, "Stone"), unused = materialNamed(*doc, "Unused");
	ASSERT_NE(NoNode, wood);
	ASSERT_NE(NoNode, stone);
	ASSERT_NE(NoNode, unused) << "a material of the file no primitive uses is in the list";
	EXPECT_TRUE(doc->materialUseText(unused).startsWith("not on a node: held by the model file")) << toUtf8(doc->materialUseText(unused));
	EXPECT_FALSE(doc->canEdit(unused));
	QString error;
	EXPECT_FALSE(doc->canAssignMaterial(c, 0, unused, &error));
	EXPECT_TRUE(error.contains("not read with the model")) << error.toStdString();
	EXPECT_FALSE(doc->canAssignMaterial(c, 0, NoNode, &error));
	EXPECT_FALSE(error.isEmpty());

	// a primitive without a material takes Stone; the shared mesh takes Wood for both nodes
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, c), stone, 1, &error)) << error.toStdString();
	EXPECT_EQ("Assign 'Stone' to primitive 2 of 'C'", doc->undoStack()->undoText().toStdString());
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, a), wood, -1, &error)) << error.toStdString();
	EXPECT_EQ("Assign 'Wood' to 'A' (the mesh is shared: 'B' takes it too)", doc->undoStack()->undoText().toStdString());
	EXPECT_EQ("Wood", primitiveMaterials(*doc, b));
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	const SDocShape &shapeC = doc->shapes()[doc->sceneNode(c)->Shapes[0]];
	ASSERT_EQ(2u, shapeC.Materials.size());
	EXPECT_EQ(stone, shapeC.Materials[1]) << "the shape of C is built with its new material";
	EXPECT_EQ(wood, doc->shapes()[doc->sceneNode(b)->Shapes[0]].Materials[0]);

	// the save changes the material indices of the primitives, every other byte stays
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	std::string expected = json;
	{
		const std::string noMaterial = "\"indices\":2}]}";
		const std::string::size_type at = expected.find(noMaterial);
		ASSERT_NE(std::string::npos, at);
		expected.insert(at + std::string("\"indices\":2").size(), ",\"material\":1");
		const std::string stoneMesh = "\"indices\":2,\"material\":1}]}]";
		const std::string::size_type mesh1 = expected.find(stoneMesh);
		ASSERT_NE(std::string::npos, mesh1);
		expected.replace(mesh1, stoneMesh.size(), "\"indices\":2,\"material\":0}]}]");
	}
	const std::string written = fileText(path);
	EXPECT_TRUE(written == (binary ? glbOf(expected, bin) : expected)) << "the file holds the new material indices and nothing else changed:\n"
	                                                                   << written.substr(0, 600);
	if (binary)
	{
		// the lengths of the container and of its JSON chunk follow the longer text
		uint32 length = 0, chunkLength = 0;
		memcpy(&length, written.data() + 8, 4);
		memcpy(&chunkLength, written.data() + 12, 4);
		EXPECT_EQ((uint32)written.size(), length);
		EXPECT_EQ((uint32)(written.size() - 20 - 8 - ((bin.size() + 3) / 4) * 4), chunkLength);
		EXPECT_GT(chunkLength, (uint32)json.size());
	}
	{
		CSession other;
		ASSERT_TRUE(project.initSession(other));
		CDocument *reloaded = other.open(QString::fromStdString(path), OpenBlocking);
		ASSERT_TRUE(reloaded && reloaded->isLoaded());
		EXPECT_EQ("Wood,Stone", primitiveMaterials(*reloaded, nodeNamed(*reloaded, "C")));
		EXPECT_EQ("Wood", primitiveMaterials(*reloaded, nodeNamed(*reloaded, "A")));
		EXPECT_EQ("Wood", primitiveMaterials(*reloaded, nodeNamed(*reloaded, "B")));
		other.close(reloaded);
	}
	// undo all, save: the bytes of the file as it was
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_TRUE(fileText(path) == original) << "undoing the assignments and saving gives the file back";
	session.close(doc);
}

/// Whether the material of a slot of a built shape is lit: 1 or 0, -1 without one
int slotLit(const SDocShape &shape, uint slot)
{
	const NL3D::CMeshBase *mesh = dynamic_cast<const NL3D::CMeshBase *>(shape.Shape.getPtr());
	if (!mesh || slot >= mesh->getNbMaterial())
		return -1;
	return mesh->getMaterial(slot).isLighted() ? 1 : 0;
}

/// After a save that writes materials of primitives, the import of the file on disk numbers its materials
/// otherwise (it holds only the materials its primitives use): the rebuilds map them to the document's.
void rebuildAfterAssignedSave(const char *fileName, bool binary)
{
	SCOPED_TRACE(fileName);
	CScratchProject project(std::string("doc_scene_rebuild_") + fileName);
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	std::string bin;
	const std::string json = binary ? glbJsonOf(sceneGltf(), bin) : sceneGltf();
	const std::string original = binary ? glbOf(json, bin) : json;
	const std::string path = project.write(fileName, original);
	CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const TSceneNodeId c = nodeNamed(*doc, "C"), a = nodeNamed(*doc, "A"), b = nodeNamed(*doc, "B");
	ASSERT_NE(NoSceneNode, c);
	const TNodeId wood = materialNamed(*doc, "Wood"), stone = materialNamed(*doc, "Stone");
	ASSERT_NE(NoNode, wood);
	ASSERT_NE(NoNode, stone);
	// C's second primitive has the importer's default material
	ASSERT_EQ(2u, doc->sceneNode(c)->Primitives.size());
	const TNodeId importerDefault = doc->sceneNode(c)->Primitives[1].Material;
	ASSERT_NE(NoNode, importerDefault);
	ASSERT_NE(wood, importerDefault);
	ASSERT_NE(stone, importerDefault);

	// the shared mesh takes Wood: Stone is on no primitive of the saved file
	QString error;
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, a), wood, -1, &error)) << error.toStdString();
	// Stone lost its last primitive: the model file still holds it
	EXPECT_TRUE(doc->materialUseText(stone).startsWith("not on a node: held by the model file")) << toUtf8(doc->materialUseText(stone));
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();

	ASSERT_EQ(1, slotLit(doc->shapes()[doc->sceneNode(b)->Shapes[0]], 0));
	const int defaultLit = slotLit(doc->shapes()[doc->sceneNode(c)->Shapes[0]], 1);
	ASSERT_NE(-1, defaultLit);
	// an edit of Wood that changes its shapes builds them from the import of the saved file, each slot with
	// its material
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bUnlighted), CParamValue::fromBool(true)));
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	const SDocShape &shapeC = doc->shapes()[doc->sceneNode(c)->Shapes[0]];
	ASSERT_EQ(2u, shapeC.Materials.size());
	EXPECT_EQ(wood, shapeC.Materials[0]);
	EXPECT_EQ(importerDefault, shapeC.Materials[1]) << "the primitive without a material keeps the importer's default";
	ASSERT_FALSE(doc->sceneNode(b)->Shapes.empty());
	const SDocShape &shapeB = doc->shapes()[doc->sceneNode(b)->Shapes[0]];
	ASSERT_EQ(1u, shapeB.Materials.size());
	EXPECT_EQ(wood, shapeB.Materials[0]);
	// the built material of B's slot is the document's Wood as edited, as is C's first slot; C's second is the
	// importer's default as before
	EXPECT_EQ(0, slotLit(shapeB, 0));
	EXPECT_EQ(0, slotLit(shapeC, 0));
	EXPECT_EQ(defaultLit, slotLit(shapeC, 1));

	// Stone is not on a primitive of the file now: its import does not hold it, refused with the reason
	EXPECT_FALSE(doc->canAssignMaterial(c, 0, stone, &error));
	EXPECT_TRUE(error.contains("saved without a primitive that uses this material")) << error.toStdString();
	// an undo asks for it (the edit of Wood, then the assignment): the view says why it cannot show it
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	doc->undoStack()->undo();
	EXPECT_EQ("Stone", primitiveMaterials(*doc, b));
	EXPECT_FALSE(doc->flushRebuild(&error));
	EXPECT_TRUE(error.contains("does not hold it")) << error.toStdString();
	// saved, the file is the one of the load again, and the view builds Stone
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_TRUE(fileText(path) == original);
	ASSERT_TRUE(doc->setParam(stone, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(0.6f, 0.4f, 0.2f))));
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(stone, doc->shapes()[doc->sceneNode(b)->Shapes[0]].Materials[0]);
	EXPECT_EQ(importerDefault, doc->shapes()[doc->sceneNode(c)->Shapes[0]].Materials[1]);
	EXPECT_TRUE(doc->canAssignMaterial(c, 0, stone, &error)) << error.toStdString();
	session.close(doc);
}

/// The fake model with a flare beside it, which names two textures
class CFlareBackend : public CFakeBackend
{
public:
	bool load(const SLoadContext &context, SLoadResult &result) override
	{
		if (!CFakeBackend::load(context, result))
			return false;
		NL3D::CFlareShape *flare = new NL3D::CFlareShape();
		flare->setTexture(0, new NL3D::CTextureFile("glow_found.tga"));
		flare->setTexture(1, new NL3D::CTextureFile("glow_missing.tga"));
		SDocShape shape;
		shape.Name = "Glow";
		shape.ClassName = "flare";
		shape.Shape = flare;
		result.Shapes.push_back(shape);
		return true;
	}
};

} // namespace

// The textures of a flare, which no material holds: one the path rules do not find is said as one of a material is, with
// the name of the flare; one they find is not
TEST(CUTMtledDocSceneFlare, AFlareTextureNotFoundIsSaid)
{
	CScratchProject project("doc_scene_flare");
	project.write("textures/glow_found.tga", "a texture");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.openWithBackend(QString::fromStdString(project.graphics() + "/flare.model"), std::unique_ptr<IBackend>(new CFlareBackend()));
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	QStringList said;
	for (const SProblem &problem : doc->messages())
	{
		if (problem.Source == ProblemTexture)
		{
			said << problem.Text + " " + problem.Remedy;
			EXPECT_EQ(SeverityError, problem.Severity);
			EXPECT_EQ(QString("glow_missing.tga"), problem.File);
		}
	}
	ASSERT_EQ(1, said.size()) << said.join("\n").toStdString();
	EXPECT_TRUE(said[0].startsWith("Texture 2 of the flare 'Glow': 'glow_missing.tga' is not found: the flare stores its name only, and no file of that name "
	                               "is in the texture folder of the build workspace."))
	    << said[0].toStdString();
	EXPECT_TRUE(said[0].endsWith("Put the file into a texture folder, or list its folder in MapSourceDirectories of a project's directories.py in the build workspace.")) << said[0].toStdString();
	// and it is gone from the messages once its file is there and the folders are read again
	project.write("textures/glow_missing.tga", "a texture");
	session.reloadTextureFolders();
	doc->refreshTextureProblems();
	for (const SProblem &problem : doc->messages())
		EXPECT_NE(ProblemTexture, problem.Source) << problem.Text.toStdString();
	session.close(doc);
}

TEST(CUTMtledDocSceneAssimp, GltfTreeAssignSave)
{
	assignAndSaveGltf("model.gltf", false);
}

/// A bitmap with its file in a slot is one step, checked whole before it is taken: refused, the history is as it was
/// (undone past a save, the redo step and the clean index stay, and redo comes back to the saved state).
TEST(CUTMtledDocSceneAssimp, ARefusedTextureChangeLeavesTheHistoryAsItWas)
{
	CScratchProject project("doc_scene_texture_refused");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	const std::string path = project.write("model.gltf", sceneGltf());
	CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const TNodeId wood = materialNamed(*doc, "Wood"), unused = materialNamed(*doc, "Unused");
	ASSERT_NE(NoNode, wood);
	ASSERT_NE(NoNode, unused);
	QString error;
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_pSelfIllumAmount), CParamValue::fromFloat(0.5f), 0, &error)) << error.toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	QUndoStack *stack = doc->undoStack();
	stack->undo();
	ASSERT_TRUE(doc->isDirty());
	const int index = stack->index(), count = stack->count(), clean = stack->cleanIndex();
	// the material the importer left out takes no edit: refused before anything is pushed
	EXPECT_FALSE(doc->setTexMapFile(unused, 0, "textures/refused.png", &error));
	EXPECT_FALSE(error.isEmpty());
	EXPECT_EQ(stack->index(), index);
	EXPECT_EQ(stack->count(), count);
	EXPECT_EQ(stack->cleanIndex(), clean);
	ASSERT_TRUE(stack->canRedo());
	stack->redo();
	EXPECT_FALSE(doc->isDirty()) << "redo comes back to the saved state";
	EXPECT_FLOAT_EQ(doc->node(wood)->params().pSelfIllumAmount, 0.5f);
	// taken: one step, the slot a bitmap with its file
	ASSERT_TRUE(doc->setTexMapFile(wood, 1, "textures/taken.png", &error)) << error.toStdString();
	EXPECT_EQ(stack->count(), count + 1) << "one step";
	EXPECT_EQ(doc->node(wood)->params().Slots[1].Kind, NLMTL::TexMapBitmap);
	EXPECT_EQ(doc->node(wood)->params().Slots[1].File, std::string("textures/taken.png"));
	stack->undo();
	EXPECT_NE(doc->node(wood)->params().Slots[1].File, std::string("textures/taken.png"));
	session.close(doc);
}

/// The files a model names itself are read only in the folder of the model and in the project's graphics folder: a
/// glTF buffer elsewhere in the graphics folder loads, one beyond it (through '..', an absolute path, a network path)
/// is not read, and the load says which reference and why.
TEST(CUTMtledDocSceneAssimp, AModelReadsItsOwnFilesOnlyInItsProject)
{
	CScratchProject project("doc_scene_gltf_references");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	std::string bin;
	const std::string json = glbJsonOf(sceneGltf(), bin);
	ASSERT_NE(std::string::npos, json.find("\"buffers\":[{"));
	// the model naming its buffer by uri
	const auto modelNaming = [&json](const std::string &uri) {
		std::string text = json;
		const std::string buffers = "\"buffers\":[{";
		text.insert(text.find(buffers) + buffers.size(), "\"uri\":\"" + uri + "\",");
		return text;
	};
	project.write("shared/inside.bin", bin);
	const QString outsideFolder = QString::fromStdString(project.root()) + "/outside";
	QDir().mkpath(outsideFolder);
	{
		QFile file(outsideFolder + "/outside.bin");
		ASSERT_TRUE(file.open(QIODevice::WriteOnly));
		file.write(bin.data(), (qint64)bin.size());
	}
	// in the graphics folder, beside the folder of the model: read
	{
		const std::string path = project.write("models/inside.gltf", modelNaming("../shared/inside.bin"));
		CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		EXPECT_FALSE(doc->sceneNodeIds().empty());
		session.close(doc);
	}
	// a reference that is not where it says, found beside the model by the importer's fallback ('<folder>/' + '/' +
	// name): read, and the shapes are those an import without the rule builds, as the exporter's
	{
		project.write("models/ok.bin", bin);
		const std::string path = project.write("models/fallback.gltf", modelNaming("missingdir/ok.bin"));
		CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		const size_t shapes = doc->shapes().size();
		EXPECT_GT(shapes, 0u);
		session.close(doc);
		const CModelFileAccess rule(QString::fromStdString(path), QString::fromStdString(project.graphics()));
		std::vector<std::string> built[2];
		for (int pass = 0; pass < 2; ++pass)
		{
			CMeshUtilsSettings settings;
			settings.SourceFilePath = path;
			settings.FileAccess = pass == 0 ? &rule : nullptr;
			CMeshUtilsScene scene;
			ASSERT_TRUE(importScene(scene, settings)) << scene.error();
			ASSERT_TRUE(buildScene(scene)) << scene.error();
			for (const CMeshUtilsShape &shape : scene.shapes())
				built[pass].push_back(shapeBytes(shape.Shape));
		}
		EXPECT_EQ(built[0].size(), shapes);
		EXPECT_TRUE(built[0] == built[1]) << "the rule changes what the import builds";
	}
	// beyond the graphics folder: not read, and the load says which file and why
	{
		// a reference through '..': the gate of the import refuses it, and the load names the file and the rule
		const std::string path = project.write("models/escaping.gltf", modelNaming("../../../outside/outside.bin"));
		CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
		ASSERT_TRUE(doc);
		QString said = doc->lastMessage();
		for (const SProblem &problem : doc->messages())
			said += "\n" + problem.Text;
		EXPECT_TRUE(said.contains("names the file") && said.contains("is not read")) << said.toStdString();
		EXPECT_TRUE(said.contains("outside the folder of the model and the graphics folder")) << said.toStdString();
		session.close(doc);
	}
	{
		// the absolute path of a folder of the machine that is outside: not read either. On Windows the words are
		// of the rule (the drive in the middle of the path, a network share); on Linux the reader of the glTF
		// opens the buffer itself and says the file it could not open, which names it
		const std::string path = project.write("models/escaping.gltf", modelNaming((outsideFolder + "/outside.bin").toStdString()));
		CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
		ASSERT_TRUE(doc);
		QString said = doc->lastMessage();
		for (const SProblem &problem : doc->messages())
			said += "\n" + problem.Text;
		EXPECT_TRUE(said.contains("outside.bin")) << said.toStdString();
#ifdef Q_OS_WIN
		EXPECT_TRUE(said.contains("names the file") && said.contains("is not read")) << said.toStdString();
		EXPECT_TRUE(said.contains("network or device path") || said.contains("another drive")
		    || said.contains("outside the folder of the model and the graphics folder"))
		    << said.toStdString();
#endif
		session.close(doc);
	}
	// a network share named by the model: the importer joins it to the folder of the model, where the system takes it
	// for a folder of that name, so no share is reached; there is none, and the model does not load
	{
		const std::string path = project.write("models/share.gltf", modelNaming("//server/share/outside.bin"));
		CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
		ASSERT_TRUE(doc);
		EXPECT_FALSE(doc->isLoaded()) << "a buffer of the share was read";
		session.close(doc);
	}
	// the rule itself: device names, streams, device namespaces, and the folders it allows
	const QString graphics = QString::fromStdString(project.graphics());
	const CModelFileAccess access(graphics + "/models/a.gltf", graphics);
	QString reason;
	EXPECT_TRUE(access.allowed(graphics + "/models/a.bin", reason)) << reason.toStdString();
	EXPECT_TRUE(access.allowed(graphics + "/models/../shared/b.bin", reason)) << reason.toStdString();
	EXPECT_FALSE(access.allowed(graphics + "/../c.bin", reason));
	EXPECT_FALSE(access.allowed(graphics + "/models/a.bin:hidden", reason));
	// network shares and device namespaces: two separators at the start only
	for (const char *network : { "\\\\.\\COM1", "\\\\?\\C:\\a.bin", "//server/share/a.bin", "\\\\server\\share\\a.bin", "  //server/share/a.bin" })
	{
		EXPECT_FALSE(access.allowed(network, reason)) << network;
		EXPECT_TRUE(reason.contains("network or device path")) << network << ": " << reason.toStdString();
	}
	// doubled separators inside a path are one, as the importer's fallback gives them
	EXPECT_TRUE(access.allowed(graphics + "/models//ok.bin", reason)) << reason.toStdString();
	EXPECT_TRUE(access.allowed(graphics + "/models///ok.bin", reason)) << reason.toStdString();
	EXPECT_FALSE(access.allowed(graphics + "//..//..//c.bin", reason));
	// device names, with or without an extension, after the trimming of the system
	for (const char *name : { "NUL", "NUL.bin", "nul .bin", "con.tar.gz", "COM1", "lpt9.txt", "AuX", "prn. ", "conin$", "COM\xc2\xb9.bin" })
	{
		EXPECT_FALSE(access.allowed(graphics + "/models/" + QString::fromUtf8(name), reason)) << name;
		EXPECT_TRUE(reason.contains("device name")) << name << ": " << reason.toStdString();
	}
	EXPECT_FALSE(access.allowed(graphics + "/models/nul/a.bin", reason)) << "a device name as a folder";
	for (const char *name : { "console.bin", "nullable.bin", "com.bin", "lpt10.bin", "auxiliary.txt" })
		EXPECT_TRUE(access.allowed(graphics + "/models/" + QString::fromUtf8(name), reason)) << name << ": " << reason.toStdString();
	// a drive-relative path ('C:name', in the current folder of drive C) and a stream
	EXPECT_FALSE(access.allowed("C:ok.bin", reason));
	EXPECT_TRUE(reason.contains("another drive")) << reason.toStdString();
	EXPECT_FALSE(access.allowed(graphics + "/models/C:ok.bin", reason));
#ifdef Q_OS_WIN
	// mixed separators
	EXPECT_TRUE(access.allowed(QDir::toNativeSeparators(graphics) + "\\models/ok.bin", reason)) << reason.toStdString();
	EXPECT_FALSE(access.allowed(QDir::toNativeSeparators(graphics) + "\\models/..\\../c.bin", reason));
	// trailing dots and spaces, which the system drops: a part that keeps a name is that name, one that keeps none is
	// refused ('...', '.. ')
	EXPECT_TRUE(access.allowed(graphics + "/models/ok.bin. ", reason)) << reason.toStdString();
	EXPECT_TRUE(access.allowed(graphics + "/models. /ok.bin", reason)) << reason.toStdString();
	EXPECT_FALSE(access.allowed(graphics + "/models/.../ok.bin", reason));
	EXPECT_FALSE(access.allowed(graphics + "/models/.. /../c.bin", reason));
	// short (8.3) names: the folder of the model by its short name is that folder; a folder outside by its short
	// name is outside
	{
		const auto shortName = [](const QString &path) {
			const std::wstring wide = QDir::toNativeSeparators(path).toStdWString();
			wchar_t buffer[MAX_PATH];
			const DWORD length = GetShortPathNameW(wide.c_str(), buffer, MAX_PATH);
			return length > 0 && length < MAX_PATH ? QString::fromWCharArray(buffer, (int)length) : QString();
		};
		const QString shortModels = shortName(graphics + "/models");
		const QString shortOutside = shortName(outsideFolder);
		if (shortModels.isEmpty() || QDir::fromNativeSeparators(shortModels).compare(graphics + "/models", Qt::CaseInsensitive) == 0)
		{
			std::cout << "note: the volume makes no short names, the short name cases are not exercised" << std::endl;
		}
		else
		{
			EXPECT_TRUE(access.allowed(shortModels + "\\ok.bin", reason)) << shortModels.toStdString() << ": " << reason.toStdString();
			EXPECT_FALSE(access.allowed(shortOutside + "\\outside.bin", reason)) << shortOutside.toStdString();
		}
	}
#endif
	const CModelFileAccess alone(graphics + "/models/a.gltf", QString());
	EXPECT_FALSE(alone.allowed(graphics + "/shared/b.bin", reason)) << "without a project, the folder of the model only";
}

/// A glTF whose NeL data is kept in its sidecar: an assignment is still written into the model file. The notes, the
/// storage note and the save targets say so; a read-only model file refuses the assignment up front; both files are
/// watched for changes on disk.
TEST(CUTMtledDocSceneAssimp, GltfAssignmentsGoIntoTheModelFileWithTheDataInTheSidecar)
{
	CScratchProject project("doc_scene_gltf_two_files");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	const bool preferred = preferredMetadataStorage();
	setPreferredMetadataStorage(false);
	const std::string path = project.write("model.gltf", sceneGltf());
	CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
	setPreferredMetadataStorage(preferred);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const QString model = QString::fromStdString(path), sidecar = doc->sidecarPath();
	ASSERT_FALSE(doc->metadataStorage().InFile);
	EXPECT_TRUE(doc->metadataStorage().Note.contains("Material assignments are always written into the model file 'model.gltf'"))
	    << doc->metadataStorage().Note.toStdString();
	EXPECT_TRUE(doc->metadataStorage().Targets.contains(QFileInfo(sidecar).fileName())) << doc->metadataStorage().Targets.toStdString();
	EXPECT_TRUE(doc->metadataStorage().Targets.contains("material assignments into the model file 'model.gltf'"));
	const TSceneNodeId a = nodeNamed(*doc, "A");
	const TNodeId wood = materialNamed(*doc, "Wood");
	ASSERT_NE(NoSceneNode, a);
	ASSERT_NE(NoNode, wood);

	// a read-only model file: refused up front, the sidecar writable or not
	QString error;
	const QFileDevice::Permissions permissions = QFile::permissions(model);
	ASSERT_TRUE(QFile::setPermissions(model, QFileDevice::ReadOwner | QFileDevice::ReadUser | QFileDevice::ReadGroup | QFileDevice::ReadOther));
	EXPECT_FALSE(doc->canAssignMaterial(a, -1, wood, &error));
	EXPECT_TRUE(error.contains("'model.gltf' is read-only, and a material assignment is always written into the model file")) << error.toStdString();
	EXPECT_FALSE(doc->assignMaterial(std::vector<TSceneNodeId>(1, a), wood, -1, &error));
	EXPECT_EQ(0, doc->undoStack()->count());
	ASSERT_TRUE(QFile::setPermissions(model, permissions));

	// an assignment alone: the model file is written, the sidecar is not, and the note says so
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, a), wood, -1, &error)) << error.toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_FALSE(QFileInfo::exists(sidecar));
	ASSERT_FALSE(doc->saveNotes().isEmpty());
	EXPECT_TRUE(doc->saveNotes().join(" ").contains("into the model file 'model.gltf'")) << doc->saveNotes().join(" | ").toStdString();
	EXPECT_FALSE(doc->changedOnDisk()) << "the stamp of the model file follows the save";

	// an edit and an assignment (Wood to the primitive of C without a material; Stone is on no primitive of the saved
	// file now): both files, named in the notes
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_pSelfIllumAmount), CParamValue::fromFloat(0.25f)));
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, nodeNamed(*doc, "C")), wood, 1, &error)) << error.toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_TRUE(QFileInfo::exists(sidecar));
	const QString notes = doc->saveNotes().join(" ");
	EXPECT_TRUE(notes.contains("'model.gltf'") && notes.contains(QString("'%1'").arg(QFileInfo(sidecar).fileName()))) << notes.toStdString();
	EXPECT_FALSE(doc->changedOnDisk()) << "the stamps of both files follow the save";
	// another program writes either file: the next save sees it
	{
		QFile out(sidecar);
		ASSERT_TRUE(out.open(QIODevice::Append));
		out.write(" ");
	}
	QString what;
	EXPECT_TRUE(doc->changedOnDisk(&what));
	EXPECT_TRUE(what.contains(QFileInfo(sidecar).fileName())) << what.toStdString();

	session.close(doc);

	// an edit and an assignment made while the file could be written, saved once it is read-only: refused at the save,
	// nothing written (the model file is written first, the sidecar after it)
	const std::string secondPath = project.write("second.gltf", sceneGltf());
	const QString second = QString::fromStdString(secondPath);
	CSession again;
	ASSERT_TRUE(project.initSession(again));
	setPreferredMetadataStorage(false);
	doc = again.open(second, OpenBlocking);
	setPreferredMetadataStorage(preferred);
	ASSERT_TRUE(doc && doc->isLoaded());
	ASSERT_FALSE(doc->metadataStorage().InFile);
	ASSERT_TRUE(doc->setParam(materialNamed(*doc, "Wood"), CParamKey(P_pSelfIllumAmount), CParamValue::fromFloat(0.5f)));
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, nodeNamed(*doc, "A")), materialNamed(*doc, "Wood"), -1, &error)) << error.toStdString();
	ASSERT_EQ(2, doc->undoStack()->count()) << "the edit and the assignment";
	const QString secondSidecar = doc->sidecarPath();
	const std::string modelBefore = fileText(secondPath);
	ASSERT_TRUE(QFile::setPermissions(second, QFileDevice::ReadOwner | QFileDevice::ReadUser | QFileDevice::ReadGroup | QFileDevice::ReadOther));
	EXPECT_EQ(SaveFailed, doc->save(SaveIfUnchangedOnDisk, &error));
	EXPECT_TRUE(error.contains("read-only")) << error.toStdString();
	EXPECT_FALSE(QFileInfo::exists(secondSidecar)) << "the model file is written first: the sidecar waits for it";
	EXPECT_TRUE(fileText(secondPath) == modelBefore);
	ASSERT_TRUE(QFile::setPermissions(second, permissions));
	again.close(doc);
}

TEST(CUTMtledDocSceneAssimp, GlbAssignSave)
{
	assignAndSaveGltf("model.glb", true);
}

TEST(CUTMtledDocSceneAssimp, GltfRebuildAfterAssignedSave)
{
	rebuildAfterAssignedSave("model.gltf", false);
}

TEST(CUTMtledDocSceneAssimp, GlbRebuildAfterAssignedSave)
{
	rebuildAfterAssignedSave("model.glb", true);
}

TEST(CUTMtledDocSceneAssimp, UnnamedMaterialsAndTwoNodesOfOneName)
{
	CScratchProject project("doc_scene_unnamed");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(1);
	const std::string original = gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"A\",\"mesh\":1}", "{},{}", meshMaterials, "0,1");
	const std::string path = project.write("model.gltf", original);
	CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const std::vector<TSceneNodeId> top = doc->sceneTopLevel();
	ASSERT_EQ(2u, top.size());
	const SSceneNode *first = doc->sceneNode(top[0]), *second = doc->sceneNode(top[1]);
	// the import builds the first node of the name only: the second shows no shape, not the first one's
	EXPECT_EQ(1u, first->Shapes.size());
	EXPECT_TRUE(second->Shapes.empty()) << toUtf8(second->ExportText);
	EXPECT_TRUE(second->Export & ExportNoShape);
	ASSERT_EQ(1u, first->Primitives.size());
	ASSERT_EQ(1u, second->Primitives.size());
	const TNodeId other = second->Primitives[0].Material;
	ASSERT_NE(NoNode, other);
	ASSERT_NE(first->Primitives[0].Material, other);

	// materials without names have no sidecar entry: the save writes the model file alone
	QString error;
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, top[0]), other, -1, &error)) << error.toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	const std::string written = fileText(path);
	EXPECT_NE(original, written);
	EXPECT_NE(std::string::npos, written.find("\"indices\":2,\"material\":1}]},{")) << written.substr(0, 600);
	session.close(doc);
}

TEST(CUTMtledDocSceneAssimp, ObjTakesNoAssignment)
{
	CScratchProject project("doc_scene_obj");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	project.write("model.mtl", mtlText(false) + "\nnewmtl Unused\nKd 1 0 0\n");
	const std::string path = project.write("model.obj", objText(false));
	CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const TSceneNodeId box = nodeNamed(*doc, "Box");
	ASSERT_NE(NoSceneNode, box);
	ASSERT_FALSE(doc->sceneNode(box)->Primitives.empty());
	EXPECT_EQ(-1, doc->sceneNode(box)->Primitives[0].FileMesh);
	QString error;
	EXPECT_FALSE(doc->canAssignMaterial(box, 0, materialNamed(*doc, "Stone"), &error));
	EXPECT_TRUE(error.contains("only for glTF")) << error.toStdString();
	// what the OBJ importer keeps of a material no face uses
	const TNodeId unused = materialNamed(*doc, "Unused");
	std::cout << "  OBJ: the material no face uses is " << (unused != NoNode ? "in the import: " + toUtf8(doc->materialUseText(unused)) : std::string("not in the import"))
	          << std::endl;
	session.close(doc);
}

TEST(CUTMtledDocSceneAssimp, ConverterGltfTakesNoAssignment)
{
	const char *dir = getenv("NEL_GLTF_SAMPLE_DIR");
	if (!dir || !*dir)
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	std::string smallest;
	sint64 size = -1;
	for (const std::string &f : files)
	{
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(f)) != "gltf")
			continue;
		const sint64 s = (sint64)NLMISC::CFile::getFileSize(f);
		if (size < 0 || s < size)
		{
			size = s;
			smallest = f;
		}
	}
	ASSERT_FALSE(smallest.empty());
	std::vector<std::pair<sint64, std::string>> sized;
	for (const std::string &f : files)
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(f)) == "gltf")
			sized.push_back(std::make_pair((sint64)NLMISC::CFile::getFileSize(f), f));
	std::sort(sized.begin(), sized.end());
	CScratchProject project("doc_scene_converter");
	bool tested = false;
	for (size_t f = 0; f < sized.size() && f < 40 && !tested; ++f)
	{
		CSession session;
		ASSERT_TRUE(project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(sized[f].second), OpenBlocking);
		if (!doc || !doc->isLoaded())
			continue;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			const SSceneNode *n = doc->sceneNode(id);
			if (n->Primitives.empty() || doc->materialList().empty())
				continue;
			QString error;
			EXPECT_FALSE(doc->canAssignMaterial(id, 0, doc->materialList()[0], &error));
			EXPECT_TRUE(error.contains("saved from a .max file")) << error.toStdString();
			std::cout << "  " << NLMISC::CFile::getFilename(sized[f].second) << " '" << toUtf8(n->Name) << "': " << toUtf8(n->ExportText) << std::endl;
			tested = true;
			break;
		}
		session.close(doc);
	}
	EXPECT_TRUE(tested) << "a sample of the .max converter with a mesh";
}

#endif // NL_MTLED_WITH_ASSIMP
