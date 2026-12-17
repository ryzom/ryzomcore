/**
 * \file ut_mtled_doc_node_props.test.cpp
 * \brief The NeL properties of the nodes of a .max file through the document: every row of the property
 * table stored, saved, read back by the library and by a load of its own, and taken out again byte for
 * byte; what the export makes of a node following an edit; the names a property refers to; the rename of a
 * node with the references by name that follow it.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 * \author Claude Opus 5.5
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
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>
#include <nel/pipeline/asset_paths.h>

#include "doc/document.h"
#include "doc/node_props.h"
#include "doc/scene_export.h"
#include "doc/session.h"

#include "doc_test_util.h"

#ifdef NL_MTLED_WITH_MAX

#include "doc/backend_max.h"

#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/vertex_buffer.h>

#include "../../../pipeline_max/max_document.h"
#include "../../../pipeline_max/tool_stamp.h"
#include "../../../pipeline_max/scene.h"
#include "../../../pipeline_max/builtin/derived_object.h"
#include "../../../pipeline_max/builtin/node_impl.h"
#include "../../../pipeline_max_export_common/max_load.h"
#include "../../../pipeline_max_export_common/node_props.h"
#include "../../../pipeline_max_export_shape/max_shape_build.h"
#include "../../../pipeline_max_export_shape/mesh_build.h"

using namespace NLMTLDOC;
using namespace NLSCENEPROPS;
using namespace MTLEDTEST;

namespace {

#define PROPS_TABLE "stuff/fyros/decors/constructions/fy_acc_table_b.max"
#define PROPS_BUILDING "stuff/fyros/decors/constructions/fy_cn_smokehouse.max"
#define PROPS_CHARACTER "stuff/matis/agents/actors/female/ma_hof_caster01.max"
#define PROPS_LIGO "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max"
#define PROPS_TREE "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max"
// trees whose radial normals name pivots by names two helpers have each
#define PROPS_PIVOT_NAMES "landscape/ligo/jungle/max/zonematerial-jungle-18_village_b.max"
#define PROPS_SKELETON "stuff/fyros/agents/actors/female/animation/skeletons/fy_hof_skel_big.max"
#define PROPS_MORPH "stuff/fyros/agents/actors/male/animation/anims_faciales/fy_hom_emot_sorry_face.max"
// a skinned glove, and a mesh without a skin elsewhere in the same file
#define PROPS_SKINNED "stuff/zorai/agents/actors/female/zo_hof_armor01_hand_fp.max"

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

	/// Meshes the export writes a shape of their own of, each with a name of its own, a material and no LOD list (at most
	/// count of them, in the order of the file)
	static std::vector<TSceneNodeId> plainMeshes(const CDocument *doc, size_t count)
	{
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
			if (meshes.size() == count)
				break;
		}
		return meshes;
	}

	/// A copy of a file with these LOD lists on the nodes of these names, as the library writes them
	static bool writeLodLists(const std::string &source, const std::string &target, const std::map<std::string, std::vector<std::string>> &lists)
	{
		if (NLMISC::CFile::fileExists(target))
			NLMISC::CFile::deleteFile(target);
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		if (!file.load(source, err))
		{
			ADD_FAILURE() << source << ": " << err;
			return false;
		}
		size_t written = 0;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(it->second);
			std::map<std::string, std::vector<std::string>>::const_iterator list = node ? lists.find(ucstring(node->userName()).toUtf8()) : lists.end();
			if (list == lists.end())
				continue;
			if (!NODEPROPS::CMaxNodeProps(node).set(LodNames, CPropValue::fromStringList(list->second), err))
			{
				ADD_FAILURE() << list->first << ": " << err;
				return false;
			}
			++written;
		}
		if (written != lists.size())
		{
			ADD_FAILURE() << written << " of the " << lists.size() << " LOD lists were written into " << target;
			return false;
		}
		if (!file.saveCopy(target, err))
		{
			ADD_FAILURE() << target << ": " << err;
			return false;
		}
		return true;
	}

	/// A copy of a file with the node of a name renamed, as the library writes the name
	static bool writeRenamed(const std::string &source, const std::string &target, const std::string &from, const std::string &to)
	{
		if (NLMISC::CFile::fileExists(target))
			NLMISC::CFile::deleteFile(target);
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		if (!file.load(source, err))
		{
			ADD_FAILURE() << source << ": " << err;
			return false;
		}
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(it->second);
			if (!node || ucstring(node->userName()).toUtf8() != from)
				continue;
			if (!node->setUserName(to, err) || !file.saveCopy(target, err))
			{
				ADD_FAILURE() << from << ": " << err;
				return false;
			}
			return true;
		}
		ADD_FAILURE() << "no node " << from << " in " << source;
		return false;
	}

	/// The shapes of the meshes of a document whose radial normals name a pivot, as bytes, by node
	static std::map<TSceneNodeId, std::string> pivotShapes(const CDocument *doc, const std::string &pivot)
	{
		const TNodeProp rows[] = { findNodeProp("radial_normal.29"), findNodeProp("radial_normal.30"), findNodeProp("radial_normal.31"),
			findNodeProp("radial_normal.32") };
		std::map<TSceneNodeId, std::string> shapes;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			bool names = false;
			for (const TNodeProp row : rows)
				names = names || NLMISC::toLowerAscii(doc->nodeProps(id)->value(row).asString()) == NLMISC::toLowerAscii(pivot);
			const SSceneNode *n = doc->sceneNode(id);
			if (names && n->Shapes.size() == 1 && doc->shapes()[n->Shapes[0]].Shape)
				shapes[id] = shapeBytes(doc->shapes()[n->Shapes[0]].Shape);
		}
		return shapes;
	}

	/// The rename and its check give the same answer: refused, with this in the reason; nothing changes
	static void expectRenameRefused(CDocument *doc, TSceneNodeId id, const QString &name, const QString &says)
	{
		SCOPED_TRACE(name.toStdString());
		QString checked, refused;
		const int steps = doc->undoStack()->count();
		const QString had = doc->sceneNode(id)->Name;
		EXPECT_FALSE(doc->checkSceneNodeRename(id, name, &checked));
		EXPECT_FALSE(doc->renameSceneNode(id, name, &refused));
		EXPECT_EQ(refused.toStdString(), checked.toStdString());
		EXPECT_TRUE(refused.contains(says)) << refused.toStdString();
		EXPECT_EQ(steps, doc->undoStack()->count());
		EXPECT_EQ(had, doc->sceneNode(id)->Name);
	}

	/// What the check of a rename says the rename changes for the export beyond the name; the rename is not made
	static QStringList checkedConsequences(const CDocument *doc, TSceneNodeId id, const QString &name)
	{
		QString error;
		QStringList consequences;
		EXPECT_TRUE(doc->checkSceneNodeRename(id, name, &error, nullptr, &consequences)) << name.toStdString() << ": " << error.toStdString();
		return consequences;
	}

	/// The rename made, with what it says it changes for the export beyond the name: the sentences its check gave
	static QStringList renameWithConsequences(CDocument *doc, TSceneNodeId id, const QString &name)
	{
		const QStringList checked = checkedConsequences(doc, id, name);
		QString error;
		QStringList said;
		EXPECT_TRUE(doc->renameSceneNode(id, name, &error, &said)) << name.toStdString() << ": " << error.toStdString();
		EXPECT_EQ(checked.join("\n").toStdString(), said.join("\n").toStdString());
		return said;
	}

	/// The sentences of a list that hold a text
	static QStringList holding(const QStringList &sentences, const QString &part)
	{
		QStringList found;
		for (const QString &sentence : sentences)
			if (sentence.contains(part))
				found << sentence;
		return found;
	}

	/// Where a node is, in the words of a sentence about two nodes of one name
	static QString whereOf(const CDocument *doc, TSceneNodeId id)
	{
		const SSceneNode *parent = doc->sceneNode(doc->sceneNode(id)->Parent);
		return parent ? QString("under '%1'").arg(parent->Name) : QString("at the top of the scene");
	}

	/// The sentence that other files may show a node as an XRef object
	static QString xrefSentence(const QString &from, const QString &to)
	{
		return QString("Another file can show '%1' as an XRef object, which finds the node by its name: the editor does not see such files, and their "
		               "export no longer finds the node once it is renamed to '%2'.")
		    .arg(from, to);
	}

	/// A copy of a file with the name of the node of a name stored as these UTF-16 code units, whatever they are, as the
	/// library writes them
	static bool writeNameUnits(const std::string &source, const std::string &target, const std::string &from, const ucstring &units)
	{
		if (NLMISC::CFile::fileExists(target))
			NLMISC::CFile::deleteFile(target);
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		if (!file.load(source, err))
		{
			ADD_FAILURE() << source << ": " << err;
			return false;
		}
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(it->second);
			if (!node || ucstring(node->userName()).toUtf8() != from)
				continue;
			if (!node->setUserNameUnits(units, err) || !file.saveCopy(target, err))
			{
				ADD_FAILURE() << from << ": " << err;
				return false;
			}
			return true;
		}
		ADD_FAILURE() << "no node " << from << " in " << source;
		return false;
	}

	/// The morph targets of the meshes of a file, read by the library alone as the exports find them (the node references
	/// 101 and up of the morph modifier of the object of a node): the name of each target with the name of its mesh
	static std::vector<std::pair<std::string, std::string>> libraryMorphTargets(const std::string &path)
	{
		using PIPELINE::MAX::BUILTIN::CDerivedObject;
		using PIPELINE::MAX::BUILTIN::CNodeImpl;
		using PIPELINE::MAX::BUILTIN::CReferenceMaker;
		std::vector<std::pair<std::string, std::string>> targets;
		PIPELINE::MAX::CMaxDocument document;
		std::string err;
		if (!document.load(path, err, false))
		{
			ADD_FAILURE() << path << ": " << err;
			return targets;
		}
		PIPELINE::MAX::CSceneClassContainer *container = document.scene()->container();
		for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
			CDerivedObject *derived = node ? dynamic_cast<CDerivedObject *>(node->getReference(1)) : nullptr;
			for (uint m = 0; derived && m < derived->modifierCount(); ++m)
			{
				PIPELINE::MAX::CSceneClass *modifier = derived->modifier(m);
				if (!modifier || modifier->classDesc()->classId() != NLMISC::CClassId(0x17bb6854, 0xa5cba2a3))
					continue;
				CReferenceMaker *morpher = dynamic_cast<CReferenceMaker *>(modifier);
				for (uint t = 0; morpher && t < 100 && 101 + t < morpher->nbReferences(); ++t)
					if (CNodeImpl *target = dynamic_cast<CNodeImpl *>(morpher->getReference(101 + t)))
						targets.push_back(std::make_pair(ucstring(target->userName()).toUtf8(), ucstring(node->userName()).toUtf8()));
			}
		}
		return targets;
	}

	/// The names of the nodes of a file by their UTF-16 code units, read by the library alone, in the order of the file
	static std::vector<ucstring> libraryNames(const std::string &path)
	{
		std::vector<ucstring> names;
		PIPELINE::MAX::CMaxDocument document;
		std::string err;
		if (!document.load(path, err, false))
		{
			ADD_FAILURE() << path << ": " << err;
			return names;
		}
		PIPELINE::MAX::CSceneClassContainer *container = document.scene()->container();
		for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
			if (PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(it->second))
				names.push_back(node->userName());
		return names;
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
		EXPECT_TRUE(savedByATool(copy, original)) << "undoing every edit and saving does not give the original file";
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
	EXPECT_TRUE(savedByATool(copy, original)) << "the LOD list put back and saved does not give the original file";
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
	EXPECT_TRUE(savedByATool(copy, original)) << "undoing every edit and saving does not give the original file";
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
	// the list the node holds already, set again: taken, it changes nothing (the ring is the file's, said on the list)
	{
		const int steps = ring->undoStack()->count();
		const CPropValue same = CPropValue::fromStringList(std::vector<std::string>(1, treeName));
		int changes = -1;
		EXPECT_TRUE(ring->checkNodePropEdit(std::vector<TSceneNodeId>(1, lod), LodNames, &same, &error, &changes)) << error.toStdString();
		EXPECT_EQ(0, changes);
		EXPECT_TRUE(ring->setNodeProp(std::vector<TSceneNodeId>(1, lod), LodNames, same, 0, &error)) << error.toStdString();
		EXPECT_EQ(steps, ring->undoStack()->count());
		EXPECT_FALSE(ring->isDirty());
	}
	// an edit that changes the list and keeps the ring is refused, the one that opens it is taken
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

	// a list given to two nodes, one of which is in a ring of the file and holds that list already: the other one takes it
	// (as Make the Same over a selection with such a node does)
	{
		std::string building;
		CDocument *doc = openCopy(session, PROPS_BUILDING, building);
		ASSERT_TRUE(doc);
		const std::vector<TSceneNodeId> meshes = plainMeshes(doc, 3);
		ASSERT_EQ(3u, meshes.size()) << PROPS_BUILDING << " has three meshes with a shape of their own";
		std::vector<std::string> names3;
		for (TSceneNodeId id : meshes)
			names3.push_back(toUtf8(doc->sceneNode(id)->Name));
		session.close(doc);
		const std::string ringFile = m_Scratch.dir() + "files/ring_" + NLMISC::CFile::getFilename(building);
		std::map<std::string, std::vector<std::string>> lists;
		lists[names3[0]] = std::vector<std::string>(1, names3[1]);
		lists[names3[1]] = std::vector<std::string>(1, names3[0]);
		ASSERT_TRUE(writeLodLists(building, ringFile, lists));
		CDocument *rings = session.open(QString::fromStdString(ringFile), OpenBlocking);
		ASSERT_TRUE(rings && rings->isLoaded()) << (rings ? rings->lastMessage().toStdString() : std::string());
		const TSceneNodeId a = nodeNamed(rings, names3[0].c_str()), c = nodeNamed(rings, names3[2].c_str());
		bool said = false;
		for (const SNodePropProblem &problem : rings->nodePropProblems(a))
			said = said || problem.Text.contains("ring");
		EXPECT_TRUE(said);
		std::vector<TSceneNodeId> both;
		both.push_back(a);
		both.push_back(c);
		const CPropValue list = CPropValue::fromStringList(std::vector<std::string>(1, names3[1]));
		int changes = -1;
		EXPECT_TRUE(rings->checkNodePropEdit(both, LodNames, &list, &error, &changes)) << error.toStdString();
		EXPECT_EQ(1, changes);
		ASSERT_TRUE(rings->setNodeProp(both, LodNames, list, 0, &error)) << error.toStdString();
		EXPECT_EQ(1, rings->undoStack()->count());
		EXPECT_TRUE(rings->nodeProps(c)->value(LodNames) == list);
		EXPECT_TRUE(rings->nodeProps(a)->value(LodNames) == list);
		session.close(rings);
		NLMISC::CFile::deleteFile(ringFile);
	}
}

// A chain of LOD lists (A lists B, B lists C): the export gives B no shape of its own and builds the shape of A from the list
// of A alone, so C is in no shape. A problem of the list of B, with the remedy, after the load and after the edit that makes
// the chain (which is taken: the shape of A is still written); an error while C is in no shape, a warning once the list of A
// names C, none once the list of B is empty
TEST_F(CUTMtledDocNodeProps, ALodListOfALodIsReadByNoBuild)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	const std::vector<TSceneNodeId> meshes = plainMeshes(doc, 3);
	ASSERT_EQ(3u, meshes.size()) << PROPS_BUILDING << " has three meshes with a shape of their own";
	const std::string nameA = toUtf8(doc->sceneNode(meshes[0])->Name), nameB = toUtf8(doc->sceneNode(meshes[1])->Name),
	                  nameC = toUtf8(doc->sceneNode(meshes[2])->Name);
	const TSceneNodeId a = meshes[0], b = meshes[1], c = meshes[2];
	QString error;
	const auto chainProblem = [](CDocument *d, TSceneNodeId id, const std::string &name) {
		std::vector<SNodePropProblem> found;
		for (const SNodePropProblem &problem : d->nodePropProblems(id))
			if (problem.Prop == LodNames && toUtf8(problem.Name) == name && problem.Text.contains("does not read its LOD list"))
				found.push_back(problem);
		return found;
	};

	// the edit that makes the chain: taken, and said on the list of B
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), LodNames, CPropValue::fromStringList(std::vector<std::string>(1, nameB)), 0, &error))
	    << error.toStdString();
	EXPECT_TRUE(chainProblem(doc, b, nameC).empty());
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, b), LodNames, CPropValue::fromStringList(std::vector<std::string>(1, nameC)), 0, &error))
	    << error.toStdString();
	{
		const std::vector<SNodePropProblem> found = chainProblem(doc, b, nameC);
		ASSERT_EQ(1u, found.size());
		EXPECT_EQ(SeverityError, found[0].Severity);
		EXPECT_TRUE(found[0].Text.contains(QString("'%1' is in no shape").arg(QString::fromStdString(nameC)))) << found[0].Text.toStdString();
		EXPECT_TRUE(found[0].Text.contains(QString("Put '%1' into the LOD list of '%2'").arg(QString::fromStdString(nameC), QString::fromStdString(nameA))))
		    << found[0].Text.toStdString();
	}
	EXPECT_TRUE(chainProblem(doc, a, nameB).empty());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_FALSE(doc->sceneNode(c)->Export & ExportShape) << doc->sceneNode(c)->ExportText.toStdString();
	EXPECT_TRUE(doc->shapes()[doc->sceneNode(a)->Shapes[0]].Shape != nullptr);
	// what the export makes of C says which list names it, and that no build reads that list: it is no LOD of a shape
	EXPECT_EQ(b, doc->sceneNode(c)->LodOf);
	EXPECT_TRUE(doc->sceneNode(c)->ExportText.startsWith(
	    QString("named by the LOD list of '%1', which no build reads ('%1' is a LOD itself): in no shape").arg(QString::fromStdString(nameB))))
	    << doc->sceneNode(c)->ExportText.toStdString();
	EXPECT_TRUE(doc->sceneNode(b)->ExportText.startsWith(QString("LOD 1 of '%1'").arg(QString::fromStdString(nameA)))) << doc->sceneNode(b)->ExportText.toStdString();
	doc->undoStack()->undo();
	EXPECT_TRUE(chainProblem(doc, b, nameC).empty());
	session.close(doc);

	// the chain written into a copy: the problem after the load
	const std::string chainFile = m_Scratch.dir() + "files/chain_" + NLMISC::CFile::getFilename(copy);
	std::map<std::string, std::vector<std::string>> lists;
	lists[nameA] = std::vector<std::string>(1, nameB);
	lists[nameB] = std::vector<std::string>(1, nameC);
	ASSERT_TRUE(writeLodLists(copy, chainFile, lists));
	CDocument *chain = session.open(QString::fromStdString(chainFile), OpenBlocking);
	ASSERT_TRUE(chain && chain->isLoaded()) << (chain ? chain->lastMessage().toStdString() : std::string());
	ASSERT_EQ(1u, chainProblem(chain, b, nameC).size());
	EXPECT_EQ(SeverityError, chainProblem(chain, b, nameC)[0].Severity);
	EXPECT_FALSE(chain->sceneNode(c)->Export & ExportShape) << chain->sceneNode(c)->ExportText.toStdString();
	// C into the list of A: C is a LOD of A, the name in the list of B does nothing (a warning)
	std::vector<std::string> both(1, nameB);
	both.push_back(nameC);
	ASSERT_TRUE(chain->setNodeProp(std::vector<TSceneNodeId>(1, a), LodNames, CPropValue::fromStringList(both), 0, &error)) << error.toStdString();
	ASSERT_EQ(1u, chainProblem(chain, b, nameC).size());
	EXPECT_EQ(SeverityWarning, chainProblem(chain, b, nameC)[0].Severity) << chainProblem(chain, b, nameC)[0].Text.toStdString();
	chain->undoStack()->undo();
	// the list of B emptied: no problem, and C gives its own shape again
	ASSERT_TRUE(chain->setNodeProp(std::vector<TSceneNodeId>(1, b), LodNames, CPropValue::fromStringList(std::vector<std::string>()), 0, &error))
	    << error.toStdString();
	EXPECT_TRUE(chain->nodePropProblems(b).empty()) << chain->nodePropProblems(b)[0].Text.toStdString();
	ASSERT_TRUE(chain->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(chain->sceneNode(c)->Export & ExportShape) << chain->sceneNode(c)->ExportText.toStdString();
	chain->undoStack()->undo();

	// The lists the other way round, the LOD before its node in the file: B lists A and C, A lists C. C is a LOD of the
	// node whose list a build reads, B, though A names it first, and the name in the list of A does nothing (a warning)
	std::vector<std::string> aAndC(1, nameA);
	aAndC.push_back(nameC);
	ASSERT_TRUE(chain->setNodeProp(std::vector<TSceneNodeId>(1, a), LodNames, CPropValue::fromStringList(std::vector<std::string>(1, nameC)), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(chain->setNodeProp(std::vector<TSceneNodeId>(1, b), LodNames, CPropValue::fromStringList(aAndC), 0, &error)) << error.toStdString();
	ASSERT_EQ(1u, chainProblem(chain, a, nameC).size());
	EXPECT_EQ(SeverityWarning, chainProblem(chain, a, nameC)[0].Severity) << chainProblem(chain, a, nameC)[0].Text.toStdString();
	ASSERT_TRUE(chain->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(b, chain->sceneNode(c)->LodOf);
	EXPECT_EQ(2u, chain->sceneNode(c)->Lod);
	EXPECT_TRUE(chain->sceneNode(c)->ExportText.startsWith(QString("LOD 2 of '%1'").arg(QString::fromStdString(nameB)))) << chain->sceneNode(c)->ExportText.toStdString();
	EXPECT_TRUE(chain->sceneNode(a)->ExportText.startsWith(QString("LOD 1 of '%1'").arg(QString::fromStdString(nameB)))) << chain->sceneNode(a)->ExportText.toStdString();
	// B flagged not to export gives no shape itself: no build reads its list either, so C is in no shape (an error that
	// names B and why), until B exports again
	ASSERT_TRUE(chain->setNodeProp(std::vector<TSceneNodeId>(1, b), DontExport, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_EQ(1u, chainProblem(chain, a, nameC).size());
	EXPECT_EQ(SeverityError, chainProblem(chain, a, nameC)[0].Severity) << chainProblem(chain, a, nameC)[0].Text.toStdString();
	EXPECT_TRUE(chainProblem(chain, a, nameC)[0].Text.contains(
	    QString("'%1' lists '%2' too, but gives no shape itself (it is flagged not to export)").arg(QString::fromStdString(nameB), QString::fromStdString(nameC))))
	    << chainProblem(chain, a, nameC)[0].Text.toStdString();
	chain->undoStack()->undo();
	ASSERT_EQ(1u, chainProblem(chain, a, nameC).size());
	EXPECT_EQ(SeverityWarning, chainProblem(chain, a, nameC)[0].Severity) << chainProblem(chain, a, nameC)[0].Text.toStdString();
	session.close(chain);
	NLMISC::CFile::deleteFile(chainFile);
}

// The LOD list of a node that gives no shape is read by no build, whatever keeps the node out of the shapes: a LOD of
// another node, and a node its own switches keep out (flagged not to export). A LOD that such a list alone names is in no
// shape: its Export line says so with the reason, and a rename that makes a node the LOD of such a list, or that leaves a
// name of it to one node, says so and names no shape the export does not build
TEST_F(CUTMtledDocNodeProps, ALodListOfANodeThatGivesNoShapeIsReadByNoBuild)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	const std::vector<TSceneNodeId> meshes = plainMeshes(doc, 4);
	ASSERT_EQ(4u, meshes.size()) << PROPS_BUILDING << " has four meshes with a shape of their own";
	const TSceneNodeId a = meshes[0], b = meshes[1], c = meshes[2], d = meshes[3];
	const QString nameA = doc->sceneNode(a)->Name, nameB = doc->sceneNode(b)->Name, nameC = doc->sceneNode(c)->Name, nameD = doc->sceneNode(d)->Name;
	const QString shapeB = fromUtf8(NLMISC::toLowerAscii(toUtf8(nameB))) + ".shape";
	const std::vector<TSceneNodeId> onlyA(1, a);
	const QString flaggedOff = QString("named by the LOD list of '%1', which no build reads ('%1' is flagged not to export): in no shape").arg(nameA);
	QString error;

	// a plain LOD: B in the list of A. With A flagged not to export, no build reads the list, and B, a LOD by its name in it
	// all the same, is in no shape
	ASSERT_TRUE(doc->setNodeProp(onlyA, LodNames, CPropValue::fromStringList(std::vector<std::string>(1, toUtf8(nameB))), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNode(b)->ExportText.startsWith(QString("LOD 1 of '%1'").arg(nameA))) << doc->sceneNode(b)->ExportText.toStdString();
	ASSERT_TRUE(doc->setNodeProp(onlyA, DontExport, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(a, doc->sceneNode(b)->LodOf);
	EXPECT_FALSE(doc->sceneNode(b)->Export & ExportShape) << doc->sceneNode(b)->ExportText.toStdString();
	EXPECT_TRUE(doc->sceneNode(b)->ExportText.startsWith(flaggedOff)) << doc->sceneNode(b)->ExportText.toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNode(b)->ExportText.startsWith(QString("LOD 1 of '%1'").arg(nameA))) << doc->sceneNode(b)->ExportText.toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();

	// a rename to a name that the list of A holds and no node has: B becomes the LOD the list names, in no shape while A is
	// flagged not to export
	ASSERT_TRUE(doc->setNodeProp(onlyA, LodNames, CPropValue::fromStringList(std::vector<std::string>(1, "future_lod")), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setNodeProp(onlyA, DontExport, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	{
		const QStringList said = renameWithConsequences(doc, b, "future_lod");
		EXPECT_TRUE(said.contains(QString("'%1' names 'future_lod' in its LOD list, and no node has that name now: renamed to 'future_lod', '%2' is the LOD it "
		                                  "names, so the export no longer writes its own shape ('%3') and builds it into no other: '%1' is flagged not to "
		                                  "export, and no build reads its LOD list.")
		        .arg(nameA, nameB, shapeB)))
		    << said.join("\n").toStdString();
		EXPECT_TRUE(holding(said, QString("into the shape of '%1'").arg(nameA)).isEmpty()) << said.join("\n").toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_FALSE(doc->sceneNode(b)->Export & ExportShape) << doc->sceneNode(b)->ExportText.toStdString();
		EXPECT_TRUE(doc->sceneNode(b)->ExportText.startsWith(flaggedOff)) << doc->sceneNode(b)->ExportText.toStdString();
		doc->undoStack()->undo();
	}
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	session.close(doc);

	// a name two nodes have, in the list of a node that is a LOD itself: A lists B, B lists the name of C, and D has that
	// name too, as the library writes them. D renamed leaves the name to C, which is the LOD of a list no build reads
	const std::string listed = m_Scratch.dir() + "files/unread1_" + NLMISC::CFile::getFilename(copy);
	const std::string shared = m_Scratch.dir() + "files/unread_" + NLMISC::CFile::getFilename(copy);
	std::map<std::string, std::vector<std::string>> lists;
	lists[toUtf8(nameA)] = std::vector<std::string>(1, toUtf8(nameB));
	lists[toUtf8(nameB)] = std::vector<std::string>(1, toUtf8(nameC));
	ASSERT_TRUE(writeLodLists(copy, listed, lists));
	ASSERT_TRUE(writeRenamed(listed, shared, toUtf8(nameD), toUtf8(nameC)));
	doc = session.open(QString::fromStdString(shared), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	ASSERT_EQ(nameC, doc->sceneNode(d)->Name);
	{
		const QStringList said = renameWithConsequences(doc, d, "free_again");
		EXPECT_TRUE(said.contains(QString("'%1' names '%2' in its LOD list, a name two nodes have now ('%2' %3 and '%2' %4), so that no export follows it: "
		                                  "renamed to 'free_again', '%2' leaves the name to the other node, which is that LOD then, in no shape of the export: "
		                                  "'%1' is a LOD itself, and no build reads its LOD list; '%2' is no LOD by its name then, and the export writes a shape "
		                                  "of its own of it again unless its other properties keep it out.")
		        .arg(nameB, nameC, whereOf(doc, d), whereOf(doc, c))))
		    << said.join("\n").toStdString();
		EXPECT_TRUE(holding(said, QString("into the shape of '%1'").arg(nameB)).isEmpty()) << said.join("\n").toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_TRUE(doc->sceneNode(d)->Export & ExportShape) << doc->sceneNode(d)->ExportText.toStdString();
		EXPECT_TRUE(doc->sceneNode(c)->ExportText.startsWith(
		    QString("named by the LOD list of '%1', which no build reads ('%1' is a LOD itself): in no shape").arg(nameB)))
		    << doc->sceneNode(c)->ExportText.toStdString();
	}
	session.close(doc);
	NLMISC::CFile::deleteFile(listed);
	NLMISC::CFile::deleteFile(shared);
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

// ---------------------------------------------------------------------------------------------
// The names of the nodes

// A node a LOD list names, the node with the list and the pivot of its radial normal group renamed: the rows that named them
// take the new names in the same step, which says how many; the shapes and what the export makes of the nodes follow
// without a reload; undo and redo; a save writes the names and reads them back, a load of its own has them; every step
// undone and saved gives the file back byte for byte
TEST_F(CUTMtledDocNodeProps, ANodeRenamedWithTheReferencesThatNameIt)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	const std::vector<uint8> original = bytesOf(copy);
	const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A");
	const TSceneNodeId lod = nodeNamed(doc, "FY_S2_palmtreeA_X");
	const TSceneNodeId pivot = nodeNamed(doc, "Dummy01");
	ASSERT_NE(NoSceneNode, tree);
	ASSERT_NE(NoSceneNode, lod);
	ASSERT_NE(NoSceneNode, pivot);
	const TNodeProp pivotRow = findNodeProp("radial_normal.29");
	ASSERT_EQ("Dummy01", doc->nodeProps(tree)->value(pivotRow).asString());
	ASSERT_EQ(tree, doc->sceneNode(lod)->LodOf);
	ASSERT_FALSE(doc->sceneNode(tree)->Shapes.empty());
	const int treeShape = doc->sceneNode(tree)->Shapes[0];
	const QString treeClass = doc->shapes()[treeShape].ClassName;
	ASSERT_TRUE(doc->shapes()[treeShape].Shape != nullptr);
	int renamed = 0, props = 0;
	QList<quint32> referrers;
	QObject::connect(doc, &CDocument::sceneNodeRenamed, [&](quint32, const QList<quint32> &nodes, const QList<int> &) {
		++renamed;
		referrers = nodes;
	});
	QObject::connect(doc, &CDocument::nodePropsChanged, [&props]() { ++props; });
	QString error;

	// the LOD node: the check answers as the rename, one list follows. The node gives no file and its list follows it: the
	// rename changes nothing else in this file, and says the one thing the editor cannot see, that another file may show the
	// mesh as an XRef object
	int references = -1;
	QStringList notes;
	EXPECT_TRUE(doc->checkSceneNodeRename(lod, "tree_lod1", &error, &references, &notes)) << error.toStdString();
	EXPECT_EQ(1, references);
	EXPECT_EQ(QStringList() << xrefSentence("FY_S2_palmtreeA_X", "tree_lod1"), notes) << notes.join("\n").toStdString();
	EXPECT_EQ(0, doc->undoStack()->count());
	notes.clear();
	ASSERT_TRUE(doc->renameSceneNode(lod, "tree_lod1", &error, &notes)) << error.toStdString();
	EXPECT_EQ(QStringList() << xrefSentence("FY_S2_palmtreeA_X", "tree_lod1"), notes) << notes.join("\n").toStdString();
	EXPECT_EQ("Rename 'FY_S2_palmtreeA_X' to 'tree_lod1' (and in 1 LOD list)", doc->undoStack()->undoText().toStdString());
	EXPECT_EQ(1, doc->undoStack()->count());
	EXPECT_EQ("tree_lod1", toUtf8(doc->sceneNode(lod)->Name));
	EXPECT_EQ(std::vector<std::string>(1, "tree_lod1"), doc->nodeProps(tree)->value(LodNames).asStringList());
	EXPECT_TRUE(doc->nodePropProblems(tree).empty());
	EXPECT_TRUE(doc->sceneNodeNameEdited(lod));
	EXPECT_TRUE(doc->nodePropsEdited(tree));
	// one signal for the step, with the node whose list followed
	EXPECT_EQ(1, renamed);
	EXPECT_EQ(0, props);
	EXPECT_EQ(QList<quint32>() << tree, referrers);
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(tree, doc->sceneNode(lod)->LodOf);
	EXPECT_TRUE(doc->sceneNode(lod)->Export & ExportLod) << doc->sceneNode(lod)->ExportText.toStdString();
	EXPECT_TRUE(doc->shapes()[treeShape].Shape != nullptr) << doc->shapes()[treeShape].SkipReason.toStdString();
	EXPECT_EQ(treeClass.toStdString(), doc->shapes()[treeShape].ClassName.toStdString());

	// the node with the list: its shape takes the name, the words of its LOD name it
	ASSERT_TRUE(doc->renameSceneNode(tree, "palm_tree", &error)) << error.toStdString();
	EXPECT_EQ("Rename 'FY_S2_palmtree_A' to 'palm_tree'", doc->undoStack()->undoText().toStdString());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ("palm_tree", toUtf8(doc->shapes()[treeShape].Name));
	EXPECT_TRUE(doc->sceneNode(lod)->ExportText.contains("'palm_tree'")) << doc->sceneNode(lod)->ExportText.toStdString();
	EXPECT_EQ(tree, doc->nodeOfShape(treeShape));

	// the pivot: the radial normal group follows; of a helper that nothing of this file knows by its name otherwise, the one
	// thing said is that another file may show it as an XRef object
	EXPECT_EQ(xrefSentence("Dummy01", "pivot01").toStdString(), renameWithConsequences(doc, pivot, "pivot01").join("\n").toStdString());
	EXPECT_EQ("Rename 'Dummy01' to 'pivot01' (and in 1 radial normal group)", doc->undoStack()->undoText().toStdString());
	EXPECT_EQ("pivot01", doc->nodeProps(tree)->value(pivotRow).asString());
	EXPECT_TRUE(doc->nodePropProblems(tree).empty());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	const std::map<TSceneNodeId, CNodePropValues> edited = [&]() {
		std::map<TSceneNodeId, CNodePropValues> all;
		for (TSceneNodeId id : doc->sceneNodeIds())
			all[id] = *doc->nodeProps(id);
		return all;
	}();
	// undo and redo of the last step
	doc->undoStack()->undo();
	EXPECT_EQ("Dummy01", toUtf8(doc->sceneNode(pivot)->Name));
	EXPECT_EQ("Dummy01", doc->nodeProps(tree)->value(pivotRow).asString());
	doc->undoStack()->redo();
	EXPECT_EQ("pivot01", toUtf8(doc->sceneNode(pivot)->Name));
	EXPECT_EQ("pivot01", doc->nodeProps(tree)->value(pivotRow).asString());
	EXPECT_EQ(5, renamed);
	EXPECT_EQ(0, props);
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();

	// saved: the library reads the names and the rows that followed them, so does a load of its own; every stream but the
	// Scene is the file's, its summary (which the modelling program writes anew at its saves) among them, with the tool
	// written as the last saver
	std::vector<PIPELINE::MAX::CMaxDocument::TStream> streamsBefore, streamsAfter;
	std::string streamError;
	ASSERT_TRUE(PIPELINE::MAX::CMaxDocument::readFileStreams(copy, streamsBefore, streamError)) << streamError;
	PIPELINE::MAX::SToolStampReport stampReport;
	ASSERT_TRUE(PIPELINE::MAX::stampToolSave(streamsBefore, stampReport, streamError)) << streamError;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_FALSE(doc->sceneNodeNameEdited(lod));
	ASSERT_TRUE(PIPELINE::MAX::CMaxDocument::readFileStreams(copy, streamsAfter, streamError)) << streamError;
	ASSERT_EQ(streamsBefore.size(), streamsAfter.size());
	bool summary = false;
	for (size_t i = 0; i < streamsBefore.size(); ++i)
	{
		summary = summary || streamsBefore[i].first == "\05DocumentSummaryInformation";
		if (streamsBefore[i].first != "Scene")
			EXPECT_TRUE(streamsBefore[i] == streamsAfter[i]) << "the stream " << streamsBefore[i].first << " changed";
	}
	EXPECT_TRUE(summary) << "the file has no summary stream";
	const std::map<std::string, CNodePropValues> read = libraryRead(copy);
	ASSERT_TRUE(read.count("palm_tree") && read.count("tree_lod1") && read.count("pivot01")) << "the saved file has not the names";
	EXPECT_FALSE(read.count("FY_S2_palmtree_A") || read.count("FY_S2_palmtreeA_X") || read.count("Dummy01"));
	EXPECT_EQ(std::vector<std::string>(1, "tree_lod1"), read.at("palm_tree").value(LodNames).asStringList());
	EXPECT_EQ("pivot01", read.at("palm_tree").value(pivotRow).asString());
	{
		CSession other;
		ASSERT_TRUE(init(other));
		CDocument *reloaded = other.open(doc->path(), OpenBlocking);
		ASSERT_TRUE(reloaded && reloaded->isLoaded());
		ASSERT_EQ(doc->sceneNodeIds().size(), reloaded->sceneNodeIds().size());
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			EXPECT_EQ(doc->sceneNode(id)->Name, reloaded->sceneNode(id)->Name);
			EXPECT_TRUE(*reloaded->nodeProps(id) == edited.at(id)) << "node " << toUtf8(doc->sceneNode(id)->Name);
		}
		EXPECT_EQ(tree, reloaded->sceneNode(lod)->LodOf);
		EXPECT_TRUE(reloaded->nodePropProblems(tree).empty());
		other.close(reloaded);
	}
	// every step undone: the names and the rows of the load, and the file from before, byte for byte
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	EXPECT_EQ("FY_S2_palmtree_A", toUtf8(doc->sceneNode(tree)->Name));
	EXPECT_EQ("FY_S2_palmtreeA_X", toUtf8(doc->sceneNode(lod)->Name));
	EXPECT_EQ(std::vector<std::string>(1, "FY_S2_palmtreeA_X"), doc->nodeProps(tree)->value(LodNames).asStringList());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ("FY_S2_palmtree_A", toUtf8(doc->shapes()[treeShape].Name));
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_TRUE(savedByATool(copy, original)) << "the names put back and saved do not give the original file";
	session.close(doc);
}

// Two nodes of one name that a LOD list names, and a radial normal group that names a name no node has: a rename of one of
// the two to the name the group names resolves both, and the problems go (the LOD list and the group are not touched: they
// named no node alone)
TEST_F(CUTMtledDocNodeProps, ARenameResolvesANameTwoNodesShare)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	session.close(doc);
	// the pivot of the group written with the name of the LOD node, as the library writes it
	const std::string twins = m_Scratch.dir() + "files/twins_" + NLMISC::CFile::getFilename(copy);
	ASSERT_TRUE(writeRenamed(copy, twins, "Dummy01", "FY_S2_palmtreeA_X"));
	doc = session.open(QString::fromStdString(twins), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A");
	TSceneNodeId helper = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Kind == SceneNodeHelper && doc->sceneNode(id)->Name == "FY_S2_palmtreeA_X")
			helper = id;
	ASSERT_NE(NoSceneNode, tree);
	ASSERT_NE(NoSceneNode, helper);
	const auto problemOf = [&](TNodeProp prop, TSeverity severity) {
		for (const SNodePropProblem &problem : doc->nodePropProblems(tree))
			if (problem.Prop == prop && problem.Severity == severity)
				return true;
		return false;
	};
	const TNodeProp pivotRow = findNodeProp("radial_normal.29");
	// the name two nodes have, which no export follows; the name no node has
	EXPECT_TRUE(problemOf(LodNames, SeverityError));
	EXPECT_TRUE(problemOf(pivotRow, SeverityWarning));
	EXPECT_FALSE(doc->sceneNode(tree)->Export & ExportShape) << doc->sceneNode(tree)->ExportText.toStdString();
	QString error;
	int references = -1;
	EXPECT_TRUE(doc->checkSceneNodeRename(helper, "Dummy01", &error, &references)) << error.toStdString();
	EXPECT_EQ(0, references);
	const TSceneNodeId mesh = [&]() {
		for (TSceneNodeId id : doc->sceneNodeIds())
			if (id != helper && doc->sceneNode(id)->Name == "FY_S2_palmtreeA_X")
				return id;
		return NoSceneNode;
	}();
	ASSERT_NE(NoSceneNode, mesh);
	// (the words of a sentence about a name two nodes have)
	const auto shared = [&](TSceneNodeId renamed, TSceneNodeId other) {
		return QString("'FY_S2_palmtree_A' names 'FY_S2_palmtreeA_X' in its LOD list, a name two nodes have now ('FY_S2_palmtreeA_X' %1 and "
		               "'FY_S2_palmtreeA_X' %2), so that no export follows it and builds no shape of 'FY_S2_palmtree_A'")
		    .arg(whereOf(doc, renamed), whereOf(doc, other));
	};
	// the rename says both references that name other nodes after it, each with what the export then does: the name the two
	// nodes shared is that of the mesh alone, the name no node had is that of the helper. And, last, that another file may
	// show the helper as an XRef object
	const QStringList said = renameWithConsequences(doc, helper, "Dummy01");
	ASSERT_EQ(3, said.size()) << said.join("\n").toStdString();
	EXPECT_EQ(xrefSentence("FY_S2_palmtreeA_X", "Dummy01").toStdString(), said[2].toStdString());
	EXPECT_EQ((shared(helper, mesh) + ": renamed to 'Dummy01', 'FY_S2_palmtreeA_X' leaves the name to the other node, which the export then builds into the "
	                                  "shape of 'FY_S2_palmtree_A' as that LOD.")
	              .toStdString(),
	    said[0].toStdString());
	EXPECT_EQ(QString("'FY_S2_palmtree_A' names 'Dummy01' as the pivot of its radial normals (%1), and no node has that name now: renamed to 'Dummy01', "
	                  "'FY_S2_palmtreeA_X' is that pivot, which the export then turns the normals of that smoothing group away from.")
	              .arg(nodePropLabel(pivotRow))
	              .toStdString(),
	    said[1].toStdString());
	EXPECT_EQ("Rename 'FY_S2_palmtreeA_X' to 'Dummy01'", doc->undoStack()->undoText().toStdString());
	EXPECT_EQ(std::vector<std::string>(1, "FY_S2_palmtreeA_X"), doc->nodeProps(tree)->value(LodNames).asStringList());
	EXPECT_TRUE(doc->nodePropProblems(tree).empty()) << doc->nodePropProblems(tree)[0].Text.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNode(tree)->Export & ExportShape) << doc->sceneNode(tree)->ExportText.toStdString();
	EXPECT_EQ(tree, doc->sceneNode(nodeNamed(doc, "FY_S2_palmtreeA_X"))->LodOf);
	// undone: the problems again
	doc->undoStack()->undo();
	EXPECT_TRUE(problemOf(LodNames, SeverityError));
	EXPECT_TRUE(problemOf(pivotRow, SeverityWarning));
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_FALSE(doc->sceneNode(tree)->Export & ExportShape) << doc->sceneNode(tree)->ExportText.toStdString();

	// The mesh renamed instead: the list names the helper alone, on which the export finds no mesh, and the mesh, a LOD by
	// the name it shared, gets its own shape again. The rename says so, and the build of the editor does it
	ASSERT_FALSE(doc->sceneNode(mesh)->Export & ExportShape) << doc->sceneNode(mesh)->ExportText.toStdString();
	const QStringList freed = renameWithConsequences(doc, mesh, "palm_lod");
	ASSERT_EQ(2, freed.size()) << freed.join("\n").toStdString();
	EXPECT_EQ((shared(mesh, helper) + ": renamed to 'palm_lod', 'FY_S2_palmtreeA_X' leaves the name to the other node, on which the export then finds no mesh "
	                                  "for the shape of 'FY_S2_palmtree_A'; 'FY_S2_palmtreeA_X' is no LOD by its name then, and the export writes a shape of "
	                                  "its own of it again unless its other properties keep it out.")
	              .toStdString(),
	    freed[0].toStdString());
	EXPECT_EQ(xrefSentence("FY_S2_palmtreeA_X", "palm_lod").toStdString(), freed[1].toStdString());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNode(mesh)->Export & ExportShape) << doc->sceneNode(mesh)->ExportText.toStdString();
	EXPECT_TRUE(doc->sceneNode(tree)->Export & ExportShape) << doc->sceneNode(tree)->ExportText.toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	session.close(doc);
	NLMISC::CFile::deleteFile(twins);
}

// A name of a LOD list that names no node, or that several nodes have, is the problem mark of LOD Nodes on the node with the list
// (the red question mark, counted as a node that holds a name that names no node): one marker for each such name. A list with a
// name no node has gives a shape with one level less (the view puts the mark at the end of its row); a list with a name two nodes
// have gives no shape (the view puts the mark at the node). An edit of the list that takes the name out takes the problem of the
// node and its marker away, one that adds a second such name adds a second marker
TEST_F(CUTMtledDocNodeProps, ALodListNameThatNamesNoNodeOrSeveralIsTheProblemMarkOfLodNodes)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	session.close(doc);
	const auto lodMarkers = [](const CDocument *d, TSceneNodeId node) {
		const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(d->backend());
		uint markers = 0;
		for (const SSceneHelper &helper : backend ? backend->sceneHelpers() : std::vector<SSceneHelper>())
		{
			if (helper.Kind != SceneHelperLodLevel)
				continue;
			EXPECT_EQ((uint32)node, helper.Node);
			EXPECT_TRUE(helper.Problem);
			++markers;
		}
		return markers;
	};
	const auto marked = [](const CDocument *d, TSceneNodeId node) {
		return (d->sceneNode(node)->Helpers & SceneHelperLodLevel) != 0 && (d->sceneNode(node)->HelperProblems & SceneHelperLodLevel) != 0;
	};

	// the list of the tree with a name no node has after the name of its LOD node: a shape of two levels, and the problem mark
	const std::string listed = m_Scratch.dir() + "files/unresolved_" + NLMISC::CFile::getFilename(copy);
	std::map<std::string, std::vector<std::string>> lists;
	lists["FY_S2_palmtree_A"] = { "FY_S2_palmtreeA_X", "no_such_lod" };
	ASSERT_TRUE(writeLodLists(copy, listed, lists));
	doc = session.open(QString::fromStdString(listed), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	{
		const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A");
		const TSceneNodeId lod = nodeNamed(doc, "FY_S2_palmtreeA_X");
		ASSERT_NE(NoSceneNode, tree);
		ASSERT_NE(NoSceneNode, lod);
		ASSERT_EQ(1u, doc->sceneNode(tree)->Shapes.size());
		EXPECT_EQ(2u, doc->shapes()[doc->sceneNode(tree)->Shapes[0]].LodLevels.size()) << "the level of the name no node has is left out";
		EXPECT_TRUE(marked(doc, tree)) << doc->sceneNode(tree)->ExportText.toStdString();
		EXPECT_EQ(0u, doc->sceneNode(lod)->HelperProblems);
		EXPECT_EQ(1u, lodMarkers(doc, tree));
		// the name taken out of the list: the node is a level of its shape still, without the problem
		QString error;
		ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(std::vector<std::string>(1, "FY_S2_palmtreeA_X")), 0,
		    &error))
		    << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_TRUE(doc->sceneNode(tree)->Helpers & SceneHelperLodLevel);
		EXPECT_FALSE(doc->sceneNode(tree)->HelperProblems & SceneHelperLodLevel);
		EXPECT_EQ(0u, lodMarkers(doc, tree)) << "the marker follows the edit of the list";
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_TRUE(marked(doc, tree));
		EXPECT_EQ(1u, lodMarkers(doc, tree));
		// a second name no node has: a second marker
		std::vector<std::string> two;
		two.push_back("FY_S2_palmtreeA_X");
		two.push_back("no_such_lod");
		two.push_back("nor_this_one");
		ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(two), 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_TRUE(marked(doc, tree));
		EXPECT_EQ(2u, lodMarkers(doc, tree));
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(1u, lodMarkers(doc, tree));
	}
	session.close(doc);
	NLMISC::CFile::deleteFile(listed);

	// the name of its LOD node given to a second node: the export builds no shape of the tree, and the mark is at the tree
	const std::string twins = m_Scratch.dir() + "files/twins_lods_" + NLMISC::CFile::getFilename(copy);
	ASSERT_TRUE(writeRenamed(copy, twins, "Dummy01", "FY_S2_palmtreeA_X"));
	doc = session.open(QString::fromStdString(twins), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	{
		const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A");
		ASSERT_NE(NoSceneNode, tree);
		EXPECT_FALSE(doc->sceneNode(tree)->Export & ExportShape) << doc->sceneNode(tree)->ExportText.toStdString();
		EXPECT_TRUE(marked(doc, tree)) << doc->sceneNode(tree)->ExportText.toStdString();
		EXPECT_EQ(1u, lodMarkers(doc, tree));
	}
	session.close(doc);
	NLMISC::CFile::deleteFile(twins);
}

// The marker of a radial pivot and the bits of the nodes follow an edit of the row and the rename of a node, as a load of the file
// so edited gives them, and the document tells the change of the markers: the row of the mesh that names the helper of the tree
// given a name no node has, the mesh holds the problem mark of Radial Pivots in place of the marker at the helper; the helper
// renamed to that name, the marker is at the helper again, with its line to the mesh; the undo of each gives the marks before it
TEST_F(CUTMtledDocNodeProps, TheMarkerOfARadialPivotFollowsAnEditOfTheRowAndARename)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	const TSceneNodeId pivot = nodeNamed(doc, "Dummy01");
	ASSERT_NE(NoSceneNode, pivot);
	// the mesh whose radial normals name the helper, and the row
	TSceneNodeId mesh = NoSceneNode;
	TNodeProp row = RadialNormal28;
	for (TSceneNodeId id : doc->sceneNodeIds())
		for (int r = RadialNormal28; r <= RadialNormal31; ++r)
			if (NLMISC::toLowerAscii(doc->nodeProps(id)->value((TNodeProp)r).asString()) == "dummy01")
			{
				mesh = id;
				row = (TNodeProp)r;
			}
	ASSERT_NE(NoSceneNode, mesh) << "no mesh names the helper as its pivot";
	int told = 0;
	QObject::connect(doc, &CDocument::sceneHelpersChanged, [&told]() { ++told; });
	// the pivot marker at the helper with its line to the mesh, or (problem) the problem mark at the mesh
	const auto expectMarks = [&](bool problem) {
		uint markers = 0;
		for (const SSceneHelper &helper : backend->sceneHelpers())
		{
			if (helper.Kind != SceneHelperPivot)
				continue;
			++markers;
			EXPECT_EQ(problem, helper.Problem);
			EXPECT_EQ((uint32)(problem ? mesh : pivot), helper.Node);
			EXPECT_EQ(problem ? std::vector<uint32>() : std::vector<uint32>(1, (uint32)mesh), helper.LinkNodes);
		}
		EXPECT_EQ(1u, markers);
		EXPECT_EQ(!problem, (doc->sceneNode(pivot)->Helpers & SceneHelperPivot) != 0);
		EXPECT_EQ(problem, (doc->sceneNode(mesh)->Helpers & SceneHelperPivot) != 0);
		EXPECT_EQ(problem, (doc->sceneNode(mesh)->HelperProblems & SceneHelperPivot) != 0);
	};
	expectMarks(false);
	QString error;
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, mesh), row, CPropValue::fromString("pivot_elsewhere"), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("a name no node has");
		expectMarks(true);
	}
	EXPECT_EQ(1, told);
	ASSERT_TRUE(doc->renameSceneNode(pivot, "pivot_elsewhere", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("the helper renamed to the name");
		expectMarks(false);
	}
	EXPECT_EQ(2, told);
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("the rename undone");
		expectMarks(true);
	}
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("the edit of the row undone");
		expectMarks(false);
	}
	EXPECT_EQ(4, told);
	session.close(doc);
}

// The pivot of a radial normal group is the node of its name: a rename that gives a name no node had to a helper changes the
// normals of the node that names it, though no row of that node changes. The view builds the node again, to the shape a
// load of the file with that name builds, and the undo gives the shape of the name no node has back
TEST_F(CUTMtledDocNodeProps, ARenameThatGivesARadialPivotNameANodeBuildsTheNodeThatNamesItAgain)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	const std::map<TSceneNodeId, std::string> named = pivotShapes(doc, "Dummy01");
	ASSERT_EQ(1u, named.size());
	const TSceneNodeId tree = named.begin()->first;
	session.close(doc);
	// the file with the helper named otherwise: the group has its pivot at the origin of the object
	const std::string away = m_Scratch.dir() + "files/pivot_away_" + NLMISC::CFile::getFilename(copy);
	ASSERT_TRUE(writeRenamed(copy, away, "Dummy01", "pivot_away"));
	doc = session.open(QString::fromStdString(away), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const TSceneNodeId helper = nodeNamed(doc, "pivot_away");
	ASSERT_NE(NoSceneNode, helper);
	const std::map<TSceneNodeId, std::string> before = pivotShapes(doc, "Dummy01");
	ASSERT_TRUE(before.count(tree));
	ASSERT_TRUE(before.at(tree) != named.at(tree)) << "the shape does not depend on its pivot: the test shows nothing here";
	QString error;
	ASSERT_TRUE(doc->renameSceneNode(helper, "Dummy01", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(pivotShapes(doc, "Dummy01").at(tree) == named.at(tree)) << "the shape of the node has not the pivot the name finds now";
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(pivotShapes(doc, "Dummy01").at(tree) == before.at(tree)) << "the shape of the node has the pivot the name found";
	session.close(doc);
	NLMISC::CFile::deleteFile(away);
}

// Two helpers have the name of the pivot of the radial normals of the trees of a brick, which takes the nearest of them: a
// rename of one of the two leaves the name to the other, and the trees whose nearest it was are built again, to the shapes a
// load of the saved file builds; the undo gives the shapes of the load of the file back
TEST_F(CUTMtledDocNodeProps, ARenameOfOneOfTwoNodesOfARadialPivotNameBuildsTheNodesThatNameItAgain)
{
	CSession session;
	ASSERT_TRUE(init(session));
	if (!NLMISC::CFile::fileExists(m_Graphics + PROPS_PIVOT_NAMES))
		GTEST_SKIP() << PROPS_PIVOT_NAMES << " is not in the graphics checkout";
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_PIVOT_NAMES, copy);
	ASSERT_TRUE(doc);
	std::vector<TSceneNodeId> twins;
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (NLMISC::toLowerAscii(toUtf8(doc->sceneNode(id)->Name)) == "bigzo_imm_treedummy")
			twins.push_back(id);
	ASSERT_EQ(2u, twins.size());
	const std::map<TSceneNodeId, std::string> before = pivotShapes(doc, "Bigzo_imm_TreeDummy");
	ASSERT_GT(before.size(), 1u);
	// each of the two renamed in turn: the other one is the pivot of every group that names the name
	size_t changed = 0;
	QString error;
	for (size_t t = 0; t < twins.size(); ++t)
	{
		SCOPED_TRACE(t);
		ASSERT_TRUE(doc->renameSceneNode(twins[t], "pivot_twin", &error)) << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		const std::map<TSceneNodeId, std::string> after = pivotShapes(doc, "Bigzo_imm_TreeDummy");
		ASSERT_EQ(before.size(), after.size());
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		CSession other;
		ASSERT_TRUE(init(other));
		CDocument *reloaded = other.open(doc->path(), OpenBlocking);
		ASSERT_TRUE(reloaded && reloaded->isLoaded());
		const std::map<TSceneNodeId, std::string> loaded = pivotShapes(reloaded, "Bigzo_imm_TreeDummy");
		ASSERT_EQ(after.size(), loaded.size());
		for (std::map<TSceneNodeId, std::string>::const_iterator it = after.begin(); it != after.end(); ++it)
		{
			ASSERT_TRUE(loaded.count(it->first));
			EXPECT_TRUE(loaded.at(it->first) == it->second) << "the shape of '" << toUtf8(doc->sceneNode(it->first)->Name) << "' is not the one a load builds";
			changed += before.at(it->first) != it->second ? 1 : 0;
		}
		other.close(reloaded);
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		const std::map<TSceneNodeId, std::string> back = pivotShapes(doc, "Bigzo_imm_TreeDummy");
		for (std::map<TSceneNodeId, std::string>::const_iterator it = before.begin(); it != before.end(); ++it)
			EXPECT_TRUE(back.at(it->first) == it->second) << "the shape of '" << toUtf8(doc->sceneNode(it->first)->Name) << "' is not the one of the load";
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	}
	EXPECT_GT(changed, 0u) << "no node has the nearest of the two as its pivot: the test shows nothing here";
	session.close(doc);
}

// A rename to a name that a reference of the file holds and no node has: the reference names the renamed node after it. The
// rename says so with what the export then does, its check gives the same sentences, and the build of the editor does what
// they say: a mesh that a LOD list names by its new name is built into the shape of the node of the list and loses its own
// shape, whose file is not among those the rename says the export writes; in the list of a node that is a LOD itself it is
// in no shape; a pivot of radial normals is said without the case of its letters
TEST_F(CUTMtledDocNodeProps, ARenameToANameAReferenceHoldsSaysWhatTheExportMakesOfIt)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	const std::vector<TSceneNodeId> meshes = plainMeshes(doc, 3);
	ASSERT_EQ(3u, meshes.size()) << PROPS_BUILDING << " has three meshes with a shape of their own";
	const TSceneNodeId a = meshes[0], b = meshes[1], c = meshes[2];
	const QString nameA = doc->sceneNode(a)->Name, nameB = doc->sceneNode(b)->Name, nameC = doc->sceneNode(c)->Name;
	const QString shapeB = fromUtf8(NLMISC::toLowerAscii(toUtf8(nameB))) + ".shape", shapeC = fromUtf8(NLMISC::toLowerAscii(toUtf8(nameC))) + ".shape";
	const std::vector<TSceneNodeId> onlyA(1, a), onlyB(1, b);
	QString error;

	// the LOD list of A names a node there is none of: a warning of the file, until B takes the name
	ASSERT_TRUE(doc->setNodeProp(onlyA, LodNames, CPropValue::fromStringList(std::vector<std::string>(1, "future_lod")), 0, &error)) << error.toStdString();
	ASSERT_EQ(1u, doc->nodePropProblems(a).size());
	{
		// (without a reference that names the node, the rename says the file of its shape under the new name)
		const QStringList plain = checkedConsequences(doc, b, "another_name");
		EXPECT_EQ(1, holding(plain, QString("'another_name.shape' in place of '%1' (its shape)").arg(shapeB)).size()) << plain.join("\n").toStdString();
		EXPECT_TRUE(holding(plain, "LOD").isEmpty()) << plain.join("\n").toStdString();
		const QStringList said = renameWithConsequences(doc, b, "Future_LOD");
		EXPECT_TRUE(said.contains(QString("'%1' names 'future_lod' in its LOD list, and no node has that name now: renamed to 'Future_LOD', '%2' is the LOD it "
		                                  "names, so the export builds it into the shape of '%1' and no longer writes its own shape ('%3').")
		        .arg(nameA, nameB, shapeB)))
		    << said.join("\n").toStdString();
		EXPECT_TRUE(holding(said, "in place of").isEmpty()) << "a node that becomes a LOD writes no file under its new name: " << said.join("\n").toStdString();
		// (the list named no node alone: it is not counted in the step, and keeps its text)
		EXPECT_EQ(QString("Rename '%1' to 'Future_LOD'").arg(nameB).toStdString(), doc->undoStack()->undoText().toStdString());
		EXPECT_EQ(std::vector<std::string>(1, "future_lod"), doc->nodeProps(a)->value(LodNames).asStringList());
		EXPECT_TRUE(doc->nodePropProblems(a).empty());
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(a, doc->sceneNode(b)->LodOf);
		EXPECT_FALSE(doc->sceneNode(b)->Export & ExportShape) << doc->sceneNode(b)->ExportText.toStdString();
		ASSERT_FALSE(doc->sceneNode(a)->Shapes.empty());
		EXPECT_TRUE(doc->shapes()[doc->sceneNode(a)->Shapes[0]].Shape != nullptr);
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_TRUE(doc->sceneNode(b)->Export & ExportShape) << doc->sceneNode(b)->ExportText.toStdString();
	}

	// the list of a node that is a LOD itself: A lists B, B lists the name. C takes it, and is in no shape
	ASSERT_TRUE(doc->setNodeProp(onlyA, LodNames, CPropValue::fromStringList(std::vector<std::string>(1, toUtf8(nameB))), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setNodeProp(onlyB, LodNames, CPropValue::fromStringList(std::vector<std::string>(1, "future_lod")), 0, &error)) << error.toStdString();
	{
		const QStringList said = renameWithConsequences(doc, c, "future_lod");
		EXPECT_TRUE(said.contains(QString("'%1' names 'future_lod' in its LOD list, and no node has that name now: renamed to 'future_lod', '%2' is the LOD it "
		                                  "names, so the export no longer writes its own shape ('%3') and builds it into no other: '%1' is a LOD itself, and no "
		                                  "build reads its LOD list.")
		        .arg(nameB, nameC, shapeC)))
		    << said.join("\n").toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_FALSE(doc->sceneNode(c)->Export & ExportShape) << doc->sceneNode(c)->ExportText.toStdString();
		EXPECT_TRUE(doc->sceneNode(c)->ExportText.contains("which no build reads")) << doc->sceneNode(c)->ExportText.toStdString();
		doc->undoStack()->undo();
	}
	doc->undoStack()->undo();
	doc->undoStack()->undo();

	// the pivot of a radial normal group, found without the case of the letters
	const TNodeProp pivotRow = findNodeProp("radial_normal.29");
	ASSERT_TRUE(doc->setNodeProp(onlyA, pivotRow, CPropValue::fromString("future_pivot"), 0, &error)) << error.toStdString();
	{
		const QStringList said = checkedConsequences(doc, c, "Future_Pivot");
		EXPECT_TRUE(said.contains(QString("'%1' names 'future_pivot' as the pivot of its radial normals (%2), and no node has that name now: renamed to "
		                                  "'Future_Pivot', '%3' is that pivot, which the export then turns the normals of that smoothing group away "
		                                  "from.")
		        .arg(nameA, nodePropLabel(pivotRow), nameC)))
		    << said.join("\n").toStdString();
	}
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	session.close(doc);
}

// A name three nodes have, in a LOD list: the rename of one of them leaves the error of the file, which the rename says, and
// the node it renames is no LOD by its name any more
TEST_F(CUTMtledDocNodeProps, ARenameThatLeavesANameSeveralNodesHaveSaysThatTheErrorStays)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	const std::vector<TSceneNodeId> meshes = plainMeshes(doc, 4);
	ASSERT_EQ(4u, meshes.size()) << PROPS_BUILDING << " has four meshes with a shape of their own";
	const std::string nameA = toUtf8(doc->sceneNode(meshes[0])->Name), nameB = toUtf8(doc->sceneNode(meshes[1])->Name),
	                  nameC = toUtf8(doc->sceneNode(meshes[2])->Name), nameD = toUtf8(doc->sceneNode(meshes[3])->Name);
	const TSceneNodeId a = meshes[0], d = meshes[3];
	session.close(doc);
	// A lists the name of B, and C and D have that name too, as the library writes them
	const std::string step1 = m_Scratch.dir() + "files/three1_" + NLMISC::CFile::getFilename(copy);
	const std::string step2 = m_Scratch.dir() + "files/three2_" + NLMISC::CFile::getFilename(copy);
	const std::string three = m_Scratch.dir() + "files/three_" + NLMISC::CFile::getFilename(copy);
	std::map<std::string, std::vector<std::string>> lists;
	lists[nameA] = std::vector<std::string>(1, nameB);
	ASSERT_TRUE(writeLodLists(copy, step1, lists));
	ASSERT_TRUE(writeRenamed(step1, step2, nameC, nameB));
	ASSERT_TRUE(writeRenamed(step2, three, nameD, nameB));
	doc = session.open(QString::fromStdString(three), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	ASSERT_EQ(fromUtf8(nameB), doc->sceneNode(d)->Name);
	const auto listError = [&]() {
		for (const SNodePropProblem &problem : doc->nodePropProblems(a))
			if (problem.Prop == LodNames && problem.Severity == SeverityError)
				return true;
		return false;
	};
	EXPECT_TRUE(listError());
	EXPECT_FALSE(doc->sceneNode(d)->Export & ExportShape) << doc->sceneNode(d)->ExportText.toStdString();
	QString error;
	const QStringList said = renameWithConsequences(doc, d, "free_again");
	EXPECT_TRUE(said.contains(QString("'%1' names '%2' in its LOD list, a name 3 nodes have now, so that no export follows it and builds no shape of '%1': renamed "
	                                  "to 'free_again', '%2' is no longer one of them, but 2 nodes still have the name and the error of the file stays; '%2' is "
	                                  "no LOD by its name then, and the export writes a shape of its own of it again unless its other properties keep it out.")
	        .arg(fromUtf8(nameA), fromUtf8(nameB))))
	    << said.join("\n").toStdString();
	EXPECT_TRUE(listError()) << "two nodes still have the name the list holds";
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNode(d)->Export & ExportShape) << doc->sceneNode(d)->ExportText.toStdString();
	EXPECT_FALSE(doc->sceneNode(a)->Export & ExportShape) << doc->sceneNode(a)->ExportText.toStdString();
	session.close(doc);
	NLMISC::CFile::deleteFile(step1);
	NLMISC::CFile::deleteFile(step2);
	NLMISC::CFile::deleteFile(three);
}

// A name three nodes have, as the pivot of the radial normals of a mesh: the export takes the nearest of them. The rename of one
// of them leaves two, the nearest of which may be another node than before: the rename says so
TEST_F(CUTMtledDocNodeProps, ARenameThatLeavesAPivotNameSeveralNodesHaveSaysTheExportTakesTheNearestOfThem)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	const std::vector<TSceneNodeId> meshes = plainMeshes(doc, 4);
	ASSERT_EQ(4u, meshes.size()) << PROPS_BUILDING << " has four meshes with a shape of their own";
	const std::string nameA = toUtf8(doc->sceneNode(meshes[0])->Name), nameB = toUtf8(doc->sceneNode(meshes[1])->Name),
	                  nameC = toUtf8(doc->sceneNode(meshes[2])->Name), nameD = toUtf8(doc->sceneNode(meshes[3])->Name);
	const TSceneNodeId a = meshes[0], d = meshes[3];
	session.close(doc);
	// C and D have the name of B, as the library writes them, and A names it as its pivot
	const std::string step = m_Scratch.dir() + "files/pivots1_" + NLMISC::CFile::getFilename(copy);
	const std::string three = m_Scratch.dir() + "files/pivots_" + NLMISC::CFile::getFilename(copy);
	ASSERT_TRUE(writeRenamed(copy, step, nameC, nameB));
	ASSERT_TRUE(writeRenamed(step, three, nameD, nameB));
	doc = session.open(QString::fromStdString(three), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	ASSERT_EQ(fromUtf8(nameB), doc->sceneNode(d)->Name);
	QString error;
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, a), RadialNormal28, CPropValue::fromString(nameB), 0, &error)) << error.toStdString();
	const QStringList said = renameWithConsequences(doc, d, "free_again");
	EXPECT_TRUE(said.contains(QString("'%1' names '%2' as the pivot of its radial normals (%3), a name 3 nodes have now, so that the export takes the nearest of "
	                                  "them to '%1' as the pivot: renamed to 'free_again', '%2' is no longer one of them, and the export takes the nearest of the 2 "
	                                  "nodes that still have the name.")
	        .arg(fromUtf8(nameA), fromUtf8(nameB), nodePropLabel(RadialNormal28))))
	    << said.join("\n").toStdString();
	session.close(doc);
	NLMISC::CFile::deleteFile(step);
	NLMISC::CFile::deleteFile(three);
}

// Each refusal of a rename, by the check and by the rename with the same reason, and nothing changes: no name, the name of
// another node in another case, a name that cannot name the shape file of the node, a LOD list that would name its own node
// or close a ring; a name that cannot name a file for a node the export names none after is taken. A character a LOD list of
// a .max file cannot hold: taken, said, and the save says it; refused where the list would name another node so
TEST_F(CUTMtledDocNodeProps, TheRefusalsOfARenameAndWhatItSays)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A");
	const TSceneNodeId lod = nodeNamed(doc, "FY_S2_palmtreeA_X");
	const TSceneNodeId pivot = nodeNamed(doc, "Dummy01");
	ASSERT_NE(NoSceneNode, tree);
	ASSERT_NE(NoSceneNode, lod);
	ASSERT_NE(NoSceneNode, pivot);
	ASSERT_TRUE(doc->sceneNode(tree)->Export & ExportShape);
	ASSERT_FALSE(doc->sceneNode(lod)->Export & ExportShape);
	QString error;
	expectRenameRefused(doc, lod, QString(), "needs a name");
	expectRenameRefused(doc, lod, "fy_s2_palmtree_a", "Another node of the scene is named 'FY_S2_palmtree_A'");
	expectRenameRefused(doc, tree, "fy_s2_palmtreea_x", "Another node of the scene is named 'FY_S2_palmtreeA_X'");
	expectRenameRefused(doc, tree, "palm/tree", "its shape under it ('palm/tree.shape')");
	expectRenameRefused(doc, tree, "palm/tree", "'/'");
	expectRenameRefused(doc, tree, "NUL", "device");
	// a half of a pair of UTF-16 units alone, a NUL character (which the library refuses for a name)
	expectRenameRefused(doc, lod, QString(QChar(0xd800)) + "a", "no character on its own");
	expectRenameRefused(doc, lod, QString("a") + QChar(0) + "b", "contains a NUL character");
	// the name it has: taken, nothing happens
	EXPECT_TRUE(doc->renameSceneNode(tree, "FY_S2_palmtree_A", &error)) << error.toStdString();
	EXPECT_EQ(0, doc->undoStack()->count());
	// the LOD node names no file: such a name is taken (the check alone)
	int references = -1;
	EXPECT_TRUE(doc->checkSceneNodeRename(lod, "lod:1", &error, &references)) << error.toStdString();
	EXPECT_EQ(1, references);
	// a ring: the list of the LOD node names a name the tree would take
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, lod), LodNames, CPropValue::fromStringList(std::vector<std::string>(1, "future_tree")), 0, &error))
	    << error.toStdString();
	expectRenameRefused(doc, tree, "future_tree", "would name each other in a ring");
	doc->undoStack()->undo();
	// its own list would name it
	std::vector<std::string> self(1, "FY_S2_palmtreeA_X");
	self.push_back("future_self");
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodNames, CPropValue::fromStringList(self), 0, &error)) << error.toStdString();
	expectRenameRefused(doc, tree, "future_self", "would name its own node");
	doc->undoStack()->undo();
	EXPECT_EQ(0, doc->undoStack()->index());

	// a character outside Windows-1252: the list holds '_' for it and names no node, the rename says so and the save too
	QStringList notes;
	ASSERT_TRUE(doc->renameSceneNode(lod, "tree_lod\xe6\x97\xa5", &error, &notes)) << error.toStdString();
	EXPECT_EQ("tree_lod\xe6\x97\xa5", toUtf8(doc->sceneNode(lod)->Name));
	EXPECT_EQ(std::vector<std::string>(1, "tree_lod_"), doc->nodeProps(tree)->value(LodNames).asStringList());
	EXPECT_TRUE(doc->undoStack()->undoText().contains("replaced by '_'")) << doc->undoStack()->undoText().toStdString();
	ASSERT_EQ(2, notes.size()) << notes.join("\n").toStdString();
	EXPECT_TRUE(notes[0].contains("Windows-1252") && notes[0].contains("'tree_lod_'")) << notes[0].toStdString();
	EXPECT_EQ(xrefSentence("FY_S2_palmtreeA_X", "tree_lod\xe6\x97\xa5").toStdString(), notes[1].toStdString());
	bool named = false;
	for (const SNodePropProblem &problem : doc->nodePropProblems(tree))
		named = named || (problem.Prop == LodNames && problem.Name == "tree_lod_");
	EXPECT_TRUE(named);
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	bool said = false;
	for (const QString &note : doc->saveNotes())
		said = said || (note.contains("Windows-1252") && note.contains("tree_lod_"));
	EXPECT_TRUE(said) << doc->saveNotes().join("\n").toStdString();
	doc->undoStack()->undo();
	// where '_' gives the name of another node, the list would name that node: refused
	ASSERT_TRUE(doc->renameSceneNode(pivot, "tree_lod_", &error)) << error.toStdString();
	expectRenameRefused(doc, lod, "tree_lod\xe6\x97\xa5", "names 'tree_lod_'");
	doc->undoStack()->undo();

	// an Instance shape that names the shape of the old name: said by the rename, before what it says of other files, and by
	// the notes of the name after it
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, pivot), InstanceShape, CPropValue::fromString("Dummy01.shape"), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->renameSceneNode(pivot, "pivot01", &error, &notes)) << error.toStdString();
	ASSERT_EQ(2, notes.size()) << notes.join("\n").toStdString();
	EXPECT_TRUE(notes[0].contains("Instance shape") && notes[0].contains("'Dummy01.shape'")) << notes[0].toStdString();
	EXPECT_EQ(xrefSentence("Dummy01", "pivot01").toStdString(), notes[1].toStdString());
	ASSERT_EQ(1, doc->sceneNodeNameNotes(pivot).size());
	EXPECT_EQ(notes[0].toStdString(), doc->sceneNodeNameNotes(pivot)[0].toStdString());
	doc->undoStack()->undo();
	EXPECT_TRUE(doc->sceneNodeNameNotes(pivot).isEmpty());
	session.close(doc);
}

// The root of a skeleton is the node named Bip01, at any depth of the scene, to the skeleton export, and the node the animation
// export takes first; both find it without the case of the letters and refuse a file with several nodes of the name. A rename
// away from that name and one to it say what the two exports then do, a change of the case alone says nothing of them, and a
// name that would make a second node of the name, at the top of the scene or under another node, is refused with the node that
// has it
TEST_F(CUTMtledDocNodeProps, ARenameOfTheRootOfASkeletonSaysWhatItsExportsDo)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_SKELETON, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId root = nodeNamed(doc, "Bip01");
	ASSERT_NE(NoSceneNode, root);
	ASSERT_EQ("Bip01", toUtf8(doc->sceneNode(root)->Name));
	ASSERT_EQ(NoSceneNode, doc->sceneNode(root)->Parent) << "Bip01 is at the top of the scene";
	ASSERT_FALSE(doc->nodeProps(root)->value(ExportNodeAnimation).asBool());
	// another node at the top of the scene that is no part of the skeleton by its name, and a node under another one, that
	// take any name (most nodes of the file are bound to a node of their name by a bone scale reference)
	TSceneNodeId top = NoSceneNode, inner = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *n = doc->sceneNode(id);
		if (id == root || !doc->checkSceneNodeRename(id, "a_name_of_the_test"))
			continue;
		if (n->Parent == NoSceneNode && top == NoSceneNode && !n->Name.startsWith("Bip"))
			top = id;
		if (n->Parent != NoSceneNode && inner == NoSceneNode)
			inner = id;
	}
	ASSERT_NE(NoSceneNode, top) << "the file has no node at the top of the scene beside Bip01 that takes a name";
	ASSERT_NE(NoSceneNode, inner) << "the file has no node under another one that takes a name";
	const QString topName = doc->sceneNode(top)->Name, innerName = doc->sceneNode(inner)->Name;
	QString error;
	const QString skeletonTo = "The skeleton export writes the skeleton of the node named Bip01, wherever it is in the scene and whatever the case of the "
	                           "letters: renamed to '%1', '%2' is that node, and the export writes a skeleton of it and the nodes under it.";
	const QString animationTo = "The animation export takes the node named Bip01 first, whatever the case of the letters, with the nodes under it: renamed to "
	                            "'%1', '%2' is that node, and the animation of this file holds its animation and that of the nodes under it.";

	// a second node of the name, at the top of the scene or under another node: refused, in any case of the letters, with the
	// node that has the name and where it is (before the rule of the name of another node, of which it is a case)
	for (const TSceneNodeId at : { top, inner })
	{
		for (const char *name : { "bip01", "BIP01" })
		{
			expectRenameRefused(doc, at, name,
			    QString("'%1' cannot be named '%2': the skeleton and animation exports start from the node named Bip01, wherever it is in the scene and "
			            "whatever the case of its letters, and 'Bip01' (at the top of the scene) has that name already. With two nodes of the name, which of "
			            "them 3ds Max finds is in nothing the file stores, and the exports write neither the skeleton nor the animation. Rename 'Bip01' "
			            "first, or choose another name.")
			        .arg(doc->sceneNode(at)->Name, QString::fromUtf8(name)));
		}
	}
	// the case of the letters alone: the same root to both exports
	{
		const QStringList said = checkedConsequences(doc, root, "BIP01");
		EXPECT_TRUE(holding(said, "The skeleton export").isEmpty()) << said.join("\n").toStdString();
		EXPECT_TRUE(holding(said, "The animation export").isEmpty()) << said.join("\n").toStdString();
	}

	// away from the name (its bone scale reference, which binds the name to that of another node, taken off first): no
	// skeleton of this file, the animation without the node and those under it; the node is no part of a skeleton by its name
	// any more, and other files name the bones
	expectRenameRefused(doc, root, "Root01", "'Bip01_ref_scale' does not start with 'Root01'");
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, root), BoneScale, CPropValue::fromBool(false), 0, &error)) << error.toStdString();
	const QStringList away = renameWithConsequences(doc, root, "Root01");
	EXPECT_TRUE(away.contains("The skeleton export writes the skeleton of the node named Bip01, wherever it is in the scene: renamed to 'Root01', 'Bip01' is no "
	                          "longer that node, and the export writes no skeleton of this file."))
	    << away.join("\n").toStdString();
	EXPECT_TRUE(away.contains("The animation export takes the node named Bip01 first, with the nodes under it: renamed to 'Root01', 'Bip01' is no longer that "
	                          "node, and the animation of this file no longer holds its animation and that of the nodes under it (a node with Export node "
	                          "animation on keeps its own)."))
	    << away.join("\n").toStdString();
	EXPECT_EQ(1, holding(away, "'Bip01' is a part of a skeleton: the skinned meshes and the animations of other files name the bones").size())
	    << away.join("\n").toStdString();
	EXPECT_EQ(1, holding(away, "A name that starts with Bip made 'Bip01' a part of a skeleton to the export, with the nodes under it: renamed to 'Root01' it is "
	                           "none")
	                 .size())
	    << away.join("\n").toStdString();

	// to the name, with no node of it left: in another case of the letters the root of the skeleton to both exports, and no
	// part of a skeleton to the shape process, which takes the name by its case
	{
		const QStringList said = checkedConsequences(doc, top, "bip01");
		EXPECT_TRUE(said.contains(skeletonTo.arg("bip01", topName))) << said.join("\n").toStdString();
		EXPECT_TRUE(said.contains(animationTo.arg("bip01", topName))) << said.join("\n").toStdString();
		EXPECT_TRUE(holding(said, "A name that starts with Bip makes").isEmpty()) << said.join("\n").toStdString();
	}
	// as it is written: a part of a skeleton to the shape process too
	{
		const QStringList said = checkedConsequences(doc, top, "Bip01");
		EXPECT_TRUE(said.contains(skeletonTo.arg("Bip01", topName))) << said.join("\n").toStdString();
		EXPECT_TRUE(said.contains(animationTo.arg("Bip01", topName))) << said.join("\n").toStdString();
		EXPECT_EQ(1, holding(said, "A name that starts with Bip makes 'Bip01' a part of a skeleton to the export").size()) << said.join("\n").toStdString();
	}
	// under another node: the root of the skeleton to both exports as well
	{
		const QStringList said = checkedConsequences(doc, inner, "BIP01");
		EXPECT_TRUE(said.contains(skeletonTo.arg("BIP01", innerName))) << said.join("\n").toStdString();
		EXPECT_TRUE(said.contains(animationTo.arg("BIP01", innerName))) << said.join("\n").toStdString();
	}
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	session.close(doc);

	// A file with a second node of the name under another node, as the library writes it: the exports refuse the file, and so
	// does the plan of an export, with the two nodes; with one of them renamed away the exports take the other one, which the
	// rename says, and a third node of the name is refused as a second one is
	const std::string second = m_Scratch.dir() + "files/second_" + NLMISC::CFile::getFilename(copy);
	ASSERT_TRUE(writeRenamed(copy, second, toUtf8(innerName), "bip01"));
	doc = session.open(QString::fromStdString(second), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	ASSERT_EQ("Bip01", toUtf8(doc->sceneNode(root)->Name));
	ASSERT_EQ("bip01", toUtf8(doc->sceneNode(inner)->Name));
	const QString innerParent = doc->sceneNode(doc->sceneNode(inner)->Parent)->Name;
	{
		SExportContent content;
		SExportPlan plan;
		ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
		EXPECT_EQ(2, content.Bip01Nodes.size()) << content.Bip01Nodes.join("; ").toStdString();
		EXPECT_TRUE(content.Bip01Nodes.contains("'Bip01' at the top of the scene")) << content.Bip01Nodes.join("; ").toStdString();
		EXPECT_TRUE(content.Bip01Nodes.contains(QString("'bip01' under '%1'").arg(innerParent))) << content.Bip01Nodes.join("; ").toStdString();
		ASSERT_TRUE(planSceneExport(content, false, plan, error)) << error.toStdString();
		EXPECT_EQ(1, plan.Problems.size()) << plan.Problems.join("\n").toStdString();
		for (const SExportKind &k : plan.Kinds)
		{
			if (k.Id != "skel" && k.Id != "anim")
				continue;
			EXPECT_FALSE(k.Runs) << k.Id.toStdString();
			EXPECT_TRUE(k.Reason.startsWith("2 nodes are named Bip01 (")) << k.Reason.toStdString();
			EXPECT_TRUE(k.Reason.endsWith("Rename all of them but one.")) << k.Reason.toStdString();
		}
		for (const SToolStep &s : plan.Steps)
			EXPECT_TRUE(s.Id != "skel" && s.Id != "anim") << s.Id.toStdString();
	}
	expectRenameRefused(doc, top, "BIP01", "has that name already. With two nodes of the name");
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, root), BoneScale, CPropValue::fromBool(false), 0, &error)) << error.toStdString();
	{
		const QStringList said = checkedConsequences(doc, root, "Root01");
		EXPECT_TRUE(holding(said, "The skeleton export writes").isEmpty()) << said.join("\n").toStdString();
		EXPECT_TRUE(holding(said, "The animation export takes").isEmpty()) << said.join("\n").toStdString();
		EXPECT_TRUE(said.contains(QString("2 nodes are named Bip01, and the skeleton and animation exports write neither the skeleton nor the animation of this "
		                                  "file with several: renamed to 'Root01', 'Bip01' is no longer one of them, and the exports start from 'bip01' (under "
		                                  "'%1'), the one node of the name left: the skeleton export writes the skeleton of it and the nodes under it, and the "
		                                  "animation export takes it first, with the nodes under it.")
		        .arg(innerParent)))
		    << said.join("\n").toStdString();
	}
	session.close(doc);
	NLMISC::CFile::deleteFile(second);
}

// A bone scale reference that names no node: the rename of another node to the name it holds says that the bone takes its
// scale from that node then. The reference of the renamed bone itself is its own name with the extension, another name after
// the rename: where that names one node the rename says which, and where it names several, which is an error of the file,
// the rename says the error with the nodes and the remedy
TEST_F(CUTMtledDocNodeProps, ARenameSaysTheNodeABoneScaleReferenceNamesAfterIt)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_SKELETON, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId bone = nodeNamed(doc, "sein_droit");
	const TSceneNodeId light = nodeNamed(doc, "Omni01");
	ASSERT_NE(NoSceneNode, bone);
	ASSERT_NE(NoSceneNode, light);
	ASSERT_NE(NoSceneNode, nodeNamed(doc, "sein_gauche_ref_scale"));
	ASSERT_TRUE(doc->nodeProps(bone)->value(BoneScale).asBool());
	const std::vector<TSceneNodeId> onlyBone(1, bone);
	QString error;
	// the reference of the bone names no node: 'sein_droit_new'
	ASSERT_TRUE(doc->setNodeProp(onlyBone, BoneScaleNameExt, CPropValue::fromString("_new"), 0, &error)) << error.toStdString();
	{
		const QStringList said = checkedConsequences(doc, light, "Sein_Droit_New");
		EXPECT_TRUE(said.contains("'sein_droit' takes its bone scale from the node named 'sein_droit_new' (its own name with its bone reference name extension), "
		                          "and no node has that name now: renamed to 'Sein_Droit_New', 'Omni01' is that node, which an export from 3ds Max then measures "
		                          "the scale of the bone against."))
		    << said.join("\n").toStdString();
	}
	doc->undoStack()->undo();
	// the reference of the renamed bone itself: 'sein_droit_scale' names no node, 'sein_gauche_ref_scale' names one
	ASSERT_TRUE(doc->setNodeProp(onlyBone, BoneScaleNameExt, CPropValue::fromString("_scale"), 0, &error)) << error.toStdString();
	{
		const QStringList said = renameWithConsequences(doc, bone, "sein_gauche_ref");
		EXPECT_TRUE(said.contains("'sein_droit' takes its bone scale from the node that its own name and its bone reference name extension name together, "
		                          "'sein_droit_scale' now, a name no node has: renamed to 'sein_gauche_ref', it takes it from 'sein_gauche_ref_scale', which an "
		                          "export from 3ds Max then measures the scale of the bone against."))
		    << said.join("\n").toStdString();
		// (the extension is kept: the reference named no node, and did not follow)
		EXPECT_EQ("_scale", doc->nodeProps(bone)->value(BoneScaleNameExt).asString());
		EXPECT_EQ("Rename 'sein_droit' to 'sein_gauche_ref'", doc->undoStack()->undoText().toStdString());
		EXPECT_TRUE(doc->nodePropProblems(bone).empty());
		doc->undoStack()->undo();
	}
	// ... and a name two nodes of the file have: the rename makes the reference an error of the file, and says so
	{
		uint twins = 0;
		for (TSceneNodeId id : doc->sceneNodeIds())
			twins += doc->sceneNode(id)->Name == "Bip01 Head_ref_scale" ? 1 : 0;
		ASSERT_EQ(2u, twins) << "the file has two nodes named 'Bip01 Head_ref_scale'";
		const QStringList said = renameWithConsequences(doc, bone, "Bip01 Head_ref");
		const QStringList shared = holding(said, "that is 'Bip01 Head_ref_scale', a name 2 nodes have ('Bip01 Head_ref_scale' under ");
		ASSERT_EQ(1, shared.size()) << said.join("\n").toStdString();
		EXPECT_TRUE(shared[0].startsWith("'sein_droit' takes its bone scale from the node that its own name and its bone reference name extension name together, "
		                                 "'sein_droit_scale' now, a name no node has: renamed to 'Bip01 Head_ref', "))
		    << shared[0].toStdString();
		EXPECT_TRUE(shared[0].endsWith("which is an error of the file: no export follows a name several nodes have. Give each of these nodes a name of its own, or "
		                               "choose another name for 'sein_droit'."))
		    << shared[0].toStdString();
		bool problem = false;
		for (const SNodePropProblem &p : doc->nodePropProblems(bone))
			problem = problem || (p.Prop == BoneScaleNameExt && p.Severity == SeverityError);
		EXPECT_TRUE(problem) << "the reference names two nodes, and the bone has no problem of it";
		doc->undoStack()->undo();
	}
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	session.close(doc);
}

// What a rename changes outside the file is said: the files the export writes under the name of the node, old and new (its
// shape in lower case, its vegetable, its character LOD, its default animation); the name of its instance in an instance
// group when it has no Instance name, of a cluster, of a dynamic portal; and that another file may show the node as an XRef
// object, which finds it without the case of the letters
TEST_F(CUTMtledDocNodeProps, ARenameSaysTheFilesAndTheNamesOtherFilesKnowTheNodeBy)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TABLE, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId id = nodeNamed(doc, "FY_Acc_Table_B_1");
	ASSERT_NE(NoSceneNode, id);
	ASSERT_TRUE(doc->sceneNode(id)->Export & ExportShape);
	ASSERT_EQ(NoSceneNode, doc->sceneNode(id)->Parent) << "the table is at the top of the scene";
	const std::vector<TSceneNodeId> one(1, id);
	const QString files = "The export names files after the node: renamed to '%1', it writes %2; the files of an earlier export stay under the old name, and "
	                      "what names them outside this file (a sheet, an instance group or a vegetable set of another file) does not follow the rename.";
	QString error;

	// the file of its shape, and the XRef objects of other files: nothing else
	EXPECT_EQ((QStringList() << files.arg("desk", "'desk.shape' in place of 'fy_acc_table_b_1.shape' (its shape)") << xrefSentence("FY_Acc_Table_B_1", "desk"))
	              .join("\n")
	              .toStdString(),
	    checkedConsequences(doc, id, "desk").join("\n").toStdString());
	// every file the export names after a node
	ASSERT_TRUE(doc->setNodeProp(one, Vegetable, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setNodeProp(one, CharacterLod, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setNodeProp(one, AutomaticAnimation, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		const QStringList said = checkedConsequences(doc, id, "Desk");
		EXPECT_TRUE(said.contains(files.arg("Desk", "'desk.shape' in place of 'fy_acc_table_b_1.shape' (its shape), 'Desk.veget' in place of "
		                                            "'FY_Acc_Table_B_1.veget' (its vegetable), 'Desk.clod' in place of 'FY_Acc_Table_B_1.clod' (its "
		                                            "character LOD), 'Desk.anim' in place of 'FY_Acc_Table_B_1.anim' (its default animation)")))
		    << said.join("\n").toStdString();
	}
	// the case of the letters alone: the shape keeps its file, the other files take the case, which is the same file where
	// file names take no case and another one where they do, and an XRef object finds the node
	{
		const QString sameFiles = "The export names files after the node as its name is written: renamed to '%1', it writes %2, names that differ from the "
		                          "old ones by the case of their letters alone. Where file names take no case (Windows) that is the same file, written "
		                          "again under the name it has; where they do (Linux) it is another file, and the file of an earlier export stays beside "
		                          "it under the old name.";
		const QStringList said = checkedConsequences(doc, id, "fy_acc_table_b_1");
		EXPECT_EQ(sameFiles.arg("fy_acc_table_b_1", "'fy_acc_table_b_1.veget' in place of 'FY_Acc_Table_B_1.veget' (its vegetable), 'fy_acc_table_b_1.clod' "
		                                            "in place of 'FY_Acc_Table_B_1.clod' (its character LOD), 'fy_acc_table_b_1.anim' in place of "
		                                            "'FY_Acc_Table_B_1.anim' (its default animation)")
		              .toStdString(),
		    said.join("\n").toStdString());
	}
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();

	// an instance of an instance group without an Instance name: the export names it after the node
	ASSERT_TRUE(doc->setNodeProp(one, InstanceGroup, CPropValue::fromString("street"), 0, &error)) << error.toStdString();
	{
		const QStringList said = checkedConsequences(doc, id, "desk");
		EXPECT_TRUE(said.contains("'FY_Acc_Table_B_1' is in the instance group 'street' without an Instance name, so the export names its instance after the "
		                          "node, 'desk' in place of 'FY_Acc_Table_B_1'; the game finds an instance by its name (the parts of a door, the flag and the "
		                          "buildings of an outpost, what is played on an instance), and what names 'FY_Acc_Table_B_1' there does not follow the "
		                          "rename."))
		    << said.join("\n").toStdString();
	}
	// with an Instance name, the instance keeps it
	ASSERT_TRUE(doc->setNodeProp(one, InstanceName, CPropValue::fromString("door_left"), 0, &error)) << error.toStdString();
	EXPECT_TRUE(holding(checkedConsequences(doc, id, "desk"), "the instance group 'street'").isEmpty());
	// a cluster is named after its node, whatever its Instance name
	ASSERT_TRUE(doc->setNodeProp(one, AccelType, CPropValue::fromInt(2), 0, &error)) << error.toStdString();
	{
		const QStringList said = checkedConsequences(doc, id, "desk");
		EXPECT_TRUE(said.contains("'FY_Acc_Table_B_1' is a cluster of the instance group 'street', and the export names a cluster after its node, 'desk' in "
		                          "place of 'FY_Acc_Table_B_1'; what names the cluster outside this file does not follow the rename."))
		    << said.join("\n").toStdString();
	}
	// a dynamic portal by its Instance name, else after its node
	ASSERT_TRUE(doc->setNodeProp(one, AccelType, CPropValue::fromInt(1), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setNodeProp(one, AccelDynamicPortal, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
	EXPECT_TRUE(holding(checkedConsequences(doc, id, "desk"), "the instance group 'street'").isEmpty());
	ASSERT_TRUE(doc->resetNodeProp(one, InstanceName, &error)) << error.toStdString();
	{
		const QStringList said = checkedConsequences(doc, id, "desk");
		EXPECT_TRUE(said.contains("'FY_Acc_Table_B_1' is a dynamic portal of the instance group 'street' without an Instance name, so the export names the "
		                          "portal after the node, 'desk' in place of 'FY_Acc_Table_B_1'; the game opens and closes a dynamic portal by its name, and "
		                          "what names 'FY_Acc_Table_B_1' there does not follow the rename."))
		    << said.join("\n").toStdString();
	}
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	session.close(doc);
}

// What else the exports name after a node is said by its rename: the entries of the skeleton weight template of a node
// flagged for it; the start of the names of the animation tracks of a node the animation export takes, with Prefix tracks
// with node name on and no Instance name; the shape of the instance of a node in an instance group without an Instance
// shape, where this file writes no shape of that name. That another file may show the node as an XRef object is said of
// the kinds an export takes through such an object, a bone and a helper among them, and last
TEST_F(CUTMtledDocNodeProps, ARenameSaysTheNamesTheExportsTakeFromTheNode)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	QString error;
	{
		CDocument *doc = openCopy(session, PROPS_SKELETON, copy);
		ASSERT_TRUE(doc);
		const TSceneNodeId root = nodeNamed(doc, "Bip01");
		ASSERT_NE(NoSceneNode, root);
		const std::vector<TSceneNodeId> onlyRoot(1, root);
		const QString prefixed = QString("'Bip01' has '%1' on and no Instance name, so the animation export starts the names of its tracks, and of those of the "
		                                 "nodes under it, with the name of the node, '%2.' in place of 'Bip01.'; what plays the animation of this file finds "
		                                 "the tracks by their names, and does not follow the rename.")
		                             .arg(nodePropLabel(AnimationPrefixName));
		// the root of the skeleton is a node the animation export takes: without the switch its tracks have no name of a node
		EXPECT_TRUE(holding(checkedConsequences(doc, root, "BIP01"), "so the animation export starts the names of its tracks").isEmpty());
		ASSERT_TRUE(doc->setNodeProp(onlyRoot, AnimationPrefixName, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
		{
			const QStringList said = checkedConsequences(doc, root, "BIP01");
			EXPECT_TRUE(said.contains(prefixed.arg("BIP01"))) << said.join("\n").toStdString();
		}
		// renamed away from the name the animation export finds it by, it is in no animation, and nothing is said of its
		// tracks; Export node animation keeps it in
		ASSERT_TRUE(doc->setNodeProp(onlyRoot, BoneScale, CPropValue::fromBool(false), 0, &error)) << error.toStdString();
		EXPECT_TRUE(holding(checkedConsequences(doc, root, "Root01"), "so the animation export starts the names of its tracks").isEmpty());
		ASSERT_TRUE(doc->setNodeProp(onlyRoot, ExportNodeAnimation, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
		{
			const QStringList said = checkedConsequences(doc, root, "Root01");
			EXPECT_TRUE(said.contains(prefixed.arg("Root01"))) << said.join("\n").toStdString();
		}

		// a bone flagged for the skeleton weight template: the entries of the template are named after it. A bone is a node
		// an XRef object of another file can show too, which is said last
		TSceneNodeId bone = NoSceneNode;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			const SSceneNode *n = doc->sceneNode(id);
			if (id == root || n->Kind != SceneNodeBone || n->Hidden || !nodePropApplies(*n, ExportSwt) || !doc->checkSceneNodeRename(id, "a_bone"))
				continue;
			bone = id;
			break;
		}
		ASSERT_NE(NoSceneNode, bone) << "the file has no bone that takes a name";
		const QString boneName = doc->sceneNode(bone)->Name;
		const QString weighted = QString("'%1' is in the skeleton weight template of this file ('%2' is on), whose entries the export names after the node: "
		                                 "'a_bone.rotquat', 'a_bone.pos' and 'a_bone.scale' in place of '%1.rotquat', '%1.pos' and '%1.scale'. A template "
		                                 "weights the animation channels of these names, those of the bones of a skeleton: the skeletons it is used with do "
		                                 "not follow the rename.")
		                             .arg(boneName, nodePropLabel(ExportSwt));
		{
			const QStringList said = checkedConsequences(doc, bone, "a_bone");
			EXPECT_TRUE(holding(said, "skeleton weight template").isEmpty()) << said.join("\n").toStdString();
			ASSERT_FALSE(said.isEmpty());
			EXPECT_EQ(xrefSentence(boneName, "a_bone").toStdString(), said.last().toStdString());
		}
		ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, bone), ExportSwt, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
		{
			const QStringList said = checkedConsequences(doc, bone, "a_bone");
			EXPECT_TRUE(said.contains(weighted)) << said.join("\n").toStdString();
			EXPECT_EQ(xrefSentence(boneName, "a_bone").toStdString(), said.last().toStdString());
		}
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		session.close(doc);
	}
	{
		CDocument *doc = openCopy(session, PROPS_TREE, copy);
		ASSERT_TRUE(doc);
		const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A"), helper = nodeNamed(doc, "Dummy01");
		ASSERT_NE(NoSceneNode, tree);
		ASSERT_NE(NoSceneNode, helper);
		ASSERT_EQ(SceneNodeHelper, doc->sceneNode(helper)->Kind);
		const std::vector<TSceneNodeId> onlyHelper(1, helper), onlyTree(1, tree);
		// a helper is a node an XRef object of another file can show (an instance group places a dummy): the one thing the
		// rename of this one says, and not for the case of its letters alone
		EXPECT_EQ(xrefSentence("Dummy01", "pivot").toStdString(), checkedConsequences(doc, helper, "pivot").join("\n").toStdString());
		EXPECT_TRUE(checkedConsequences(doc, helper, "DUMMY01").isEmpty()) << checkedConsequences(doc, helper, "DUMMY01").join("\n").toStdString();
		// in an instance group without an Instance shape, the shape of its instance has the name of the node, and this file
		// writes no shape of a helper
		ASSERT_TRUE(doc->setNodeProp(onlyHelper, InstanceGroup, CPropValue::fromString("street"), 0, &error)) << error.toStdString();
		const QString placed = "'Dummy01' is in the instance group 'street' without an Instance shape, so the export names the shape of its instance after the "
		                       "node: the group places 'pivot.shape' in place of 'dummy01.shape' then. This file writes no shape of that name: it has to come "
		                       "from another file, or the Instance shape of 'Dummy01' is to name the shape it places.";
		{
			const QStringList said = checkedConsequences(doc, helper, "pivot");
			EXPECT_TRUE(said.contains(placed)) << said.join("\n").toStdString();
			EXPECT_EQ(xrefSentence("Dummy01", "pivot").toStdString(), said.last().toStdString());
		}
		// (the case of the letters alone names the same shape; an Instance shape names the shape whatever the node is called)
		EXPECT_TRUE(holding(checkedConsequences(doc, helper, "DUMMY01"), "without an Instance shape").isEmpty());
		ASSERT_TRUE(doc->setNodeProp(onlyHelper, InstanceShape, CPropValue::fromString("palm.shape"), 0, &error)) << error.toStdString();
		EXPECT_TRUE(holding(checkedConsequences(doc, helper, "pivot"), "without an Instance shape").isEmpty());
		// a node whose shape this file writes: the file of the shape follows the name with the group, which the files say
		ASSERT_TRUE(doc->setNodeProp(onlyTree, InstanceGroup, CPropValue::fromString("street"), 0, &error)) << error.toStdString();
		{
			const QStringList said = checkedConsequences(doc, tree, "palm_tree");
			EXPECT_TRUE(holding(said, "without an Instance shape").isEmpty()) << said.join("\n").toStdString();
			EXPECT_EQ(1, holding(said, "'palm_tree.shape' in place of 'fy_s2_palmtree_a.shape' (its shape)").size()) << said.join("\n").toStdString();
		}
		// the tracks of a node with Export node animation on start with its name when the switch is on, unless it has an
		// Instance name, which they start with then
		ASSERT_TRUE(doc->setNodeProp(onlyTree, ExportNodeAnimation, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->setNodeProp(onlyTree, AnimationPrefixName, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
		EXPECT_EQ(1, holding(checkedConsequences(doc, tree, "palm_tree"), "with the name of the node, 'palm_tree.' in place of 'FY_S2_palmtree_A.'").size());
		ASSERT_TRUE(doc->setNodeProp(onlyTree, InstanceName, CPropValue::fromString("door"), 0, &error)) << error.toStdString();
		EXPECT_TRUE(holding(checkedConsequences(doc, tree, "palm_tree"), "so the animation export starts the names of its tracks").isEmpty());
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		session.close(doc);
	}
}

// A morph target gives its name to the blend shape of the mesh and to the animation track of the blend shape: the rename of a
// target says so with the mesh and the names of the track, old and new; the targets are those the library reads as the
// exports find them
TEST_F(CUTMtledDocNodeProps, ARenameOfAMorphTargetSaysTheBlendShapeAndItsTrack)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_MORPH, copy);
	ASSERT_TRUE(doc);
	const std::vector<std::pair<std::string, std::string>> targets = libraryMorphTargets(copy);
	ASSERT_FALSE(targets.empty()) << PROPS_MORPH << " has a mesh with morph targets";
	// a target and its mesh that the document knows by names of their own
	TSceneNodeId target = NoSceneNode, mesh = NoSceneNode;
	std::set<std::string> targetNames;
	for (const std::pair<std::string, std::string> &t : targets)
	{
		targetNames.insert(t.first);
		uint targetCount = 0, meshCount = 0;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			targetCount += toUtf8(doc->sceneNode(id)->Name) == t.first ? 1 : 0;
			meshCount += toUtf8(doc->sceneNode(id)->Name) == t.second ? 1 : 0;
		}
		if (target == NoSceneNode && targetCount == 1 && meshCount == 1)
		{
			target = nodeNamed(doc, t.first.c_str());
			mesh = nodeNamed(doc, t.second.c_str());
		}
	}
	ASSERT_NE(NoSceneNode, target) << "no morph target with a name of its own among the " << targets.size() << " of the file";
	const QString targetName = doc->sceneNode(target)->Name, meshName = doc->sceneNode(mesh)->Name;
	const QStringList said = checkedConsequences(doc, target, "renamed_target");
	EXPECT_TRUE(said.contains(QString("'%1' is a morph target of '%2': the export names the blend shape after its target node, in the shape of '%2' and in the "
	                                  "animation track of the blend shape, 'renamed_targetMorphFactor' in place of '%1MorphFactor'; the animations exported "
	                                  "from other files name that track by the old name and do not follow the rename.")
	        .arg(targetName, meshName)))
	    << said.join("\n").toStdString();
	// every target says it, and no other node does
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		QString why;
		QStringList consequences;
		if (!doc->checkSceneNodeRename(id, "another_name_of_the_test", &why, nullptr, &consequences))
			continue;
		EXPECT_EQ(targetNames.count(toUtf8(doc->sceneNode(id)->Name)) != 0, !holding(consequences, "is a morph target of").isEmpty())
		    << toUtf8(doc->sceneNode(id)->Name) << ": " << consequences.join("\n").toStdString();
	}
	session.close(doc);
}

// The view's shape of a mesh has the blend shapes of its morph targets under the names of the target nodes: after the
// rename of a target the shape of the mesh is built again and has the blend shape under the new name, without a load, and
// the undo gives the old name back
TEST_F(CUTMtledDocNodeProps, TheShapeOfAMeshFollowsTheRenameOfItsMorphTarget)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_MORPH, copy);
	ASSERT_TRUE(doc);
	// how many times a shape holds a name as one of its texts (the blend shapes of a mesh are stored with their names)
	const auto named = [](NL3D::IShape *shape, const std::string &name) {
		const std::string bytes = shapeBytes(shape);
		const uint32 length = (uint32)name.size();
		const std::string text = std::string((const char *)&length, 4) + name;
		uint count = 0;
		for (std::string::size_type at = bytes.find(text); at != std::string::npos; at = bytes.find(text, at + 1))
			++count;
		return count;
	};
	// a target and its mesh that the document knows by names of their own, the mesh built with the blend shape of the target
	TSceneNodeId target = NoSceneNode;
	int shape = -1;
	for (const std::pair<std::string, std::string> &t : libraryMorphTargets(copy))
	{
		TSceneNodeId targetNode = NoSceneNode, meshNode = NoSceneNode;
		uint targetCount = 0, meshCount = 0;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			if (toUtf8(doc->sceneNode(id)->Name) == t.first)
			{
				targetNode = id;
				++targetCount;
			}
			if (toUtf8(doc->sceneNode(id)->Name) == t.second)
			{
				meshNode = id;
				++meshCount;
			}
		}
		if (targetCount != 1 || meshCount != 1 || doc->sceneNode(meshNode)->Shapes.size() != 1 || !doc->checkSceneNodeRename(targetNode, "renamed_target"))
			continue;
		const int built = doc->sceneNode(meshNode)->Shapes[0];
		if (!doc->shapes()[built].Shape || named(doc->shapes()[built].Shape, t.first) == 0)
			continue;
		target = targetNode;
		shape = built;
		break;
	}
	ASSERT_NE(NoSceneNode, target) << PROPS_MORPH << " has no mesh the editor builds with the blend shape of a morph target";
	const std::string targetName = toUtf8(doc->sceneNode(target)->Name);
	const uint before = named(doc->shapes()[shape].Shape, targetName);
	ASSERT_EQ(0u, named(doc->shapes()[shape].Shape, "renamed_target"));
	QString error;
	ASSERT_TRUE(doc->renameSceneNode(target, "renamed_target", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(doc->shapes()[shape].Shape != nullptr);
	EXPECT_EQ(before, named(doc->shapes()[shape].Shape, "renamed_target")) << "the shape of the mesh has no blend shape under the new name of its target";
	EXPECT_EQ(0u, named(doc->shapes()[shape].Shape, targetName)) << "the shape of the mesh has a blend shape under the name its target had";
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(before, named(doc->shapes()[shape].Shape, targetName));
	EXPECT_EQ(0u, named(doc->shapes()[shape].Shape, "renamed_target"));
	session.close(doc);
}

// An Instance shape that names the shape of the name another node had is said while the name differs from the file, on the
// node whose Instance shape it is and on the node that was renamed, not only once by the rename
TEST_F(CUTMtledDocNodeProps, AnInstanceShapeThatNamesTheShapeOfARenamedNodeIsSaidOnBothNodes)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A"), helper = nodeNamed(doc, "Dummy01");
	ASSERT_NE(NoSceneNode, tree);
	ASSERT_NE(NoSceneNode, helper);
	const std::vector<TSceneNodeId> onlyHelper(1, helper);
	QString error;
	ASSERT_TRUE(doc->setNodeProp(onlyHelper, InstanceShape, CPropValue::fromString("FY_S2_palmtree_A.shape"), 0, &error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNodeNameNotes(helper).isEmpty());
	EXPECT_TRUE(doc->sceneNodeNameNotes(tree).isEmpty());
	const QString note = "The Instance shape of 'Dummy01' is 'FY_S2_palmtree_A.shape', the shape of 'palm_tree' by the name it had: an instance group places "
	                     "that shape, not 'palm_tree.shape', which the export writes of 'palm_tree' now. Set the Instance shape of 'Dummy01' again if it is "
	                     "to follow the name.";
	const QStringList said = renameWithConsequences(doc, tree, "palm_tree");
	EXPECT_TRUE(said.contains(note)) << said.join("\n").toStdString();
	// while the name differs from the file: on the node whose Instance shape it is, and on the node that was renamed
	EXPECT_EQ(note.toStdString(), doc->sceneNodeNameNotes(helper).join("\n").toStdString());
	EXPECT_EQ(note.toStdString(), doc->sceneNodeNameNotes(tree).join("\n").toStdString());
	EXPECT_TRUE(doc->sceneNodeNameNotes(nodeNamed(doc, "FY_S2_palmtreeA_X")).isEmpty());
	// the Instance shape set again: it names the shape the export writes now, and nothing is to say
	ASSERT_TRUE(doc->setNodeProp(onlyHelper, InstanceShape, CPropValue::fromString("palm_tree.shape"), 0, &error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNodeNameNotes(helper).isEmpty());
	EXPECT_TRUE(doc->sceneNodeNameNotes(tree).isEmpty());
	doc->undoStack()->undo();
	EXPECT_EQ(note.toStdString(), doc->sceneNodeNameNotes(helper).join("\n").toStdString());
	// the rename undone: the node has the name of the file
	doc->undoStack()->undo();
	EXPECT_TRUE(doc->sceneNodeNameNotes(helper).isEmpty());
	EXPECT_TRUE(doc->sceneNodeNameNotes(tree).isEmpty());
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	session.close(doc);
}

// The root of a skeleton is found by its name as the skeleton and animation exports find it, in the plan of an export as in
// what a rename says: a name with a letter that the exports lower to a letter of Bip01, and that Qt does not fold to it, is
// the root to them, and the plan runs the skeleton export
TEST_F(CUTMtledDocNodeProps, ThePlanOfAnExportFindsTheRootOfASkeletonAsTheExportsDo)
{
	// (the capital I with a dot above, which NeL lowers to i)
	const std::string dotted = "B\xC4\xB0p01";
	ASSERT_EQ("bip01", NLMISC::toLower(dotted));
	ASSERT_NE(0, fromUtf8(dotted).compare("Bip01", Qt::CaseInsensitive)) << "Qt folds the letter too: the name no longer tells the two comparisons apart";
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_SKELETON, copy);
	ASSERT_TRUE(doc);
	const TSceneNodeId root = nodeNamed(doc, "Bip01");
	ASSERT_NE(NoSceneNode, root);
	QString error;
	SExportContent content;
	ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
	EXPECT_EQ(1, content.Bip01Nodes.size());
	// (its bone scale reference binds the name of the root to that of another node)
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, root), BoneScale, CPropValue::fromBool(false), 0, &error)) << error.toStdString();
	// renamed to that name it is the root still: the rename says nothing of a skeleton that is no longer written, and the
	// plan of an export has the skeleton
	const QStringList said = renameWithConsequences(doc, root, fromUtf8(dotted));
	EXPECT_TRUE(holding(said, "The skeleton export").isEmpty()) << said.join("\n").toStdString();
	EXPECT_TRUE(holding(said, "The animation export").isEmpty()) << said.join("\n").toStdString();
	content = SExportContent();
	ASSERT_TRUE(exportContentOf(*doc, content, error)) << error.toStdString();
	EXPECT_EQ(1, content.Bip01Nodes.size()) << "the plan of an export does not find the root of the skeleton that the exports find";
	while (doc->undoStack()->canUndo())
		doc->undoStack()->undo();
	session.close(doc);
}

// The sequence of a LOD node through a rename: a node in the LOD list of another has no shape of its own; renamed, with the
// list that follows it, it has none either, and the edit of its material and the assignment that follow leave its emptied
// shape emptied, while the shape of the node of the list is built with it and reads its material
TEST_F(CUTMtledDocNodeProps, ALodNodeRenamedHasNoShapeOfItsOwnThroughTheEditsOfItsMaterial)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	const std::vector<TSceneNodeId> meshes = plainMeshes(doc, 2);
	ASSERT_EQ(2u, meshes.size()) << "the file has two meshes with a shape of their own";
	const TSceneNodeId master = meshes[0], lod = meshes[1];
	const SSceneNode loaded = *doc->sceneNode(lod);
	const int own = loaded.Shapes[0];
	const int masterShape = doc->sceneNode(master)->Shapes[0];
	const std::vector<TSceneNodeId> masterOnly(1, master);
	TNodeId other = NoNode;
	for (TNodeId id : doc->materialList())
		if (other == NoNode && id != loaded.Material && doc->canAssignMaterial(lod, -1, id))
			other = id;
	ASSERT_NE(NoNode, other);
	QString error;
	// a LOD of the master: no shape of its own, in the shape of the master, which reads its material
	const auto lodOfTheMaster = [&](const char *after) {
		SCOPED_TRACE(after);
		const SSceneNode *n = doc->sceneNode(lod);
		EXPECT_EQ(master, n->LodOf);
		EXPECT_TRUE(n->Export & ExportLod) << n->ExportText.toStdString();
		EXPECT_FALSE(n->Export & ExportShape) << n->ExportText.toStdString();
		EXPECT_TRUE(doc->shapes()[own].Shape == nullptr) << "the LOD node has a shape of its own again";
		EXPECT_TRUE(std::find(n->Shapes.begin(), n->Shapes.end(), own) == n->Shapes.end()) << "the node still names its own shape";
		EXPECT_EQ(NoSceneNode, doc->nodeOfShape(own));
		EXPECT_TRUE(doc->shapes()[masterShape].Shape != nullptr) << doc->shapes()[masterShape].SkipReason.toStdString();
		EXPECT_TRUE(std::find(n->Shapes.begin(), n->Shapes.end(), masterShape) != n->Shapes.end()) << "the shape of the master does not draw its LOD";
		const std::vector<int> reading = doc->shapesUsing(n->Material);
		EXPECT_TRUE(std::find(reading.begin(), reading.end(), masterShape) != reading.end()) << "the shape of the master does not read the material of its LOD";
		EXPECT_TRUE(std::find(reading.begin(), reading.end(), own) == reading.end()) << "the emptied shape still reads the material";
	};
	ASSERT_TRUE(doc->setNodeProp(masterOnly, LodNames, CPropValue::fromStringList(std::vector<std::string>(1, toUtf8(loaded.Name))), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	lodOfTheMaster("the LOD list edit");
	// renamed: the list follows, the node stays the LOD it was
	ASSERT_TRUE(doc->renameSceneNode(lod, "lod_renamed", &error)) << error.toStdString();
	EXPECT_EQ(QString("Rename '%1' to 'lod_renamed' (and in 1 LOD list)").arg(loaded.Name).toStdString(), doc->undoStack()->undoText().toStdString());
	EXPECT_EQ(std::vector<std::string>(1, "lod_renamed"), doc->nodeProps(master)->value(LodNames).asStringList());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	lodOfTheMaster("the rename");
	// an edit of its material that builds the shapes again, and an assignment to it
	ASSERT_TRUE(doc->rename(loaded.Material, "renamed by the test", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	lodOfTheMaster("an edit of its material after the rename");
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, lod), other, -1, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	lodOfTheMaster("an assignment after the rename");
	// every step undone, one by one: a LOD until the LOD edit itself is undone, its own shape then, as the load built it
	for (int step = 0; step < 3; ++step)
	{
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		lodOfTheMaster("an undo");
	}
	EXPECT_EQ(loaded.Name, doc->sceneNode(lod)->Name);
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_FALSE(doc->isDirty());
	EXPECT_TRUE(doc->sceneNode(lod)->Export & ExportShape) << doc->sceneNode(lod)->ExportText.toStdString();
	EXPECT_TRUE(doc->shapes()[own].Shape != nullptr) << doc->shapes()[own].SkipReason.toStdString();
	QString difference;
	EXPECT_TRUE(doc->sceneNode(lod)->sameContent(loaded, &difference)) << difference.toStdString();
	session.close(doc);
}

// The lights of the file follow the rename of a light: what the Lighting panel reads of them has the light under its new
// name, and under the name it had after the undo
TEST_F(CUTMtledDocNodeProps, TheLightsOfTheFileFollowTheRenameOfALight)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_BUILDING, copy);
	ASSERT_TRUE(doc);
	CMaxBackend *backend = dynamic_cast<CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	// a light with a name of its own
	TSceneNodeId light = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		if (light != NoSceneNode || doc->sceneNode(id)->Kind != SceneNodeLight)
			continue;
		uint count = 0;
		for (TSceneNodeId o : doc->sceneNodeIds())
			count += doc->sceneNode(o)->Name.compare(doc->sceneNode(id)->Name, Qt::CaseInsensitive) == 0 ? 1 : 0;
		if (count == 1)
			light = id;
	}
	ASSERT_NE(NoSceneNode, light) << PROPS_BUILDING << " has a light with a name of its own";
	const QString had = doc->sceneNode(light)->Name;
	const auto lightNames = [&]() {
		std::vector<CMaxBackend::SFileLight> lights;
		std::string err;
		EXPECT_TRUE(backend->fileLights(lights, err)) << err;
		std::multiset<std::string> names;
		for (const CMaxBackend::SFileLight &l : lights)
			names.insert(l.Name);
		return names;
	};
	const std::multiset<std::string> before = lightNames();
	ASSERT_EQ(1u, before.count(toUtf8(had)));
	int told = 0;
	QObject::connect(doc, &CDocument::fileLightsChanged, [&told]() { ++told; });
	QString error;
	// (a light is a node an XRef object of another file can show: said, and nothing else)
	EXPECT_EQ(xrefSentence(had, "renamed_light").toStdString(), renameWithConsequences(doc, light, "renamed_light").join("\n").toStdString());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(1, told);
	std::multiset<std::string> renamed = before;
	renamed.erase(toUtf8(had));
	renamed.insert("renamed_light");
	EXPECT_TRUE(lightNames() == renamed) << "the lights of the file do not have the light under its new name";
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_EQ(2, told);
	EXPECT_TRUE(lightNames() == before);
	session.close(doc);
}

// A name the file stores as no text (a half of a pair of UTF-16 code units, a NUL in it): the document shows it as it reads
// and says so with the load; a save of another edit leaves it in the file as it is stored; its node is renamed as any other
// and the saved file has the new name; the undo of the rename, saved, gives the code units the file had, and every step
// undone the file from before, byte for byte
TEST_F(CUTMtledDocNodeProps, ANameThatIsNoTextStaysAsItIsStoredUntilItsNodeIsRenamed)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	session.close(doc);
	ucstring half, nul;
	half.push_back('D');
	half.push_back(0xd800);
	half.push_back('y');
	nul.push_back('D');
	nul.push_back(0);
	nul.push_back('y');
	const ucstring stored[] = { half, nul };
	const ucstring named = NLMISC::CUtfStringView(std::string("pivot_named")).toUtf16();
	for (size_t v = 0; v < 2; ++v)
	{
		SCOPED_TRACE(v == 0 ? "a half of a pair of code units" : "a NUL");
		const std::string file = m_Scratch.dir() + "files/" + (v == 0 ? "half_" : "nul_") + NLMISC::CFile::getFilename(copy);
		if (NLMISC::CFile::fileExists(file + ".bak"))
			NLMISC::CFile::deleteFile(file + ".bak");
		ASSERT_TRUE(writeNameUnits(copy, file, "Dummy01", stored[v]));
		const std::vector<uint8> original = bytesOf(file);
		const std::vector<ucstring> names = libraryNames(file);
		ASSERT_EQ(1, (int)std::count(names.begin(), names.end(), stored[v]));
		doc = session.open(QString::fromStdString(file), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		// shown as it reads, and said with the load, with the remedy. A half of a pair reads as a replacement character for
		// each of the three bytes it is in UTF-8, which is the text of no such name; a NUL reads as itself
		const QString shown = fromUtf8(ucstring(stored[v]).toUtf8());
		EXPECT_EQ((v == 0 ? QString("D") + QString(3, QChar(0xfffd)) + "y" : QString("D") + QChar(0) + "y").toStdString(), shown.toStdString());
		EXPECT_EQ(3 + (v == 0 ? 2 : 0), shown.size());
		EXPECT_EQ(v == 1, toUtf8(shown) == ucstring(stored[v]).toUtf8());
		TSceneNodeId node = NoSceneNode;
		for (TSceneNodeId id : doc->sceneNodeIds())
			if (doc->sceneNode(id)->Name == shown)
				node = id;
		ASSERT_NE(NoSceneNode, node) << "no node is shown as the stored name reads";
		bool said = false;
		for (const SProblem &message : doc->messages())
			said = said || (message.Text.contains("is no text as the file stores it") && message.Remedy.contains("Rename the node") && message.Node == shown);
		EXPECT_TRUE(said) << "the load says nothing of the name";
		// a save of another edit: the name stays as it is stored
		const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A");
		ASSERT_NE(NoSceneNode, tree);
		QString error;
		ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, tree), LodDistMax, CPropValue::fromFloat(123.f), 0, &error)) << error.toStdString();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_TRUE(libraryNames(file) == names) << "the save of another edit wrote a name";
		// the node takes a name of text as any other; saved, the file has it
		QString why;
		EXPECT_TRUE(doc->canRenameSceneNode(node, &why)) << why.toStdString();
		ASSERT_TRUE(doc->renameSceneNode(node, "pivot_named", &error)) << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		{
			std::vector<ucstring> want = names;
			std::replace(want.begin(), want.end(), stored[v], named);
			EXPECT_TRUE(libraryNames(file) == want) << "the saved file has not the new name in place of the stored one";
		}
		// the rename undone: the name as it reads, and saved, the code units the file had
		doc->undoStack()->undo();
		EXPECT_EQ(shown, doc->sceneNode(node)->Name);
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_TRUE(libraryNames(file) == names) << "the undo of the rename, saved, does not give the name the file had";
		// redone and undone with every other step: the file from before
		doc->undoStack()->redo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		while (doc->undoStack()->canUndo())
			doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_TRUE(bytesOf(file) == original) << "every step undone and saved does not give the original file";
		session.close(doc);
		NLMISC::CFile::deleteFile(file);
		if (NLMISC::CFile::fileExists(file + ".bak"))
			NLMISC::CFile::deleteFile(file + ".bak");
	}
}

// A bone scale reference is the bone's own name with an extension: a rename of the node it names takes the extension that
// names it after, as does a rename of the bone; where no extension can, the rename is refused with the reason. The rename of a
// bone says that other files name the bones of a skeleton
TEST_F(CUTMtledDocNodeProps, ABoneScaleReferenceFollowsTheRename)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_SKELETON, copy);
	ASSERT_TRUE(doc);
	const std::vector<uint8> original = bytesOf(copy);
	const TSceneNodeId bone = nodeNamed(doc, "Bip01 Spine");
	const TSceneNodeId scale = nodeNamed(doc, "Bip01 Spine_ref_scale");
	ASSERT_NE(NoSceneNode, bone);
	ASSERT_NE(NoSceneNode, scale);
	ASSERT_TRUE(doc->nodeProps(bone)->value(BoneScale).asBool());
	ASSERT_EQ("_ref_scale", doc->nodeProps(bone)->value(BoneScaleNameExt).asString());
	QString error;
	// the node the bone names
	QStringList notes;
	ASSERT_TRUE(doc->renameSceneNode(scale, "Bip01 Spine_scaled", &error, &notes)) << error.toStdString();
	EXPECT_EQ("Rename 'Bip01 Spine_ref_scale' to 'Bip01 Spine_scaled' (and in 1 bone scale)", doc->undoStack()->undoText().toStdString());
	EXPECT_EQ("_scaled", doc->nodeProps(bone)->value(BoneScaleNameExt).asString());
	EXPECT_TRUE(doc->nodePropProblems(bone).empty()) << doc->nodePropProblems(bone)[0].Text.toStdString();
	doc->undoStack()->undo();
	EXPECT_EQ("_ref_scale", doc->nodeProps(bone)->value(BoneScaleNameExt).asString());
	expectRenameRefused(doc, scale, "Spine_ref", "does not start with 'Bip01 Spine'");
	// the bone itself: its reference goes on naming the node
	ASSERT_TRUE(doc->renameSceneNode(bone, "Bip01 Spin", &error, &notes)) << error.toStdString();
	EXPECT_EQ("e_ref_scale", doc->nodeProps(bone)->value(BoneScaleNameExt).asString());
	EXPECT_EQ("Rename 'Bip01 Spine' to 'Bip01 Spin' (and in 1 bone scale)", doc->undoStack()->undoText().toStdString());
	bool skeleton = false;
	for (const QString &note : notes)
		skeleton = skeleton || note.contains("part of a skeleton");
	EXPECT_TRUE(skeleton) << notes.join("\n").toStdString();
	doc->undoStack()->undo();
	expectRenameRefused(doc, bone, "Spine", "'Bip01 Spine_ref_scale' does not start with 'Spine'");
	// saved with the reference followed, then undone and saved: the file from before
	ASSERT_TRUE(doc->renameSceneNode(scale, "Bip01 Spine_scaled", &error)) << error.toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	const std::map<std::string, CNodePropValues> read = libraryRead(copy);
	ASSERT_TRUE(read.count("Bip01 Spine") && read.count("Bip01 Spine_scaled"));
	EXPECT_EQ("_scaled", read.at("Bip01 Spine").value(BoneScaleNameExt).asString());
	doc->undoStack()->undo();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_TRUE(savedByATool(copy, original)) << "the name put back and saved does not give the original file";
	session.close(doc);
}

namespace {

/// The positions of the second level of a multi-LOD shape (the level of its first LOD node)
bool secondLevelPositions(NL3D::IShape *shape, std::vector<NLMISC::CVector> &positions)
{
	NL3D::CMeshMultiLod *multiLod = dynamic_cast<NL3D::CMeshMultiLod *>(shape);
	bool coarse = false;
	const NL3D::IMeshGeom *level = multiLod && multiLod->getNumSlotMesh() > 1 ? multiLod->getSlotMesh(1, coarse) : nullptr;
	const NL3D::CVertexBuffer *vb = nullptr;
	if (const NL3D::CMeshGeom *geom = dynamic_cast<const NL3D::CMeshGeom *>(level))
		vb = &geom->getVertexBuffer();
	else if (const NL3D::CMeshMRMGeom *mrm = dynamic_cast<const NL3D::CMeshMRMGeom *>(level))
		vb = &mrm->getVertexBuffer();
	if (!vb)
		return false;
	NL3D::CVertexBufferRead vba;
	vb->lock(vba);
	for (uint32 i = 0; i < vb->getNumVertices(); ++i)
		positions.push_back(*vba.getVertexCoordPointer(i));
	return !positions.empty();
}

/// The largest distance from a position of one set to the nearest of the other, both ways
float setDistance(const std::vector<NLMISC::CVector> &a, const std::vector<NLMISC::CVector> &b)
{
	float worst = 0.f;
	for (int pass = 0; pass < 2; ++pass)
	{
		const std::vector<NLMISC::CVector> &from = pass ? b : a;
		const std::vector<NLMISC::CVector> &to = pass ? a : b;
		for (const NLMISC::CVector &p : from)
		{
			float best = std::numeric_limits<float>::max();
			for (const NLMISC::CVector &q : to)
				best = std::min(best, (p - q).norm());
			worst = std::max(worst, best);
		}
	}
	return worst;
}

PIPELINE::MAX::BUILTIN::INode *loadedNode(const PMAXLOAD::SLoadedMax &lm, const std::string &name)
{
	PIPELINE::MAX::CSceneClassContainer *container = lm.Scene->container();
	for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(it->second);
		if (node && SCENELIB::nodeName(*node) == name)
			return node;
	}
	return nullptr;
}

} // namespace

// The level of a LOD node of a skinned node with the list: the view, which builds a skinned mesh rigid, builds the level
// with the basis the export builds it with (whether the node with the list is skinned is asked of its modifiers), so it
// shows the level where the export puts it. The file is a copy of a skinned glove whose LOD list names a mesh of the
// file without a skin; the basis of a skinned node with the list and that of a node without a skin place that level
// apart.
TEST_F(CUTMtledDocNodeProps, TheLevelOfALodNodeOfASkinnedNodeIsWhereTheExportPutsIt)
{
	const char *const lister = "ZO_HOF_armor01_hand_FP";
	const char *const lod = "ZO_HOF_armor01_armpad";
	const std::string copy = m_Scratch.dir() + "files/skinned_lod.max";
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
	std::map<std::string, std::vector<std::string>> lists;
	lists[lister] = std::vector<std::string>(1, lod);
	ASSERT_TRUE(writeLodLists(m_Graphics + PROPS_SKINNED, copy, lists));

	// the level as the view builds it
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const TSceneNodeId listerId = nodeNamed(doc, lister);
	ASSERT_NE(NoSceneNode, listerId);
	std::vector<NLMISC::CVector> shown;
	for (int shape : doc->sceneNode(listerId)->Shapes)
		if (shape >= 0 && shape < (int)doc->shapes().size() && secondLevelPositions(doc->shapes()[shape].Shape, shown))
			break;
	ASSERT_FALSE(shown.empty()) << "the view has no level of the LOD node in a shape of the node with the list";
	session.close(doc);

	// the level as the export builds it, and the two bases apart for this LOD node
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(copy, lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	std::vector<NLMISC::CVector> exported;
	for (const MAXSHAPE::SBuiltShape &shape : shapes.Shapes)
		if (shape.NodeName == lister)
			secondLevelPositions(shape.Shape, exported);
	PIPELINE::MAX::BUILTIN::INode *listerNode = loadedNode(lm, lister);
	PIPELINE::MAX::BUILTIN::INode *lodNode = loadedNode(lm, lod);
	ASSERT_TRUE(listerNode && lodNode);
	SCENELIB::SNodeTMCache cache;
	cache.SceneRoot = nullptr;
	const MAXSCENE::SPluginMatrix skinned = MESHBUILD::lodNodeBasis(*lodNode, *listerNode, cache, true);
	const MAXSCENE::SPluginMatrix unskinned = MESHBUILD::lodNodeBasis(*lodNode, *listerNode, cache, false);
	PMAXLOAD::freeLoadedMax(lm);
	ASSERT_FALSE(exported.empty()) << "the export has no level of the LOD node in the shape of the node with the list";
	EXPECT_GT((skinned.getPos() - unskinned.getPos()).norm(), 0.1f) << "the two bases do not place the level apart in this file";

	EXPECT_LT(setDistance(shown, exported), 1e-4f) << "the view shows the level of the LOD node elsewhere than the export puts it";
}

// The skeleton follows a rename of its root, the node named Bip01: renamed away, the file has no skeleton, so no Bones marker, the parts
// of the biped are parts of a skeleton by their name alone, and the message of the load about a file without a node named Bip01 is
// said, the markers and the messages told; renamed back, and through undo and redo, each as it is then
TEST_F(CUTMtledDocNodeProps, TheSkeletonFollowsARenameOfItsRoot)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_SKELETON, copy);
	ASSERT_TRUE(doc);
	const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	const TSceneNodeId root = nodeNamed(doc, "Bip01");
	const TSceneNodeId pelvis = nodeNamed(doc, "Bip01 Pelvis");
	ASSERT_NE(NoSceneNode, root);
	ASSERT_NE(NoSceneNode, pelvis);
	const auto bones = [&]() {
		uint n = 0;
		for (const SSceneHelper &h : backend->sceneHelpers())
			n += (h.Kind == SceneHelperBone || h.Kind == SceneHelperBoneRoot) ? 1 : 0;
		return n;
	};
	const auto noRootMessages = [&]() {
		uint n = 0;
		for (const SProblem &message : doc->messages())
			n += message.Text.contains("but the file has no node named Bip01") ? 1 : 0;
		return n;
	};
	int helpersTold = 0, messagesTold = 0;
	QObject::connect(doc, &CDocument::sceneHelpersChanged, [&helpersTold]() { ++helpersTold; });
	QObject::connect(doc, &CDocument::messagesChanged, [&messagesTold]() { ++messagesTold; });
	const uint loaded = bones();
	ASSERT_GT(loaded, 10u);
	const auto expectSkeleton = [&](bool rooted) {
		const QString pelvisExport = doc->sceneNode(pelvis)->ExportText;
		if (rooted)
		{
			EXPECT_EQ(loaded, bones());
			EXPECT_NE(0u, doc->sceneNode(root)->Helpers & SceneHelperBoneRoot);
			EXPECT_NE(0u, doc->sceneNode(pelvis)->Helpers & SceneHelperBone);
			EXPECT_TRUE(pelvisExport.contains("a part of a skeleton") && !pelvisExport.contains("by its name")) << pelvisExport.toStdString();
			EXPECT_EQ(0u, noRootMessages());
		}
		else
		{
			EXPECT_EQ(0u, bones()) << "the bones of the skeleton the export no longer writes are drawn";
			EXPECT_EQ(0u, doc->sceneNode(root)->Helpers & (SceneHelperBoneRoot | SceneHelperBone));
			EXPECT_EQ(0u, doc->sceneNode(pelvis)->Helpers & (SceneHelperBoneRoot | SceneHelperBone));
			EXPECT_TRUE(pelvisExport.contains("a part of a skeleton by its name, but the file has no node named Bip01")) << pelvisExport.toStdString();
			EXPECT_EQ(1u, noRootMessages()) << "the message of a file without a node named Bip01";
		}
	};
	expectSkeleton(true);
	QString error;
	ASSERT_TRUE(doc->renameSceneNode(root, "Bip01_", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("the root renamed away");
		expectSkeleton(false);
		EXPECT_GT(helpersTold, 0);
		EXPECT_EQ(1, messagesTold);
	}
	ASSERT_TRUE(doc->renameSceneNode(root, "Bip01", &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	{
		SCOPED_TRACE("renamed back");
		expectSkeleton(true);
		EXPECT_EQ(2, messagesTold);
	}
	const bool steps[] = { false, true, false, true };
	for (int i = 0; i < 4; ++i)
	{
		SCOPED_TRACE(i < 2 ? "undone" : "redone");
		if (i < 2)
			doc->undoStack()->undo();
		else
			doc->undoStack()->redo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		expectSkeleton(steps[i]);
	}
	session.close(doc);
	NLMISC::CFile::deleteFile(copy);
}

// The markers of the scene are read again with the rebuild of an edit that can change them alone: a LOD list, a radial pivot, the rows
// of the bone scale, the rows that make a node an instance of an instance group with another shape, a rename, and an edit that makes a
// node give a multi-LOD shape or none (MRM numbers no shape is built with); an edit of another row (a LOD distance, Don't add to
// scene) does not read them. Each undo as its edit
TEST_F(CUTMtledDocNodeProps, TheMarkersAreReadAgainForTheEditsThatCanChangeThem)
{
	CSession session;
	ASSERT_TRUE(init(session));
	std::string copy;
	CDocument *doc = openCopy(session, PROPS_TREE, copy);
	ASSERT_TRUE(doc);
	const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	const TSceneNodeId tree = nodeNamed(doc, "FY_S2_palmtree_A");
	const TSceneNodeId pivot = nodeNamed(doc, "Dummy01");
	ASSERT_NE(NoSceneNode, tree);
	ASSERT_NE(NoSceneNode, pivot);
	TSceneNodeId mesh = NoSceneNode;
	TNodeProp radial = RadialNormal28;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		for (int r = RadialNormal28; r <= RadialNormal31; ++r)
		{
			if (NLMISC::toLowerAscii(doc->nodeProps(id)->value((TNodeProp)r).asString()) != "dummy01")
				continue;
			mesh = id;
			radial = (TNodeProp)r;
		}
	}
	ASSERT_NE(NoSceneNode, mesh) << "no mesh names the helper as its pivot";
	// (the node with the list is the one node of the file that gives a shape)
	const TSceneNodeId other = tree;
	const auto expectReads = [&](const char *what, TSceneNodeId node, TNodeProp prop, const CPropValue &value, bool reads) {
		SCOPED_TRACE(what);
		QString error;
		const uint before = backend->sceneHelperReads();
		ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, node), prop, value, 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(before + (reads ? 1u : 0u), backend->sceneHelperReads());
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(before + (reads ? 2u : 0u), backend->sceneHelperReads()) << "the undo";
	};
	// rows that change no marker
	expectReads("the LOD distance of the node with the list", tree, LodDistMax, CPropValue::fromFloat(123.0f), false);
	expectReads("Don't add to scene", other, DontAddToScene, CPropValue::fromBool(!doc->nodeProps(other)->value(DontAddToScene).asBool()), false);
	// rows that can
	expectReads("a LOD list", tree, LodNames, CPropValue::fromStringList(std::vector<std::string>(1, "no_such_lod")), true);
	expectReads("a radial pivot", mesh, radial, CPropValue::fromString("pivot_elsewhere"), true);
	expectReads("the accelerator", other, AccelType, CPropValue::fromInt(1), true);
	expectReads("the instance shape", other, InstanceShape, CPropValue::fromString("r25_other_shape"), true);
	expectReads("the instance group", other, InstanceGroup, CPropValue::fromString("r25_group"), true);
	// a node that gives no shape any more: the MRM of its shape with a finest distance below 0, which no MRM is built with
	{
		SCOPED_TRACE("MRM numbers no shape is built with");
		QString error;
		const std::vector<TSceneNodeId> only(1, tree);
		ASSERT_TRUE(doc->setNodeProp(only, MrmActive, CPropValue::fromBool(true), 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		const uint before = backend->sceneHelperReads();
		ASSERT_TRUE(doc->setNodeProp(only, MrmDistFinest, CPropValue::fromFloat(-1.0f), 0, &error)) << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(before + 1u, backend->sceneHelperReads());
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(before + 2u, backend->sceneHelperReads()) << "the undo";
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	}
	// a rename
	{
		SCOPED_TRACE("a rename");
		QString error;
		const uint before = backend->sceneHelperReads();
		ASSERT_TRUE(doc->renameSceneNode(pivot, "pivot_elsewhere", &error)) << error.toStdString();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(before + 1u, backend->sceneHelperReads());
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(before + 2u, backend->sceneHelperReads());
	}
	session.close(doc);
	NLMISC::CFile::deleteFile(copy);

	// the rows of the bone scale
	CDocument *skeleton = openCopy(session, PROPS_SKELETON, copy);
	ASSERT_TRUE(skeleton);
	doc = skeleton;
	backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	const TSceneNodeId bone = nodeNamed(doc, "Bip01 Spine");
	ASSERT_NE(NoSceneNode, bone);
	ASSERT_TRUE(doc->nodeProps(bone)->value(BoneScale).asBool());
	expectReads("the bone scale switch", bone, BoneScale, CPropValue::fromBool(false), true);
	expectReads("the bone scale reference", bone, BoneScaleNameExt, CPropValue::fromString("_no_such_scale"), true);
	expectReads("the LOD distance of a bone", bone, BoneLodDistance, CPropValue::fromFloat(42.0f), false);
	session.close(doc);
	NLMISC::CFile::deleteFile(copy);
}

#endif // NL_MTLED_WITH_MAX

/* end of file */
