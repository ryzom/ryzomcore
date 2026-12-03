/**
 * \file ut_mtled_doc_node_props.test.cpp
 * \brief The NeL properties of the nodes of a .max file through the document: every row of the property
 * table stored, saved, read back by the library and by a load of its own, and taken out again byte for
 * byte; what the export makes of a node following an edit; the names a property refers to.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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
#include <iostream>
#include <limits>
#include <map>
#include <set>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/pipeline/asset_paths.h>

#include "doc/document.h"
#include "doc/node_props.h"
#include "doc/session.h"

#include "doc_test_util.h"

#ifdef NL_MTLED_WITH_MAX

#include "doc/backend_max.h"

#include "../../../pipeline_max/max_document.h"
#include "../../../pipeline_max/scene.h"
#include "../../../pipeline_max/builtin/node_impl.h"
#include "../../../pipeline_max_export_common/node_props.h"

using namespace NLMTLDOC;
using namespace NLSCENEPROPS;
using namespace MTLEDTEST;

namespace {

#define PROPS_TABLE "stuff/fyros/decors/constructions/fy_acc_table_b.max"
#define PROPS_BUILDING "stuff/fyros/decors/constructions/fy_cn_smokehouse.max"
#define PROPS_CHARACTER "stuff/matis/agents/actors/female/ma_hof_caster01.max"
#define PROPS_LIGO "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max"
#define PROPS_TREE "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max"

std::vector<uint8> bytesOf(const std::string &path)
{
	std::vector<uint8> b;
	std::string err;
	PIPELINE::MAX::readFileBytes(path, b, err);
	return b;
}

/// A value of the type of a row that is not its default and that a .max file stores as it is given (\a variant:
/// another one of them)
CPropValue otherValue(TNodeProp prop, uint variant)
{
	const SNodePropDesc &desc = nodePropDesc(prop);
	const CPropValue def = nodePropDefault(prop);
	switch (desc.Type)
	{
	case PropBool:
		return CPropValue::fromBool(!def.asBool());
	case PropInt: {
		sint32 v = def.asInt() + 1 + (sint32)variant;
		if (desc.Min != 0 || desc.Max != 0)
			v = v > (sint32)desc.Max ? (sint32)desc.Min : v;
		return CPropValue::fromInt(v);
	}
	case PropEnum: {
		std::vector<std::string> items;
		nodePropItems(prop, items);
		const sint32 v = items.empty() ? def.asInt() + 1 : (def.asInt() + 1 + (sint32)variant) % (sint32)items.size();
		return CPropValue::fromInt(v == def.asInt() ? (v + 1) % (sint32)items.size() : v);
	}
	case PropFloat: {
		float v = def.asFloat() + 0.25f + 0.5f * (float)variant;
		if ((desc.Min != 0 || desc.Max != 0) && v > (float)desc.Max)
			v = (float)desc.Min + 0.125f;
		return CPropValue::fromFloat(v);
	}
	case PropString:
		return CPropValue::fromString(variant ? "another name" : "name");
	case PropColor:
		return CPropValue::fromColor(NLMISC::CRGBA(12, 200, (uint8)(34 + variant), 255));
	case PropStringList: {
		std::vector<std::string> names;
		for (uint i = 0; i < 1 + variant * 2; ++i)
			names.push_back(NLMISC::toString("lod_%u", i));
		return CPropValue::fromStringList(names);
	}
	}
	return CPropValue();
}

class CUTMtledDocNodeProps : public testing::Test
{
protected:
	CUTMtledDocNodeProps()
	    : m_Scratch("doc_node_props")
	{
	}

	void SetUp() override
	{
		m_Graphics = graphicsDir();
		if (m_Graphics.empty())
			GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
		m_Root = NLPIPELINE::CAssetPaths::findProjectRoot(m_Graphics);
	}

	bool init(CSession &session, bool everything = true)
	{
		session.setProbing(false);
		// as the window loads: every geometry node, so that a node the export leaves out has a shape too
		SDocumentOptions options;
		options.AllGeometryNodes = everything;
		session.setOptions(options);
		QString error;
		const bool ok = session.useProject(QString::fromStdString(m_Root), QString::fromStdString(m_Graphics), &error);
		EXPECT_TRUE(ok) << error.toStdString();
		return ok;
	}

	CDocument *openCopy(CSession &session, const char *rel, std::string &copy)
	{
		copy = m_Scratch.dir() + "files/" + NLMISC::CFile::getFilename(rel);
		NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
		if (NLMISC::CFile::fileExists(copy)) NLMISC::CFile::deleteFile(copy);
		if (NLMISC::CFile::fileExists(copy + ".bak")) NLMISC::CFile::deleteFile(copy + ".bak");
		if (!NLMISC::CFile::copyFile(copy, m_Graphics + rel))
		{
			ADD_FAILURE() << "cannot copy " << rel;
			return nullptr;
		}
		CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
		EXPECT_TRUE(doc && doc->isLoaded()) << rel << ": " << (doc ? doc->lastMessage().toStdString() : std::string());
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	static TSceneNodeId nodeNamed(const CDocument *doc, const char *name)
	{
		for (TSceneNodeId id : doc->sceneNodeIds())
			if (doc->sceneNode(id)->Name.compare(QString::fromUtf8(name), Qt::CaseInsensitive) == 0)
				return id;
		return NoSceneNode;
	}

	/// What the nodes of a saved file store, read by the library alone: by the name of the node (the first of a name)
	static std::map<std::string, CNodePropValues> libraryRead(const std::string &path)
	{
		std::map<std::string, CNodePropValues> result;
		PIPELINE::MAX::CMaxDocument document;
		std::string err;
		if (!document.load(path, err, false))
		{
			ADD_FAILURE() << path << ": " << err;
			return result;
		}
		PIPELINE::MAX::CSceneClassContainer *container = document.scene()->container();
		for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(it->second);
			if (!node)
				continue;
			const std::string name = ucstring(node->userName()).toUtf8();
			if (result.count(name))
				continue;
			const NODEPROPS::CMaxNodeProps props(node);
			CNodePropValues values;
			for (uint p = 0; p < (uint)NodePropCount; ++p)
			{
				CPropValue value;
				if (props.stored((TNodeProp)p, value))
					values.setState((TNodeProp)p, SNodePropState(value));
			}
			result[name] = values;
		}
		return result;
	}

	CScratchDir m_Scratch;
	std::string m_Graphics;
	std::string m_Root;
};

} // namespace

// Every row of the table, on the first node of each file the export reads it on: stored through the document, saved
// (the save reads every row of every node back), read from the saved file by the library and by a load of its own,
// and after an undo of every edit the file is the one from before, byte for byte. A row added to the table is covered.
TEST_F(CUTMtledDocNodeProps, EveryRowIsStoredSavedAndTakenOutAgain)
{
	std::set<TNodeProp> covered;
	for (const char *rel : { PROPS_TABLE, PROPS_BUILDING, PROPS_CHARACTER, PROPS_LIGO })
	{
		SCOPED_TRACE(rel);
		CSession session;
		ASSERT_TRUE(init(session));
		std::string copy;
		CDocument *doc = openCopy(session, rel, copy);
		ASSERT_TRUE(doc);
		ASSERT_TRUE(doc->capabilities().CanEditNodeProps);
		const std::vector<uint8> original = bytesOf(copy);
		// the load reads what the library reads
		const std::map<std::string, CNodePropValues> before = libraryRead(copy);
		uint storing = 0;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			std::map<std::string, CNodePropValues>::const_iterator it = before.find(toUtf8(doc->sceneNode(id)->Name));
			ASSERT_TRUE(it != before.end());
			if (nodeNamed(doc, toUtf8(doc->sceneNode(id)->Name).c_str()) != id)
				continue;
			EXPECT_TRUE(*doc->nodeProps(id) == it->second) << "node " << toUtf8(doc->sceneNode(id)->Name);
			storing += doc->nodeProps(id)->empty() ? 0 : 1;
		}
		std::vector<std::pair<TSceneNodeId, TNodeProp>> edits;
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			const TNodeProp prop = (TNodeProp)p;
			for (TSceneNodeId id : doc->sceneNodeIds())
			{
				const SSceneNode *n = doc->sceneNode(id);
				// (a node of a name of its own: the library's read above is by name)
				if (!nodePropApplies(*n, prop) || !doc->canEditNodeProp(id, prop) || nodeNamed(doc, toUtf8(n->Name).c_str()) != id)
					continue;
				CPropValue value = otherValue(prop, 0);
				if (doc->nodeProps(id)->value(prop) == value)
					value = otherValue(prop, 1);
				QString error;
				ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, id), prop, value, 0, &error))
				    << nodePropDesc(prop).Key << " on " << toUtf8(n->Name) << ": " << error.toStdString();
				EXPECT_TRUE(doc->nodeProps(id)->state(prop) == SNodePropState(value)) << nodePropDesc(prop).Key;
				EXPECT_TRUE(doc->nodePropsEdited(id));
				edits.push_back(std::make_pair(id, prop));
				covered.insert(prop);
				break;
			}
		}
		std::cout << "  " << rel << ": " << doc->sceneNodeIds().size() << " nodes, " << storing << " store properties; " << edits.size() << " rows edited"
		          << std::endl;
		ASSERT_FALSE(edits.empty());
		// the view follows without a failure, whatever the values make of the shapes
		QString error;
		EXPECT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		const std::map<TSceneNodeId, CNodePropValues> edited = [&]() {
			std::map<TSceneNodeId, CNodePropValues> all;
			for (TSceneNodeId id : doc->sceneNodeIds())
				all[id] = *doc->nodeProps(id);
			return all;
		}();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_FALSE(doc->isDirty());
		EXPECT_FALSE(bytesOf(copy) == original);
		// the library reads the saved file as the document has it
		const std::map<std::string, CNodePropValues> after = libraryRead(copy);
		for (const std::pair<TSceneNodeId, TNodeProp> &e : edits)
		{
			std::map<std::string, CNodePropValues>::const_iterator it = after.find(toUtf8(doc->sceneNode(e.first)->Name));
			ASSERT_TRUE(it != after.end());
			EXPECT_TRUE(it->second.state(e.second) == edited.at(e.first).state(e.second)) << nodePropDesc(e.second).Key;
		}
		// and a load of its own gives every node what the document has
		{
			CSession other;
			ASSERT_TRUE(init(other));
			CDocument *reloaded = other.open(doc->path(), OpenBlocking);
			ASSERT_TRUE(reloaded && reloaded->isLoaded());
			ASSERT_EQ(doc->sceneNodeIds().size(), reloaded->sceneNodeIds().size());
			for (TSceneNodeId id : doc->sceneNodeIds())
				EXPECT_TRUE(*reloaded->nodeProps(id) == edited.at(id)) << "node " << toUtf8(doc->sceneNode(id)->Name);
			other.close(reloaded);
		}
		// every edit undone: the file from before
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		for (const std::pair<TSceneNodeId, TNodeProp> &e : edits)
			EXPECT_TRUE(doc->nodeProps(e.first)->state(e.second) == before.at(toUtf8(doc->sceneNode(e.first)->Name)).state(e.second))
			    << nodePropDesc(e.second).Key;
		EXPECT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_TRUE(bytesOf(copy) == original) << "undoing every edit and saving does not give the original file";
		session.close(doc);
	}
	// every row a .max file stores and the export reads on some node was edited
	for (uint p = 0; p < (uint)NodePropCount; ++p)
	{
		const SNodePropDesc &desc = nodePropDesc((TNodeProp)p);
		const bool expected = desc.MaxSubId != 0 && desc.Kinds != 0;
		EXPECT_EQ(expected, covered.count((TNodeProp)p) != 0) << desc.Key;
	}
}

// What the export makes of a node follows an edit of its switches: the words of the Scene panel, the role of its
// shape in the view, and the top level of the materials; an undo gives the node as it was loaded
TEST_F(CUTMtledDocNodeProps, TheSceneFollowsTheSwitchesOfANode)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TABLE, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId id = nodeNamed(doc, "FY_Acc_Table_B_1");
	ASSERT_NE(NoSceneNode, id);
	const SSceneNode loaded = *doc->sceneNode(id);
	ASSERT_TRUE(loaded.Export & ExportShape) << loaded.ExportText.toStdString();
	ASSERT_EQ(1u, loaded.Shapes.size());
	const int shape = loaded.Shapes[0];
	ASSERT_EQ(ShapeExported, doc->shapes()[shape].Role);
	const size_t shapeCount = doc->shapes().size();
	const std::vector<TSceneNodeId> one(1, id);
	int changed = 0, described = 0, rebuilt = 0;
	QObject::connect(doc, &CDocument::nodePropsChanged, [&changed]() { ++changed; });
	QObject::connect(doc, &CDocument::sceneNodesChanged, [&described]() { ++described; });
	QObject::connect(doc, &CDocument::shapesRebuilt, [&rebuilt]() { ++rebuilt; });

	QString error;
	ASSERT_TRUE(doc->setNodeProp(one, DontExport, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	EXPECT_EQ("Don't export the shape on 'FY_Acc_Table_B_1'", doc->undoStack()->undoText().toStdString());
	EXPECT_EQ(1, changed);
	EXPECT_TRUE(doc->rebuildPending());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(1, described);
	EXPECT_EQ(1, rebuilt);
	EXPECT_TRUE(doc->sceneNode(id)->Export & ExportFlaggedOff);
	EXPECT_FALSE(doc->sceneNode(id)->Export & ExportShape);
	EXPECT_TRUE(doc->sceneNode(id)->ExportText.contains("flagged not to export")) << doc->sceneNode(id)->ExportText.toStdString();
	EXPECT_FALSE(doc->sceneNode(id)->ShapeProcess);
	EXPECT_EQ(ShapeNotExported, doc->shapes()[shape].Role);
	EXPECT_TRUE(doc->shapes()[shape].Shape != nullptr);
	EXPECT_EQ(shapeCount, doc->shapes().size());

	// a collision mesh: the role of the shape in the view
	ASSERT_TRUE(doc->setNodeProp(one, Collision, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNode(id)->Export & ExportCollision);
	EXPECT_EQ(ShapeCollision, doc->shapes()[shape].Role);

	doc->undoStack()->undo();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	QString difference;
	EXPECT_TRUE(doc->sceneNode(id)->sameContent(loaded, &difference)) << difference.toStdString();
	EXPECT_EQ(loaded.Shapes, doc->sceneNode(id)->Shapes);
	EXPECT_EQ(ShapeExported, doc->shapes()[shape].Role);
	EXPECT_TRUE(doc->shapes()[shape].Shape != nullptr);
	EXPECT_FALSE(doc->nodePropsEdited(id));
	session.close(doc);
}

// The LOD list of a node: a node taken out of it gets a shape of its own, a node put into it loses its own, and a
// name no node has is said beside the property
TEST_F(CUTMtledDocNodeProps, TheLodListDecidesWhichNodesHaveAShapeOfTheirOwn)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	const std::vector<uint8> original = bytesOf(copy);
	const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A");
	const TSceneNodeId lod = nodeNamed(doc, "FY_S2_palmtreeA_X");
	ASSERT_NE(NoSceneNode, tree);
	ASSERT_NE(NoSceneNode, lod);
	const std::vector<std::string> names = doc->nodeProps(tree)->value(LodNames).asStringList();
	ASSERT_EQ(1u, names.size());
	EXPECT_EQ(tree, doc->sceneNode(lod)->LodOf);
	EXPECT_TRUE(doc->nodePropProblems(tree).empty());
	const size_t shapeCount = doc->shapes().size();
	const std::vector<int> lodShapes = doc->sceneNode(lod)->Shapes;

	// the list emptied: the LOD node is a node of its own now, with a new shape at the end of the document's
	QString error;
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(std::vector<std::string>()), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(NoSceneNode, doc->sceneNode(lod)->LodOf);
	EXPECT_FALSE(doc->sceneNode(lod)->Export & ExportLod);
	ASSERT_EQ(shapeCount + 1, doc->shapes().size());
	ASSERT_EQ(1u, doc->sceneNode(lod)->Shapes.size());
	EXPECT_EQ((int)shapeCount, doc->sceneNode(lod)->Shapes[0]);
	EXPECT_TRUE(doc->shapes()[shapeCount].Shape != nullptr);
	EXPECT_EQ((TSceneNodeId)lod, doc->nodeOfShape((int)shapeCount));

	// back in the list: its own shape goes, the shape of the tree has its slot again
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(tree, doc->sceneNode(lod)->LodOf);
	EXPECT_EQ(shapeCount + 1, doc->shapes().size());
	EXPECT_TRUE(doc->shapes()[shapeCount].Shape == nullptr);
	EXPECT_FALSE(doc->shapes()[shapeCount].SkipReason.isEmpty());

	// a name no node has: a problem of the property, and the export words of the tree
	std::vector<std::string> wrong = names;
	wrong.push_back("no_such_node");
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(wrong), 0, &error)) << error.toStdString();
	const std::vector<SNodePropProblem> problems = doc->nodePropProblems(tree);
	ASSERT_EQ(1u, problems.size());
	EXPECT_EQ(LodNames, problems[0].Prop);
	EXPECT_TRUE(problems[0].Text.contains("'no_such_node'")) << problems[0].Text.toStdString();
	doc->undoStack()->undo();
	EXPECT_TRUE(doc->nodePropProblems(tree).empty());

	// an empty name, and more names than the list holds, are refused with the reason
	EXPECT_FALSE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(std::vector<std::string>(1, std::string())), 0, &error));
	EXPECT_FALSE(error.isEmpty());
	EXPECT_FALSE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(std::vector<std::string>(11, "a")), 0, &error));
	EXPECT_FALSE(doc->isDirty());

	// saved with the list emptied, then with the edit undone: the file from before
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(std::vector<std::string>()), 0, &error))
	    << error.toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_FALSE(bytesOf(copy) == original);
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->isDirty());
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_TRUE(bytesOf(copy) == original) << "the LOD list put back and saved does not give the original file";
	session.close(doc);
}

// A node put into the LOD list of another loses its own shape, and gets none back from the edits of its material or the
// assignments that follow; out of the list again (by Remove, by undo) it gives its own shape as the load built it. The
// redo of the LOD edit takes it again.
TEST_F(CUTMtledDocNodeProps, ALodNodeHasNoShapeOfItsOwnUntilItLeavesTheList)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	// two meshes the export writes a shape of, each with a shape of its own and a material
	std::vector<TSceneNodeId> meshes;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *n = doc->sceneNode(id);
		if (n->Kind != SceneNodeMesh || !(n->Export & ExportShape) || n->LodOf != NoSceneNode || n->Shapes.size() != 1 || n->Material == NoNode
		    || !doc->nodeProps(id)->value(LodNames).asStringList().empty() || doc->shapes()[n->Shapes[0]].Role != ShapeExported)
			continue;
		if (nodeNamed(doc, toUtf8(n->Name).c_str()) != id)
			continue;
		meshes.push_back(id);
		if (meshes.size() == 2)
			break;
	}
	ASSERT_EQ(2u, meshes.size()) << "the file has two meshes with a shape of their own";
	const TSceneNodeId master = meshes[0], lod = meshes[1];
	const SSceneNode loaded = *doc->sceneNode(lod);
	const int own = loaded.Shapes[0];
	const SDocShape loadedShape = doc->shapes()[own];
	ASSERT_TRUE(loadedShape.Shape != nullptr);
	const std::vector<TSceneNodeId> masterOnly(1, master);
	// another material the node can take
	TNodeId other = NoNode;
	for (TNodeId id : doc->materialList())
		if (other == NoNode && id != loaded.Material && doc->canAssignMaterial(lod, -1, id))
			other = id;
	ASSERT_NE(NoNode, other);
	QString error;

	// no shape of its own, in the document and in what the view and the material uses read of it
	const auto noOwnShape = [&](const char *after) {
		SCOPED_TRACE(after);
		const SSceneNode *n = doc->sceneNode(lod);
		EXPECT_EQ(master, n->LodOf);
		EXPECT_TRUE(n->Export & ExportLod) << n->ExportText.toStdString();
		EXPECT_FALSE(n->Export & ExportShape) << n->ExportText.toStdString();
		EXPECT_TRUE(doc->shapes()[own].Shape == nullptr) << "the LOD node has a shape of its own again: " << doc->shapes()[own].ClassName.toStdString() << ", "
		                                                 << shapeRoleName(doc->shapes()[own].Role);
		EXPECT_TRUE(std::find(n->Shapes.begin(), n->Shapes.end(), own) == n->Shapes.end()) << "the node still names its own shape";
		EXPECT_EQ(NoSceneNode, doc->nodeOfShape(own));
		const std::vector<int> using_ = doc->shapesUsing(n->Material);
		EXPECT_TRUE(std::find(using_.begin(), using_.end(), own) == using_.end()) << "the emptied shape still reads the material";
		// the multi-LOD shape of the master draws it
		ASSERT_FALSE(doc->sceneNode(master)->Shapes.empty());
		EXPECT_TRUE(doc->shapes()[doc->sceneNode(master)->Shapes[0]].Shape != nullptr);
	};
	// its own shape, as the load built it
	const auto ownShape = [&](const char *after) {
		SCOPED_TRACE(after);
		const SSceneNode *n = doc->sceneNode(lod);
		EXPECT_EQ(NoSceneNode, n->LodOf);
		EXPECT_TRUE(n->Export & ExportShape) << n->ExportText.toStdString();
		EXPECT_TRUE(n->ExportText.startsWith("a shape")) << n->ExportText.toStdString();
		EXPECT_TRUE(n->ShapeProcess);
		EXPECT_TRUE(std::find(n->Shapes.begin(), n->Shapes.end(), own) != n->Shapes.end());
		EXPECT_EQ(lod, doc->nodeOfShape(own));
		const SDocShape &shape = doc->shapes()[own];
		EXPECT_TRUE(shape.Shape != nullptr) << shape.SkipReason.toStdString();
		EXPECT_EQ(ShapeExported, shape.Role) << shapeRoleName(shape.Role);
		EXPECT_EQ(loadedShape.ClassName.toStdString(), shape.ClassName.toStdString());
		EXPECT_EQ(loadedShape.HasAnimation, shape.HasAnimation);
		EXPECT_TRUE(shape.SkipReason.isEmpty()) << shape.SkipReason.toStdString();
	};

	ASSERT_TRUE(doc->setNodeProp(masterOnly, LodNames, CPropValue::fromStringList(std::vector<std::string>(1, toUtf8(loaded.Name))), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	noOwnShape("the LOD list edit");
	// an edit of its material that builds the shapes again, an assignment to it, and an edit of another row of the master
	ASSERT_TRUE(doc->rename(loaded.Material, "renamed by the test", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	noOwnShape("an edit of its material");
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, lod), other, -1, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	noOwnShape("an assignment");
	ASSERT_TRUE(doc->setNodeProp(masterOnly, LodDistMax, CPropValue::fromFloat(321.f), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	noOwnShape("an edit of the master");

	// taken out of the list again, as Remove of the page does
	ASSERT_TRUE(doc->setNodeProp(masterOnly, LodNames, CPropValue::fromStringList(std::vector<std::string>()), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ownShape("Remove");

	// every step undone, one by one: the node is a LOD again until the LOD edit itself is undone
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	noOwnShape("the undo of Remove");
	for (int step = 0; step < 3; ++step)
	{
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		noOwnShape("an undo of the edits in the list");
	}
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ownShape("the undo of the LOD list edit");
	EXPECT_FALSE(doc->isDirty());
	// the redo of the LOD edit, and its undo
	doc->undoStack()->redo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	noOwnShape("the redo of the LOD list edit");
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ownShape("the undo of the redo");
	QString difference;
	EXPECT_TRUE(doc->sceneNode(lod)->sameContent(loaded, &difference)) << difference.toStdString();
	session.close(doc);
}

// One edit over several nodes is one step; a row the export does not read on a node leaves that node as it is; the
// accelerator entry holds eight rows, which are stored together and taken out together; an edit of a gesture merges
TEST_F(CUTMtledDocNodeProps, SeveralNodesOneStepAndTheRowsOfOneEntry)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	const std::vector<uint8> original = bytesOf(copy);
	std::vector<TSceneNodeId> meshes, others;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *n = doc->sceneNode(id);
		if (n->Kind == SceneNodeMesh && meshes.size() < 3)
			meshes.push_back(id);
		else if (!(n->PropKinds & KindGeometry) && others.empty())
			others.push_back(id);
	}
	ASSERT_EQ(3u, meshes.size());
	std::vector<TSceneNodeId> all = meshes;
	all.insert(all.end(), others.begin(), others.end());

	QString error;
	const int count = doc->undoStack()->count();
	// (the dialog of the plugin wrote every entry on every node it was confirmed for: the other node stores the row)
	const SNodePropState otherBefore = others.empty() ? SNodePropState() : doc->nodeProps(others[0])->state(LodDistMax);
	ASSERT_TRUE(doc->setNodeProp(all, LodDistMax, CPropValue::fromFloat(123.f), 0, &error)) << error.toStdString();
	EXPECT_EQ(count + 1, doc->undoStack()->count());
	EXPECT_EQ("Dist Max 123 on 3 nodes", doc->undoStack()->undoText().toStdString());
	for (TSceneNodeId id : meshes)
		EXPECT_EQ(123.f, doc->nodeProps(id)->value(LodDistMax).asFloat());
	for (TSceneNodeId id : others)
		EXPECT_TRUE(doc->nodeProps(id)->state(LodDistMax) == otherBefore);
	// a node the export does not read the row on, alone: refused with what it is
	if (!others.empty())
	{
		EXPECT_FALSE(doc->setNodeProp(others, LodDistMax, CPropValue::fromFloat(5.f), 0, &error));
		EXPECT_TRUE(error.contains("does not read")) << error.toStdString();
	}
	// the same value again: nothing
	ASSERT_TRUE(doc->setNodeProp(all, LodDistMax, CPropValue::fromFloat(123.f), 0, &error));
	EXPECT_EQ(count + 1, doc->undoStack()->count());
	// outside the range of the row
	EXPECT_FALSE(doc->setNodeProp(meshes, LodDistMax, CPropValue::fromFloat(-1.f), 0, &error));
	EXPECT_FALSE(error.isEmpty());

	// a gesture: one step, the first old value and the last new one
	std::vector<SNodePropState> beforeGesture;
	for (TSceneNodeId id : meshes)
		beforeGesture.push_back(doc->nodeProps(id)->state(LodBlendLength));
	const int gesture = doc->newInteraction();
	ASSERT_TRUE(doc->setNodeProp(meshes, LodBlendLength, CPropValue::fromFloat(6.f), gesture, &error));
	ASSERT_TRUE(doc->setNodeProp(meshes, LodBlendLength, CPropValue::fromFloat(7.f), gesture, &error));
	EXPECT_EQ(count + 2, doc->undoStack()->count());
	EXPECT_EQ(7.f, doc->nodeProps(meshes[0])->value(LodBlendLength).asFloat());
	doc->undoStack()->undo();
	for (size_t i = 0; i < meshes.size(); ++i)
		EXPECT_TRUE(doc->nodeProps(meshes[i])->state(LodBlendLength) == beforeGesture[i]) << "the undo of the gesture gives the state from before it";
	doc->undoStack()->redo();
	for (TSceneNodeId id : meshes)
		EXPECT_TRUE(doc->nodeProps(id)->state(LodBlendLength) == SNodePropState(CPropValue::fromFloat(7.f)));
	doc->undoStack()->undo();

	// a gesture that is given up: every row back to what it was, and no step left of it
	{
		const int given = doc->newInteraction();
		std::vector<SNodePropState> before;
		for (TSceneNodeId id : meshes)
			before.push_back(doc->nodeProps(id)->state(LodBlendLength));
		const int index = doc->undoStack()->index();
		ASSERT_TRUE(doc->setNodeProp(meshes, LodBlendLength, CPropValue::fromFloat(9.f), given, &error));
		ASSERT_TRUE(doc->setNodeProp(meshes, LodBlendLength, CPropValue::fromFloat(10.f), given, &error));
		EXPECT_EQ(index + 1, doc->undoStack()->index());
		doc->cancelNodePropEdits(given);
		EXPECT_EQ(index, doc->undoStack()->index());
		EXPECT_EQ(index, doc->undoStack()->count());
		for (size_t i = 0; i < meshes.size(); ++i)
			EXPECT_TRUE(doc->nodeProps(meshes[i])->state(LodBlendLength) == before[i]);
	}

	// several rows as one step; a call that is refused for one of its rows keeps nothing of the others
	{
		const int index = doc->undoStack()->index();
		const SNodePropState before = doc->nodeProps(meshes[0])->state(LodBlendLength);
		std::vector<std::pair<TNodeProp, CPropValue>> rows;
		rows.push_back(std::make_pair(LodDistMax, CPropValue::fromFloat(55.f)));
		rows.push_back(std::make_pair(LodBlendLength, CPropValue::fromFloat(3.f)));
		ASSERT_TRUE(doc->setNodeProps(meshes, rows, &error)) << error.toStdString();
		EXPECT_EQ(index + 1, doc->undoStack()->index());
		EXPECT_EQ("2 NeL properties on 3 nodes", doc->undoStack()->undoText().toStdString());
		EXPECT_EQ(55.f, doc->nodeProps(meshes[1])->value(LodDistMax).asFloat());
		EXPECT_EQ(3.f, doc->nodeProps(meshes[1])->value(LodBlendLength).asFloat());
		doc->undoStack()->undo();
		// (a row the export reads on a light, not on a mesh)
		rows[1].second = CPropValue::fromFloat(4.f);
		rows.push_back(std::make_pair(LightGroup, CPropValue::fromInt(1)));
		EXPECT_FALSE(doc->setNodeProps(meshes, rows, &error));
		EXPECT_TRUE(error.contains("none of these nodes")) << error.toStdString();
		EXPECT_EQ(index, doc->undoStack()->index());
		EXPECT_EQ(123.f, doc->nodeProps(meshes[1])->value(LodDistMax).asFloat());
		EXPECT_TRUE(doc->nodeProps(meshes[0])->state(LodBlendLength) == before);
		std::vector<TNodeProp> taken;
		taken.push_back(LodDistMax);
		taken.push_back(LodBlendLength);
		ASSERT_TRUE(doc->resetNodeProps(meshes, taken, &error)) << error.toStdString();
		EXPECT_FALSE(doc->nodeProps(meshes[0])->state(LodDistMax).Stored);
		EXPECT_FALSE(doc->nodeProps(meshes[0])->state(LodBlendLength).Stored);
		doc->undoStack()->undo();
		EXPECT_EQ(123.f, doc->nodeProps(meshes[0])->value(LodDistMax).asFloat());
	}

	// one row of the accelerator entry on a node without the entry: the eight rows are stored, with what the export
	// read for them before
	TSceneNodeId plain = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Kind == SceneNodeMesh && !doc->nodeProps(id)->state(AccelType).Stored)
			plain = id;
	ASSERT_NE(NoSceneNode, plain) << PROPS_BUILDING << " has no mesh without the accelerator entry: the rows of one entry need one";
	{
		const std::vector<TSceneNodeId> one(1, plain);
		ASSERT_TRUE(doc->setNodeProp(one, AccelDynamicPortal, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
		for (TNodeProp prop : { AccelType, AccelClusterize, AccelDynamicPortal, AccelFatherVisible, AccelVisibleFromFather, AccelAudibleLikeVisible,
		         AccelFatherAudible, AccelAudibleFromFather })
		{
			ASSERT_TRUE(doc->nodeProps(plain)->state(prop).Stored) << nodePropDesc(prop).Key;
			if (prop != AccelDynamicPortal)
				EXPECT_TRUE(doc->nodeProps(plain)->state(prop).Value == nodePropDefault(prop)) << nodePropDesc(prop).Key;
		}
		// taken out: the row has no entry of its own, it is its default again
		ASSERT_TRUE(doc->resetNodeProp(one, AccelDynamicPortal, &error)) << error.toStdString();
		EXPECT_TRUE(doc->nodeProps(plain)->state(AccelDynamicPortal) == SNodePropState(CPropValue::fromBool(false)));
		// taken out again, it changes nothing: no step, and the check says why
		const int steps = doc->undoStack()->count();
		int changes = -1;
		QString unchanged;
		EXPECT_TRUE(doc->checkNodePropEdit(one, AccelDynamicPortal, nullptr, &error, &changes, &unchanged)) << error.toStdString();
		EXPECT_EQ(0, changes);
		EXPECT_TRUE(unchanged.contains("cannot take it out alone")) << unchanged.toStdString();
		ASSERT_TRUE(doc->resetNodeProp(one, AccelDynamicPortal, &error)) << error.toStdString();
		EXPECT_EQ(steps, doc->undoStack()->count());
		doc->undoStack()->undo();
		doc->undoStack()->undo();
		EXPECT_FALSE(doc->nodeProps(plain)->state(AccelType).Stored);
	}

	// a row a .max file has no entry for
	TSceneNodeId any = meshes[0];
	EXPECT_FALSE(doc->canEditNodeProp(any, SkeletonRoot, &error));
	EXPECT_TRUE(error.contains("Bip01")) << error.toStdString();

	// saved with the edits, then with every edit undone: the file from before
	ASSERT_GT(doc->undoStack()->index(), 0);
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_FALSE(bytesOf(copy) == original);
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	ASSERT_TRUE(doc->isDirty());
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_TRUE(bytesOf(copy) == original) << "undoing every edit and saving does not give the original file";
	session.close(doc);
}

// The checks of an edit are those of the edit itself (checkNodePropEdit answers as setNodeProp refuses), several rows are
// one step told once, and a call refused for one of its rows makes no step and tells nothing
TEST_F(CUTMtledDocNodeProps, ACheckAnswersAsTheEditAndACallIsToldOnce)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TABLE, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId id = nodeNamed(doc, "FY_Acc_Table_B_1");
	ASSERT_NE(NoSceneNode, id);
	const std::vector<TSceneNodeId> one(1, id);
	int told = 0;
	QObject::connect(doc, &CDocument::nodePropsChanged, [&told]() { ++told; });

	// each refusal of the edit, by the check and by the edit, with the same reason
	struct SCase
	{
		TNodeProp Prop;
		CPropValue Value;
		const char *Says;
	};
	const SCase cases[] = { { InstanceGroup, CPropValue::fromString("a/b"), "'/'" }, { LodNames, CPropValue::fromStringList(std::vector<std::string>(1, std::string())), "empty" },
		{ LodDistMax, CPropValue::fromFloat(-1.f), "lod.dist_max" }, { LodDistMax, CPropValue::fromFloat(std::numeric_limits<float>::infinity()), "finite" },
		{ LightGroup, CPropValue::fromInt(1), "does not read" }, { LodNames, CPropValue::fromStringList(std::vector<std::string>(1, "fy_acc_table_b_1")), "itself" } };
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(nodePropDesc(c.Prop).Key);
		QString checked, refused;
		EXPECT_FALSE(doc->checkNodePropEdit(one, c.Prop, &c.Value, &checked));
		EXPECT_FALSE(doc->setNodeProp(one, c.Prop, c.Value, 0, &refused));
		EXPECT_EQ(refused.toStdString(), checked.toStdString());
		EXPECT_TRUE(refused.contains(c.Says)) << refused.toStdString();
	}
	EXPECT_EQ(0, told);
	EXPECT_EQ(0, doc->undoStack()->count());
	// an edit that is taken: the check counts what it changes
	QString error;
	const CPropValue far = CPropValue::fromFloat(321.f);
	int changes = 0;
	EXPECT_TRUE(doc->checkNodePropEdit(one, LodDistMax, &far, &error, &changes)) << error.toStdString();
	EXPECT_EQ(1, changes);

	// several rows: one step, told once; refused for one row: no step, nothing told
	std::vector<std::pair<TNodeProp, CPropValue>> rows;
	rows.push_back(std::make_pair(LodDistMax, far));
	rows.push_back(std::make_pair(DontExport, CPropValue::fromBool(true)));
	rows.push_back(std::make_pair(CameraCollision, CPropValue::fromInt(2)));
	ASSERT_TRUE(doc->setNodeProps(one, rows, &error)) << error.toStdString();
	EXPECT_EQ(1, doc->undoStack()->count());
	EXPECT_EQ(1, told);
	doc->undoStack()->undo();
	EXPECT_EQ(2, told);
	rows.push_back(std::make_pair(LightGroup, CPropValue::fromInt(1)));
	EXPECT_FALSE(doc->setNodeProps(one, rows, &error));
	EXPECT_TRUE(error.contains("does not read")) << error.toStdString();
	EXPECT_EQ(2, told);
	EXPECT_EQ(0, doc->undoStack()->index());
	EXPECT_EQ(1, doc->undoStack()->count()) << "the refused call left a step";
	std::vector<TNodeProp> taken;
	taken.push_back(LodDistMax);
	taken.push_back(SkeletonRoot);
	EXPECT_FALSE(doc->resetNodeProps(one, taken, &error));
	EXPECT_TRUE(error.contains("Bip01")) << error.toStdString();
	EXPECT_EQ(2, told);
	EXPECT_FALSE(doc->isDirty());
	session.close(doc);
}

// A LOD list that names its own node, and LOD lists that name each other in a ring, give those nodes no shape: refused at
// the edit, and a problem of the property when the file has it; taking a name out is the way back
TEST_F(CUTMtledDocNodeProps, ALodListThatLeadsBackToItsNode)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A");
	const TSceneNodeId lod = nodeNamed(doc, "FY_S2_palmtreeA_X");
	ASSERT_NE(NoSceneNode, tree);
	ASSERT_NE(NoSceneNode, lod);
	const std::string treeName = toUtf8(doc->sceneNode(tree)->Name);
	const std::string lodName = toUtf8(doc->sceneNode(lod)->Name);
	QString error;
	// the node itself (in any case of its letters), and a ring of two
	std::vector<std::string> names(1, lodName);
	names.push_back(NLMISC::toUpperAscii(treeName));
	EXPECT_FALSE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(names), 0, &error));
	EXPECT_TRUE(error.contains("cannot be a LOD of itself")) << error.toStdString();
	EXPECT_FALSE(doc->setNodeProp(std::vector<TSceneNodeId>(1, lod), LodNames, CPropValue::fromStringList(std::vector<std::string>(1, treeName)), 0, &error));
	EXPECT_TRUE(error.contains("ring")) << error.toStdString();
	EXPECT_TRUE(error.contains(QString::fromUtf8(treeName.c_str()))) << error.toStdString();
	EXPECT_FALSE(doc->isDirty());
	session.close(doc);

	// a file with the ring: the LOD node lists its master, as the library writes it
	const std::string ringCopy = m_Scratch.dir() + "files/ring_" + NLMISC::CFile::getFilename(copy);
	if (NLMISC::CFile::fileExists(ringCopy))
		NLMISC::CFile::deleteFile(ringCopy);
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(copy, err)) << err;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		bool written = false;
		for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end() && !written; ++it)
		{
			PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(it->second);
			if (!node || ucstring(node->userName()).toUtf8() != lodName)
				continue;
			ASSERT_TRUE(NODEPROPS::CMaxNodeProps(node).set(LodNames, CPropValue::fromStringList(std::vector<std::string>(1, treeName)), err)) << err;
			written = true;
		}
		ASSERT_TRUE(written);
		ASSERT_TRUE(file.saveCopy(ringCopy, err)) << err;
	}
	CDocument *ring = session.open(QString::fromStdString(ringCopy), OpenBlocking);
	ASSERT_TRUE(ring && ring->isLoaded()) << (ring ? ring->lastMessage().toStdString() : std::string());
	for (TSceneNodeId id : { tree, lod })
	{
		const std::vector<SNodePropProblem> problems = ring->nodePropProblems(id);
		bool said = false;
		for (const SNodePropProblem &problem : problems)
		{
			if (problem.Prop != LodNames || !problem.Text.contains("ring"))
				continue;
			said = true;
			EXPECT_EQ(SeverityError, problem.Severity);
			EXPECT_EQ((id == tree ? lodName : treeName), toUtf8(problem.Name));
		}
		EXPECT_TRUE(said) << toUtf8(ring->sceneNode(id)->Name);
		// neither gives a shape
		EXPECT_FALSE(ring->sceneNode(id)->Export & ExportShape) << ring->sceneNode(id)->ExportText.toStdString();
	}
	// an edit that keeps the ring is refused, the one that opens it is taken
	names.assign(1, treeName);
	names.push_back("another_node");
	EXPECT_FALSE(ring->setNodeProp(std::vector<TSceneNodeId>(1, lod), LodNames, CPropValue::fromStringList(names), 0, &error));
	ASSERT_TRUE(ring->setNodeProp(std::vector<TSceneNodeId>(1, lod), LodNames, CPropValue::fromStringList(std::vector<std::string>()), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(ring->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(ring->nodePropProblems(tree).empty());
	EXPECT_TRUE(ring->nodePropProblems(lod).empty());
	EXPECT_TRUE(ring->sceneNode(tree)->Export & ExportShape) << ring->sceneNode(tree)->ExportText.toStdString();
	EXPECT_EQ(tree, ring->sceneNode(lod)->LodOf);
	session.close(ring);
	NLMISC::CFile::deleteFile(ringCopy);
}

// The lights of the file follow an edit of the switches of a light: what the Lighting panel reads of them is the node
// as it is now
TEST_F(CUTMtledDocNodeProps, TheLightsOfTheFileFollowTheSwitchesOfALight)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = dynamic_cast<CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	TSceneNodeId light = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (light == NoSceneNode && doc->sceneNode(id)->Kind == SceneNodeLight)
			light = id;
	ASSERT_NE(NoSceneNode, light) << PROPS_BUILDING << " has a light";
	const std::string name = toUtf8(doc->sceneNode(light)->Name);
	const auto fileLight = [&]() {
		std::vector<CMaxBackend::SFileLight> lights;
		std::string err;
		EXPECT_TRUE(backend->fileLights(lights, err)) << err;
		for (const CMaxBackend::SFileLight &l : lights)
			if (l.Name == name)
				return l;
		ADD_FAILURE() << "no light '" << name << "' in the lights of the file";
		return CMaxBackend::SFileLight();
	};
	const CMaxBackend::SFileLight before = fileLight();
	int told = 0;
	QObject::connect(doc, &CDocument::fileLightsChanged, [&told]() { ++told; });
	QString error;
	const std::vector<TSceneNodeId> one(1, light);
	ASSERT_TRUE(doc->setNodeProp(one, RealtimeLight, CPropValue::fromBool(!before.Realtime), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setNodeProp(one, SunLight, CPropValue::fromBool(!before.Sun), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(1, told);
	EXPECT_EQ(!before.Realtime, fileLight().Realtime);
	EXPECT_EQ(!before.Sun, fileLight().Sun);
	EXPECT_EQ(before.Lightmapped, fileLight().Lightmapped);
	// an edit of a mesh says nothing of the lights
	TSceneNodeId mesh = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (mesh == NoSceneNode && doc->sceneNode(id)->Kind == SceneNodeMesh)
			mesh = id;
	ASSERT_NE(NoSceneNode, mesh);
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, mesh), LodDistMax, CPropValue::fromFloat(77.f), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(1, told);
	// undone: as the file was loaded
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(2, told);
	EXPECT_EQ(before.Realtime, fileLight().Realtime);
	EXPECT_EQ(before.Sun, fileLight().Sun);
	session.close(doc);
}

// A text a .max file cannot store as typed is shown as the file stores it right after the edit, and the save says so;
// the name of an instance group that cannot name its file is refused as the export tools refuse it
TEST_F(CUTMtledDocNodeProps, TextIsShownAsStoredAndFileNamesAreChecked)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TABLE, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId id = nodeNamed(doc, "FY_Acc_Table_B_1");
	ASSERT_NE(NoSceneNode, id);
	const std::vector<TSceneNodeId> one(1, id);
	QString error;
	// (a letter of Windows-1252, and one outside it)
	ASSERT_TRUE(doc->setNodeProp(one, InstanceName, CPropValue::fromString("caf\xc3\xa9 \xe6\x97\xa5"), 0, &error)) << error.toStdString();
	EXPECT_EQ("caf\xc3\xa9 _", doc->nodeProps(id)->value(InstanceName).asString());
	EXPECT_TRUE(doc->undoStack()->undoText().contains("replaced by '_'")) << doc->undoStack()->undoText().toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	bool said = false;
	for (const QString &note : doc->saveNotes())
		said = said || (note.contains("Windows-1252") && note.contains("Instance name"));
	EXPECT_TRUE(said) << doc->saveNotes().join("\n").toStdString();

	EXPECT_FALSE(doc->setNodeProp(one, InstanceGroup, CPropValue::fromString("a/b"), 0, &error));
	EXPECT_TRUE(error.contains("'/'")) << error.toStdString();
	EXPECT_FALSE(doc->setNodeProp(one, InstanceGroup, CPropValue::fromString("NUL"), 0, &error));
	ASSERT_TRUE(doc->setNodeProp(one, InstanceGroup, CPropValue::fromString("street"), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ("street", doc->sceneNode(id)->InstanceGroup.toStdString());
	EXPECT_TRUE(doc->sceneNode(id)->Export & ExportInstanceGroup);
	session.close(doc);
}

#endif // NL_MTLED_WITH_MAX

/* end of file */
