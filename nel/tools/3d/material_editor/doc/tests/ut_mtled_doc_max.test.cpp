/**
 * \file ut_mtled_doc_max.test.cpp
 * \brief .max files: the material tree against the scene, the parameters against the exporter's
 * extraction, every material built from the document byte-equal to the one in the built shape, an
 * edited parameter in the built material and in rebuilt shapes, and an undone edit giving the shapes
 * of the load again. The in-repository sample always runs; the corpus files need NEL_GRAPHICS_DIR.
 * \author Jan Boon (Kaetemi)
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

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/particle_system.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/water_shape.h>
#include <nel/pipeline/asset_paths.h>

#include "doc/document.h"
#include "doc/particle_system.h"
#include "doc/path_text.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include "doc_test_util.h"

#ifdef NL_MTLED_WITH_MAX

#include "doc/backend_max.h"
#include "doc/export_tools.h"
#include "doc/scene_export.h"

#include "../../../pipeline_max/max_document.h"
#include "../../../pipeline_max/scene.h"
#include "../../../pipeline_max/scene_class.h"
#include "../../../pipeline_max/builtin/control_transform.h"
#include "../../../pipeline_max/builtin/derived_object.h"
#include "../../../pipeline_max/builtin/nel_objects.h"
#include "../../../pipeline_max/builtin/node_impl.h"
#include "../../../pipeline_max/builtin/param_block_2.h"
#include "../../../pipeline_max/test_scene/unordered_keys.h"
#include "../../../pipeline_max_export_common/appdata_util.h"
#include "../../../pipeline_max_export_common/biped_rig.h"
#include "../../../pipeline_max_export_common/export_ids.h"
#include "../../../pipeline_max_export_common/max_scene.h"
#include "../../../pipeline_max_export_common/node_props.h"
#include "../../../pipeline_max_export_common/xref_resolve.h"
#include "../../../pipeline_max_export_shape/material_build.h"
#include "../../../pipeline_max_export_shape/material_scene.h"
#include "../../../pipeline_max_export_shape/max_shape_build.h"
#include "../../../pipeline_max_export_shape/scene_lib.h"

using namespace NLMTL;
using namespace NLMTLDOC;
using namespace MTLEDTEST;

namespace {

const std::string s_Street = std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";

/// The nodes of a .max document against the scene, the materials built from it against the shapes
void checkMaxDocument(CDocument *doc, uint &nelNodes, uint &places)
{
	CMaxBackend *backend = dynamic_cast<CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = doc->node(ids[i]);
		PIPELINE::MAX::CSceneClass *mtl = backend->sceneMaterial(ids[i]);
		ASSERT_TRUE(mtl) << ids[i];
		EXPECT_EQ(fromUtf8(MATBUILD::materialName(mtl)), n->name());
		if (n->kind() == NodeNel)
		{
			++nelNodes;
			NLMTL::CMaterialParams extracted;
			std::vector<std::string> messages;
			ASSERT_TRUE(MATBUILD::extractNelMaterial(mtl, extracted, messages));
			EXPECT_TRUE(extracted == n->params()) << "material '" << toUtf8(n->name()) << "': the parameters are not the exporter's";
		}
		else if (n->kind() == NodeMultiSub)
		{
			EXPECT_TRUE(MATSCENE::isMultiMaterial(mtl));
			std::vector<PIPELINE::MAX::CSceneClass *> subs;
			std::vector<sint> slotIndices;
			MATSCENE::compactSubMaterials(mtl, subs, &slotIndices);
			ASSERT_EQ(subs.size(), n->subSlots().size());
			for (size_t k = 0; k < subs.size(); ++k)
			{
				EXPECT_EQ(subs[k], backend->sceneMaterial(n->subSlots()[k].Child));
				EXPECT_EQ(slotIndices[k], n->subSlots()[k].Slot);
			}
		}
	}
	// Built from the document, nothing edited: the material of the built shape
	for (size_t s = 0; s < doc->shapes().size(); ++s)
	{
		const SDocShape &shape = doc->shapes()[s];
		SCOPED_TRACE(toUtf8(shape.Name));
		if (!shape.Shape)
			continue;
		NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(shape.Shape.getPtr());
		NL3D::CSegRemanenceShape *remanence = dynamic_cast<NL3D::CSegRemanenceShape *>(shape.Shape.getPtr());
		for (size_t m = 0; m < shape.Materials.size(); ++m)
		{
			if (shape.Materials[m] == NoNode)
				continue;
			NL3D::CMaterial built;
			QString error;
			ASSERT_TRUE(doc->buildMaterial(shape.Materials[m], TexturesAsExported, built, &error)) << error.toStdString();
			const NL3D::CMaterial *inShape = mesh ? &mesh->getMaterial((uint)m) : (remanence ? &remanence->getMaterial() : nullptr);
			ASSERT_TRUE(inShape);
			EXPECT_TRUE(materialBytes(built) == materialBytes(*inShape)) << "material " << m << " differs from the shape's";
			++places;
		}
	}
}

class CUTMtledDocMaxCorpus : public testing::Test
{
protected:
	void SetUp() override
	{
		m_Graphics = graphicsDir();
		if (m_Graphics.empty())
			GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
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

	CDocument *open(CSession &session, const char *rel)
	{
		CDocument *doc = session.open(QString::fromStdString(m_Graphics + rel), OpenBlocking);
		EXPECT_TRUE(doc && doc->isLoaded()) << rel << ": " << (doc ? doc->lastMessage().toStdString() : std::string());
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	std::string m_Graphics;
	std::string m_Root;
};

/// A file of a project's graphics folder as the texts give it: from that folder, "sfx\\aaa\\inner.ps"
QString shownInGraphics(const QString &file)
{
	const QString folder("/graphics/");
	const int at = file.lastIndexOf(folder, -1, Qt::CaseInsensitive);
	EXPECT_GT(at, 0) << toUtf8(file);
	return QDir::toNativeSeparators(file.mid(at + folder.size()));
}

// Representative files of the public graphics repository (the list of ut_max_shape_build.test.cpp)
#define CORPUS_STATIC_MESH "landscape/water/datasreusable/chute/chutea.max"
#define CORPUS_MULTI_SUB "stuff/fyros/decors/constructions/ambassadekalab/fy_cn_ambassykalab_a_nocluster.max"
#define CORPUS_SKINNED "stuff/fyros/agents/actors/male/fy_hom_armor01.max"
#define CORPUS_MULTI_LOD "stuff/fyros/decors/vegetations/fy_s1_baobab_a.max"
#define CORPUS_WATER "landscape/water/meshes/desert/waterfyrosoasis.max"
#define CORPUS_WATERFALL "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max"
#define CORPUS_XREF "stuff/fyros/decors/constructions/fy_cn_hall_conseil/fy_hall_conseil.max"
// a building with collision meshes, portals and clusters
#define CORPUS_COLLISION "stuff/fyros/decors/constructions/fy_cn_smokehouse.max"

} // namespace

// Every warning of the mesh evaluation has words of its own: no name of a warning and no id of a class is shown for one
TEST(CUTMtledDocMax, TheWarningsOfTheEvaluationAreSaidInWords)
{
	const auto className = [](const std::string &id) { return id == "(0x00000010, 0x00000000)" ? QString("Box") : QString("Other"); };
	const struct
	{
		const char *Warning;
		const char *Words;
	} cases[] = {
		{ "primitive:(0x00000010, 0x00000000)", "a setting of its Box object" },
		{ "object:(0x00000010, 0x00000000)", "its Box object" },
		{ "modifier:(0x00000001, 0x00000000)", "its Other modifier" },
		{ "shape-class:(0x00000001, 0x00000000)", "its Other spline" },
		{ "modifier:skin", "a setting of its Skin modifier" },
		{ "selection:editpoly", "the selection of its Edit Poly modifier" },
		{ "polymap:0", "the vertex colors of its map channel 0 (not readable)" },
		// the reason of the node says it
		{ "xref-source", "" },
		{ "time:the node 'a' at frame 3", "" },
		// one the editor does not know yet
		{ "new-kind:raw-word", "a part of its object" },
	};
	for (const auto &c : cases)
		EXPECT_EQ(c.Words, toUtf8(evalWarningText(c.Warning, className))) << c.Warning;
}

TEST(CUTMtledDocMax, StreetSample)
{
	CScratchProject project("doc_max_street");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(s_Street), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	EXPECT_EQ(DocumentMax, doc->kind());
	EXPECT_FALSE(doc->shapes().empty());
	uint nel = 0, places = 0;
	checkMaxDocument(doc, nel, places);
	// The sample was saved by a version the library does not know (Scene version 0x2004): it loads, with a warning
	// that says so
	uint versionWarnings = 0;
	for (const SProblem &message : doc->messages())
		if (message.Severity == SeverityWarning && message.Text.contains("does not support (Scene version 0x2004)"))
			++versionWarnings;
	EXPECT_EQ(1u, versionWarnings);
	// The sample's nodes have no material: each shape has the default material, which no node is
	for (size_t s = 0; s < doc->shapes().size(); ++s)
	{
		EXPECT_TRUE(doc->shapes()[s].Shape);
		for (size_t m = 0; m < doc->shapes()[s].Materials.size(); ++m)
			EXPECT_EQ(NoNode, doc->shapes()[s].Materials[m]);
	}
	// The file can be saved; without an edit there is nothing to write
	EXPECT_TRUE(doc->capabilities().CanSave);
	QString error;
	EXPECT_EQ(SaveNothingToDo, doc->save(SaveOverwrite, &error));
	// It holds its materials itself: no choice of where the NeL data goes, with the reason
	EXPECT_FALSE(doc->capabilities().CanChooseStorage);
	EXPECT_FALSE(doc->metadataStorage().Applies);
	EXPECT_FALSE(doc->setMetadataStorage(true, &error));
	EXPECT_EQ(doc->capabilities().ChooseStorageUnavailable, error);
	EXPECT_TRUE(error.contains("holds its NeL materials itself")) << error.toStdString();
	EXPECT_FALSE(doc->isDirty());
	// A revert loads it again
	ASSERT_TRUE(doc->revert(&error)) << error.toStdString();
	EXPECT_TRUE(doc->isLoaded());
}

TEST_F(CUTMtledDocMaxCorpus, RepresentativeFiles)
{
	const char *files[] = { CORPUS_STATIC_MESH, CORPUS_MULTI_SUB, CORPUS_SKINNED, CORPUS_MULTI_LOD, CORPUS_WATER, CORPUS_WATERFALL, CORPUS_XREF };
	CSession session;
	ASSERT_TRUE(init(session));
	uint nelTotal = 0;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		CDocument *doc = open(session, files[f]);
		if (!doc)
			continue;
		EXPECT_FALSE(doc->topLevel().empty());
		uint nel = 0, places = 0;
		checkMaxDocument(doc, nel, places);
		nelTotal += nel;
		std::map<std::string, uint> kinds;
		const std::vector<TNodeId> all = doc->nodeIds();
		for (size_t i = 0; i < all.size(); ++i)
			++kinds[nodeKindName(doc->node(all[i])->kind())];
		std::cout << files[f] << ':';
		for (std::map<std::string, uint>::const_iterator it = kinds.begin(); it != kinds.end(); ++it)
			std::cout << ' ' << it->second << ' ' << it->first;
		std::cout << ", " << doc->shapes().size() << " shapes, " << places << " material places" << std::endl;
		const std::string file = files[f];
		if (file == CORPUS_WATER)
		{
			bool water = false;
			for (size_t s = 0; s < doc->shapes().size(); ++s)
				water = water || doc->shapes()[s].ClassName == "water";
			EXPECT_TRUE(water);
		}
		else
		{
			EXPECT_GT(places, 0u);
		}
		if (file == CORPUS_MULTI_SUB)
		{
			bool multi = false;
			for (size_t i = 0; i < doc->topLevel().size(); ++i)
			{
				const CMaterialNode *n = doc->node(doc->topLevel()[i]);
				if (n->kind() == NodeMultiSub && n->subSlots().size() > 1)
				{
					multi = true;
					EXPECT_EQ(n->id(), doc->parents(n->subSlots()[0].Child)[0]);
				}
			}
			EXPECT_TRUE(multi);
		}
		if (file == CORPUS_SKINNED)
		{
			for (size_t s = 0; s < doc->shapes().size(); ++s)
				EXPECT_FALSE(doc->shapes()[s].Skinned) << "skinned meshes are built rigid";
		}
		if (file == CORPUS_WATERFALL)
		{
			// The texture matrix animation is in the parameters
			bool animated = false;
			const std::vector<TNodeId> ids = doc->nodeIds();
			for (size_t i = 0; i < ids.size(); ++i)
			{
				const CMaterialParams &p = doc->node(ids[i])->params();
				for (uint s = 0; s < NumTextureSlots; ++s)
					for (uint c = 0; c < NumTexMatCoords; ++c)
						animated = animated || (doc->node(ids[i])->kind() == NodeNel && !p.Slots[s].Tracks[c].Keys.empty());
			}
			EXPECT_TRUE(animated);
		}
		session.close(doc);
	}
	EXPECT_GT(nelTotal, 0u);
}

TEST_F(CUTMtledDocMaxCorpus, EditsReachTheMaterialAndTheRebuiltShapes)
{
	const char *files[] = { CORPUS_STATIC_MESH, CORPUS_WATERFALL, CORPUS_MULTI_LOD, CORPUS_XREF };
	CSession session;
	ASSERT_TRUE(init(session));
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		CDocument *doc = open(session, files[f]);
		if (!doc)
			continue;
		// A NeL material with a place in a shape
		TNodeId id = NoNode;
		SMaterialPlace place;
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size() && id == NoNode; ++i)
		{
			if (!doc->canEdit(ids[i]) || doc->places(ids[i]).empty())
				continue;
			if (!doc->canEditParam(ids[i], CParamKey(P_bUnlighted)) || !doc->canEditParam(ids[i], CParamKey(P_bTwoSided)))
				continue;
			id = ids[i];
			place = doc->places(ids[i])[0];
		}
		ASSERT_NE(NoNode, id);
		std::vector<std::string> before;
		for (size_t s = 0; s < doc->shapes().size(); ++s)
			before.push_back(doc->shapes()[s].Shape ? shapeBytes(doc->shapes()[s].Shape) : std::string());

		// A material-only edit: in the built material, the shapes stay
		const bool twoSided = doc->node(id)->params().bTwoSided;
		ASSERT_TRUE(doc->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!twoSided)));
		EXPECT_FALSE(doc->rebuildPending());
		NL3D::CMaterial built;
		ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, built));
		EXPECT_EQ(!twoSided, built.getDoubleSided());

		// An edit the shapes depend on: rebuilt from the edited parameters
		const bool unlighted = doc->node(id)->params().bUnlighted;
		ASSERT_TRUE(doc->setParam(id, CParamKey(P_bUnlighted), CParamValue::fromBool(!unlighted)));
		EXPECT_TRUE(doc->rebuildPending());
		QString error;
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		const SDocShape &shape = doc->shapes()[place.Shape];
		ASSERT_TRUE(shape.Shape);
		EXPECT_EQ(1u, shape.Revision);
		NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(shape.Shape.getPtr());
		ASSERT_TRUE(mesh);
		ASSERT_TRUE(doc->buildMaterial(id, TexturesAsExported, built));
		EXPECT_EQ(unlighted, built.isLighted());
		EXPECT_TRUE(materialBytes(built) == materialBytes(mesh->getMaterial(place.Material))) << "the rebuilt shape has another material";
		EXPECT_EQ(!twoSided, mesh->getMaterial(place.Material).getDoubleSided());
		// The places of the material are still where they were
		EXPECT_EQ(place, doc->places(id)[0]);

		// Undone: the shapes of the load again
		doc->undoStack()->undo();
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		for (size_t s = 0; s < doc->shapes().size(); ++s)
			if (doc->shapes()[s].Shape)
				EXPECT_TRUE(shapeBytes(doc->shapes()[s].Shape) == before[s]) << "shape " << s << " differs from the load after the undo";
		EXPECT_TRUE(doc->changesSinceLoad().empty());
		session.close(doc);
	}
}

TEST_F(CUTMtledDocMaxCorpus, VertexColorsAndAllGeometryNodes)
{
	CSession session;
	ASSERT_TRUE(init(session));
	// The exporter's selection, then with the geometry it writes no shape of
	CDocument *exported = open(session, CORPUS_COLLISION);
	ASSERT_TRUE(exported);
	const size_t exportedShapes = exported->shapes().size();
	session.close(exported);
	SDocumentOptions options;
	options.AllGeometryNodes = true;
	session.setOptions(options);
	CDocument *all = open(session, CORPUS_COLLISION);
	ASSERT_TRUE(all);
	EXPECT_GT(all->shapes().size(), exportedShapes);
	session.close(all);
	session.setOptions(SDocumentOptions());

	// A diffuse change of a material whose shape has vertex colours rebuilds the shape
	const char *files[] = { CORPUS_MULTI_SUB, CORPUS_STATIC_MESH, CORPUS_XREF, CORPUS_WATERFALL };
	bool found = false;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]) && !found; ++f)
	{
		CDocument *doc = open(session, files[f]);
		if (!doc)
			continue;
		for (size_t s = 0; s < doc->shapes().size() && !found; ++s)
		{
			const SDocShape &shape = doc->shapes()[s];
			for (size_t m = 0; m < shape.Materials.size() && !found; ++m)
			{
				// (a Standard material is built by the exporter's path from the scene: every edit of it builds its shapes)
				const TNodeId id = shape.Materials[m];
				if (id == NoNode || doc->node(id)->kind() != NodeNel || !doc->canEditParam(id, CParamKey(P_cDiffuse)))
					continue;
				std::vector<SMaterialChange> changes;
				QMetaObject::Connection c = QObject::connect(doc, &CDocument::materialChanged, [&changes](const SMaterialChange &change) { changes.push_back(change); });
				ASSERT_TRUE(doc->setParam(id, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(1.f, 0.f, 0.f))));
				QObject::disconnect(c);
				ASSERT_EQ(1u, changes.size());
				const bool coloured = !doc->shapesUsing(id).empty() && doc->shapes()[doc->shapesUsing(id)[0]].VertexColors;
				if (shape.VertexColors || coloured)
				{
					EXPECT_TRUE((changes[0].Rebuild & RebuildShape) != 0) << files[f];
					found = true;
				}
				else
				{
					EXPECT_EQ((uint32)RebuildMaterial, changes[0].Rebuild);
				}
				doc->undoStack()->undo();
			}
		}
		session.close(doc);
	}
	if (!found)
		std::cout << "note: no shape with vertex colours among the files, the vertex colour rule is not exercised here" << std::endl;
}

// How many collision meshes of a graphics folder the files themselves hide: a node the export writes no shape of that the
// file hides starts hidden in the view (SPreviewNode::StartsHidden), so a checked category of the view filter can show
// fewer nodes than its entry counts. The library alone finds the files with a node flagged Collision or Collision
// exterior (the whole folder is read); each of those is then loaded as the window loads it, every geometry node built,
// and the nodes are counted from the document as the Show menu counts them: by the role of their shapes, hidden by the
// node of the shape. MTLED_SCAN_OUT: a file that gets a line per collision node, tab separated: the file, the node, the
// category, 1 when the file hides it. MTLED_SCAN_FILES: the most files to read (all by default). Beside it, what the
// library finds on the way of nodes the view has something to say about: PACS primitives under a modifier, and lights
// checked for realtime and not for lightmaps.
TEST_F(CUTMtledDocMaxCorpus, DISABLED_CorpusHiddenCollisionScan)
{
	using PIPELINE::MAX::BUILTIN::CNodeImpl;
	std::vector<std::string> all;
	{
		std::vector<std::string> found;
		NLMISC::CPath::getPathContent(m_Graphics, true, false, true, found);
		for (size_t i = 0; i < found.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(found[i])) == "max")
				all.push_back(found[i].substr(m_Graphics.size()));
		std::sort(all.begin(), all.end());
	}
	const uint most = qEnvironmentVariableIsSet("MTLED_SCAN_FILES") ? (uint)qEnvironmentVariableIntValue("MTLED_SCAN_FILES") : (uint)all.size();
	std::ofstream scanOut;
	if (!qEnvironmentVariableIsEmpty("MTLED_SCAN_OUT"))
		scanOut.open(qEnvironmentVariable("MTLED_SCAN_OUT").toStdString().c_str(), std::ios::out | std::ios::trunc);

	// the library alone: the files with a flagged node, and how many nodes are flagged in them
	uint files = 0, filesNotRead = 0, flaggedNodes = 0, flaggedHidden = 0, pacsUnderModifier = 0, realtimeOnlyLights = 0, printed = 0;
	std::vector<std::string> flaggedFiles;
	for (size_t f = 0; f < all.size() && files < most; ++f)
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		if (!file.load(m_Graphics + all[f], err) || !file.scene())
		{
			++filesNotRead;
			continue;
		}
		++files;
		MAXSHAPE::SSceneNodes nodes;
		MAXSHAPE::collectSceneNodes(file.scene()->container(), nodes);
		uint here = 0;
		for (size_t n = 0; n < nodes.AllNodes.size(); ++n)
		{
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(nodes.AllNodes[n]);
			if (!node)
				continue;
			if (NODEPROPS::nodePropBool(node, NLSCENEPROPS::Collision) || NODEPROPS::nodePropBool(node, NLSCENEPROPS::CollisionExterior))
			{
				++here;
				flaggedHidden += node->isHidden() ? 1 : 0;
			}
			// (beside the count) a PACS primitive under a modifier: the object the node shows through its modifiers is one,
			// its own object is not
			PIPELINE::MAX::CSceneClass *shown = SCENELIB::objectRefOf(*node);
			std::set<PIPELINE::MAX::CSceneClass *> seen;
			while (shown && seen.insert(shown).second)
			{
				PIPELINE::MAX::BUILTIN::CDerivedObject *derived = dynamic_cast<PIPELINE::MAX::BUILTIN::CDerivedObject *>(shown);
				if (!derived)
					break;
				shown = derived->baseObject();
			}
			PIPELINE::MAX::CSceneClass *own = dynamic_cast<PIPELINE::MAX::CSceneClass *>(node->getReference(1));
			const auto isPacs = [](PIPELINE::MAX::CSceneClass *object) {
				return object
				    && (object->classDesc()->classId() == PMAX_EXPORT_IDS::CLASSID_PACS_BOX || object->classDesc()->classId() == PMAX_EXPORT_IDS::CLASSID_PACS_CYL);
			};
			if (isPacs(shown) && !isPacs(own))
			{
				++pacsUnderModifier;
				std::cout << "COLLISION SCAN a PACS primitive under a modifier: " << all[f] << " '" << SCENELIB::nodeName(*node) << "'" << std::endl;
			}
			// (beside the count) a light the instance group export reads and the lightmap export does not
			if (shown && shown->classDesc()->superClassId() == 0x30 && NODEPROPS::nodePropBool(node, NLSCENEPROPS::RealtimeLight)
			    && !NODEPROPS::nodePropBool(node, NLSCENEPROPS::LightmapLight))
			{
				++realtimeOnlyLights;
				if (printed++ < 20)
					std::cout << "COLLISION SCAN a light checked for realtime and not for lightmaps: " << all[f] << " '" << SCENELIB::nodeName(*node) << "'"
					          << std::endl;
			}
		}
		if (here)
		{
			flaggedNodes += here;
			flaggedFiles.push_back(all[f]);
		}
	}

	// each of those as the window loads it: the nodes by the roles of their shapes, hidden by the node of the shape
	CSession session;
	ASSERT_TRUE(init(session));
	SDocumentOptions options;
	options.AllGeometryNodes = true;
	session.setOptions(options);
	// [0] collision interiors, [1] collision exteriors
	uint nodeCount[2] = {}, hiddenCount[2] = {}, filesWith[2] = {}, filesAllHidden[2] = {}, filesSomeHidden[2] = {}, notLoaded = 0;
	for (size_t f = 0; f < flaggedFiles.size(); ++f)
	{
		CDocument *doc = session.open(QString::fromStdString(m_Graphics + flaggedFiles[f]), OpenBlocking);
		if (!doc || !doc->isLoaded())
		{
			++notLoaded;
			std::cout << "COLLISION SCAN not loaded: " << flaggedFiles[f] << ": " << (doc ? doc->lastMessage().toStdString() : std::string()) << std::endl;
			if (doc)
				session.close(doc);
			continue;
		}
		uint here[2] = {}, hiddenHere[2] = {};
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			const SSceneNode *node = doc->sceneNode(id);
			bool of[2] = { false, false }, hidden[2] = { false, false };
			for (int shape : node->Shapes)
			{
				if (shape < 0 || shape >= (int)doc->shapes().size() || !doc->shapes()[shape].Shape)
					continue;
				const TShapeRole role = doc->shapes()[shape].Role;
				if (role != ShapeCollision && role != ShapeCollisionExterior)
					continue;
				const uint c = role == ShapeCollisionExterior ? 1 : 0;
				const SSceneNode *owner = doc->sceneNode(doc->nodeOfShape(shape));
				of[c] = true;
				hidden[c] = hidden[c] || (owner && owner->Hidden);
			}
			for (uint c = 0; c < 2; ++c)
			{
				if (!of[c])
					continue;
				++here[c];
				hiddenHere[c] += hidden[c] ? 1 : 0;
				if (scanOut.is_open())
					scanOut << flaggedFiles[f] << '\t' << node->Name.toStdString() << '\t' << (c ? "collision_exterior" : "collision_interior") << '\t'
					        << (hidden[c] ? 1 : 0) << '\n';
			}
		}
		for (uint c = 0; c < 2; ++c)
		{
			nodeCount[c] += here[c];
			hiddenCount[c] += hiddenHere[c];
			filesWith[c] += here[c] ? 1 : 0;
			filesSomeHidden[c] += hiddenHere[c] ? 1 : 0;
			filesAllHidden[c] += here[c] && hiddenHere[c] == here[c] ? 1 : 0;
		}
		session.close(doc);
	}
	std::cout << "COLLISION SCAN " << m_Graphics << ": " << files << " .max files read, " << filesNotRead << " not read; " << flaggedFiles.size()
	          << " files with a node flagged Collision or Collision exterior, " << flaggedNodes << " such nodes, " << flaggedHidden
	          << " of them hidden in the file; " << notLoaded << " of the files not loaded" << std::endl;
	for (uint c = 0; c < 2; ++c)
		std::cout << "COLLISION SCAN " << (c ? "Collision Exteriors" : "Collision Interiors") << ": " << nodeCount[c] << " nodes in " << filesWith[c]
		          << " files; " << hiddenCount[c] << " of them hidden in the file, in " << filesSomeHidden[c] << " files; in " << filesAllHidden[c]
		          << " files every node of the category is hidden (the checked category shows nothing there)" << std::endl;
	std::cout << "COLLISION SCAN flagged nodes the view builds no collision shape of: " << (flaggedNodes - std::min(flaggedNodes, nodeCount[0] + nodeCount[1]))
	          << std::endl;
	std::cout << "COLLISION SCAN beside the count: " << pacsUnderModifier << " PACS primitives under a modifier, " << realtimeOnlyLights
	          << " lights checked for realtime and not for lightmaps" << std::endl;
	EXPECT_EQ(0u, filesNotRead);
	EXPECT_EQ(0u, notLoaded);
}

// A LOD node gives the multi-LOD shape of the node that lists it its own materials, for the faces of its slot: the
// material of the coarse LOD of this plant is a material of the top level, the last material of the shape is bound
// to it, and the words of the LOD node say so
TEST_F(CUTMtledDocMaxCorpus, TheMaterialOfALodNodeIsInTheShapeOfItsParent)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max");
	ASSERT_TRUE(doc);
	TSceneNodeId lod = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Export & ExportLod)
			lod = id;
	ASSERT_NE(NoSceneNode, lod) << "the file has no LOD node";
	const SSceneNode &lodNode = *doc->sceneNode(lod);
	EXPECT_TRUE(lodNode.ExportText.contains("with its own materials")) << toUtf8(lodNode.ExportText);
	ASSERT_NE(NoNode, lodNode.Material);
	const SSceneNode *parent = doc->sceneNode(lodNode.LodOf);
	ASSERT_TRUE(parent);
	EXPECT_NE(parent->Material, lodNode.Material) << "the LOD has a material of its own in this file";
	const std::vector<TNodeId> topLevel = doc->topLevel();
	EXPECT_NE(topLevel.end(), std::find(topLevel.begin(), topLevel.end(), lodNode.Material)) << "the material of the LOD node is exported";
	// the shape of the parent: its materials are those of the parent, then that of the LOD node
	ASSERT_FALSE(parent->Shapes.empty());
	const SDocShape &shape = doc->shapes()[parent->Shapes[0]];
	ASSERT_GE(shape.Materials.size(), 2u);
	for (size_t m = 0; m < shape.Materials.size(); ++m)
		EXPECT_NE(NoNode, shape.Materials[m]) << "material " << m << " of the shape is bound to no material of the file";
	EXPECT_EQ(lodNode.Material, shape.Materials.back());
	EXPECT_NE(shape.UsedNodes.end(), std::find(shape.UsedNodes.begin(), shape.UsedNodes.end(), lodNode.Material));
	session.close(doc);
}

// What the document takes for hidden in the file is what the modelling program reported of the same nodes (the probe
// listing H_check_written of the material editor work): the collision mesh and the PACS primitive of the baobab hidden,
// its mesh and its dummy shown
// The levels of a multi-LOD shape are the nodes of its slots: the node with the LOD list, then its LOD node, which is the level a
// coarse mesh; a shape that is no multi-LOD shape has none; each level says the scene node, the distance it reaches and whether it is
// a coarse mesh
TEST_F(CUTMtledDocMaxCorpus, TheLevelsOfAMultiLodShapeAreTheNodesOfItsSlots)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max");
	ASSERT_TRUE(doc);
	int multi = -1;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
		if (!doc->shapes()[s].LodLevels.empty())
			multi = (int)s;
	ASSERT_GE(multi, 0) << "the file gives no multi-LOD shape";
	const SDocShape &shape = doc->shapes()[multi];
	ASSERT_EQ(2u, shape.LodLevels.size());
	const TSceneNodeId owner = doc->nodeOfShape(multi);
	EXPECT_EQ((quint32)owner, shape.LodLevels[0].Node) << "the first level is the node with the list";
	EXPECT_FALSE(shape.LodLevels[0].Coarse);
	const SSceneNode *level = doc->sceneNode(shape.LodLevels[1].Node);
	ASSERT_TRUE(level);
	EXPECT_EQ(owner, level->LodOf) << "the second level is the LOD node of the list";
	EXPECT_EQ(1u, level->Lod);
	EXPECT_TRUE(shape.LodLevels[1].Coarse) << "the LOD node of this plant is a coarse mesh";
	EXPECT_GT(shape.LodLevels[0].DistMax, 0.f);
	EXPECT_GT(shape.LodLevels[1].DistMax, shape.LodLevels[0].DistMax - 1e-3f);
	// the Export line of the LOD node says that its level is a coarse mesh, after the words of its LOD; that of the node with the list
	// does not
	const QString lodWords = QString("LOD 1 of '%1'").arg(doc->sceneNode(owner)->Name);
	EXPECT_TRUE(level->ExportText.startsWith(lodWords)) << level->ExportText.toStdString();
	EXPECT_TRUE(level->ExportText.endsWith(", a coarse mesh level")) << level->ExportText.toStdString();
	EXPECT_FALSE(doc->sceneNode(owner)->ExportText.contains("coarse")) << doc->sceneNode(owner)->ExportText.toStdString();
	// the nodes of the levels, and no other node, are the nodes with the mark of a level (LOD Nodes)
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const bool inRow = (quint32)id == shape.LodLevels[0].Node || (quint32)id == shape.LodLevels[1].Node;
		EXPECT_EQ(inRow, (doc->sceneNode(id)->Helpers & SceneHelperLodLevel) != 0) << doc->sceneNode(id)->Name.toStdString();
	}
	// the shapes that are none have no levels
	for (size_t s = 0; s < doc->shapes().size(); ++s)
		if ((int)s != multi && doc->shapes()[s].ClassName != "multi_lod")
			EXPECT_TRUE(doc->shapes()[s].LodLevels.empty()) << doc->shapes()[s].Name.toStdString();
}

// A name of a LOD list that names no node of the scene (the export leaves that level out, with a warning) is the problem mark of LOD
// Nodes on the node with the list, which is then counted in the category as a node that holds a name that names no node: one marker
// for each such name, of that node, which the view puts at the end of the row of its multi-LOD shape. The birch of the graphics
// folder names one LOD node it does not have; no other node of it has the mark
TEST_F(CUTMtledDocMaxCorpus, ALodListNameThatNamesNoNodeIsTheProblemMarkOfLodNodes)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "stuff/jungle/decors/vegetations/bad_distance_sans_croisillons/fo_s2_birch.max");
	ASSERT_TRUE(doc);
	const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	TSceneNodeId lister = NoSceneNode;
	uint unresolved = 0;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		uint names = 0;
		for (const SNodePropProblem &problem : doc->nodePropProblems(id))
			names += problem.Prop == NLSCENEPROPS::LodNames && problem.Text.startsWith("No node of the scene is named") ? 1 : 0;
		const SSceneNode *n = doc->sceneNode(id);
		EXPECT_EQ(names != 0, (n->HelperProblems & SceneHelperLodLevel) != 0) << n->Name.toStdString();
		if (!names)
			continue;
		EXPECT_EQ(NoSceneNode, lister) << "a second node with such a name: " << n->Name.toStdString();
		lister = id;
		unresolved = names;
		EXPECT_TRUE(n->Helpers & SceneHelperLodLevel) << "the node with the list is a node of LOD Nodes: " << n->Name.toStdString();
	}
	ASSERT_NE(NoSceneNode, lister) << "the birch names no LOD node it does not have";
	EXPECT_EQ(1u, unresolved);
	// its node gives a multi-LOD shape (the level of the name left out), at the end of whose row the mark stands
	bool multiLod = false;
	for (int shape : doc->sceneNode(lister)->Shapes)
		multiLod = multiLod || (!doc->shapes()[shape].LodLevels.empty() && doc->shapes()[shape].LodLevels[0].Node == (quint32)lister);
	EXPECT_TRUE(multiLod);
	uint markers = 0;
	for (const SSceneHelper &helper : backend->sceneHelpers())
	{
		if (helper.Kind != SceneHelperLodLevel)
			continue;
		EXPECT_EQ((uint32)lister, helper.Node);
		EXPECT_TRUE(helper.Problem);
		++markers;
	}
	EXPECT_EQ(unresolved, markers) << "a marker for each name that names no node";
}

// The note of Export animated materials on a node that shows a NeL Material that exports its texture matrix with keys on its
// placement (the growth of the aura of the graphics folder: both switches of the node on, the shape process writes its animation with
// the tracks of the material): none while the animation plays; with the switch off, that the texture animation of the material does
// not play on the node until it is on; with Allow automatic animation off, that the shape process writes no animation of the node;
// none when the material no longer exports its texture matrix, or on another row. It says what the export makes of the value of the
// row, whose change the export follows: a consequence, never a note that the export does not follow the row
TEST_F(CUTMtledDocMaxCorpus, TheNoteOfExportAnimatedMaterialsSaysWhenTheTextureAnimationDoesNotPlay)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "sfx/3dsmax_projects/aura_divinity_growth.max");
	ASSERT_TRUE(doc);
	TSceneNodeId node = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Name == "aura_divinity_growth01")
			node = id;
	ASSERT_NE(NoSceneNode, node);
	ASSERT_TRUE(doc->sceneNode(node)->Export & ExportShape) << doc->sceneNode(node)->ExportText.toStdString();
	ASSERT_TRUE(doc->nodeProps(node)->value(NLSCENEPROPS::AnimatedMaterials).asBool());
	ASSERT_TRUE(doc->nodeProps(node)->value(NLSCENEPROPS::AutomaticAnimation).asBool());
	// the material of the node that exports its texture matrix, with keys on its placement
	TNodeId animated = NoNode;
	std::vector<TNodeId> pending(1, doc->sceneNode(node)->Material);
	while (!pending.empty() && animated == NoNode)
	{
		const CMaterialNode *m = doc->node(pending.back());
		pending.pop_back();
		if (!m)
			continue;
		for (const SSubSlot &sub : m->subSlots())
			pending.push_back(sub.Child);
		if (m->kind() == NodeNel && m->params().bExportTextureMatrix)
			animated = m->id();
	}
	ASSERT_NE(NoNode, animated) << "no material of the node exports its texture matrix";
	const QString name = doc->node(animated)->name();
	const auto note = [&]() { return doc->nodePropConsequence(node, NLSCENEPROPS::AnimatedMaterials); };
	EXPECT_TRUE(note().isEmpty()) << note().toStdString();
	EXPECT_TRUE(doc->nodePropConsequence(node, NLSCENEPROPS::AutomaticAnimation).isEmpty());
	QString error;
	const std::vector<TSceneNodeId> only(1, node);

	// Export animated materials off
	ASSERT_TRUE(doc->setNodeProp(only, NLSCENEPROPS::AnimatedMaterials, NLSCENEPROPS::CPropValue::fromBool(false), 0, &error)) << error.toStdString();
	EXPECT_TRUE(note().startsWith(QString("The texture animation of '%1'").arg(name))) << note().toStdString();
	EXPECT_TRUE(note().contains("does not play on this node until Export animated materials is on")) << note().toStdString();
	EXPECT_TRUE(doc->nodePropNote(node, NLSCENEPROPS::AnimatedMaterials).isEmpty())
	    << "the export follows Export animated materials: " << doc->nodePropNote(node, NLSCENEPROPS::AnimatedMaterials).toStdString();
	// the material without its texture matrix: nothing of it is animated on any node
	ASSERT_TRUE(doc->setParam(animated, CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(false), 0, &error)) << error.toStdString();
	EXPECT_TRUE(note().isEmpty()) << note().toStdString();
	doc->undoStack()->undo();
	EXPECT_FALSE(note().isEmpty());
	doc->undoStack()->undo();
	EXPECT_TRUE(note().isEmpty()) << note().toStdString();

	// Allow automatic animation off: the shape process writes no animation of the node
	ASSERT_TRUE(doc->setNodeProp(only, NLSCENEPROPS::AutomaticAnimation, NLSCENEPROPS::CPropValue::fromBool(false), 0, &error)) << error.toStdString();
	const QString notWritten = QString("The texture animation of '%1' does not play on this node: Allow automatic animation is off, so the shape process "
	                                   "writes no animation of it")
	                               .arg(name);
	EXPECT_TRUE(note().startsWith(notWritten)) << note().toStdString();
	EXPECT_TRUE(doc->nodePropNote(node, NLSCENEPROPS::AnimatedMaterials).isEmpty()) << doc->nodePropNote(node, NLSCENEPROPS::AnimatedMaterials).toStdString();
	doc->undoStack()->undo();
	EXPECT_TRUE(note().isEmpty()) << note().toStdString();
}

// The note of the rows of a placement with keys in a .max file (the growth of the aura): the document gives it with the sentences of
// the .max route, the value at frame 0 and the animation moving the texture matrix on a node with Export animated materials
TEST_F(CUTMtledDocMaxCorpus, TheKeysOfAPlacementOfAMaxFileAreSaidForItsRoute)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "sfx/3dsmax_projects/aura_divinity_growth.max");
	ASSERT_TRUE(doc);
	TNodeId keyed = NoNode;
	uint slot = 0;
	for (TNodeId id : doc->nodeIds())
	{
		const CMaterialNode *m = doc->node(id);
		for (uint s = 0; m && m->kind() == NodeNel && s < NumTextureSlots && keyed == NoNode; ++s)
		{
			for (uint c = 0; c < NumTexMatCoords && keyed == NoNode; ++c)
			{
				if (m->params().Slots[s].Tracks[c].Keys.empty())
					continue;
				keyed = id;
				slot = s;
			}
		}
	}
	ASSERT_NE(NoNode, keyed) << "no NeL Material of the file has keys on its placement";
	const std::string note = doc->placementNote(keyed, slot);
	EXPECT_NE(std::string::npos, note.find("Animated in the file: ")) << note;
	EXPECT_NE(std::string::npos, note.find("The texture matrix of the material starts at the value at frame 0, and the animation moves it on a node with Export "
	                                       "animated materials"))
	    << note;
	EXPECT_EQ(placementNote(doc->node(keyed)->params(), slot), note);
}

// A level of a multi-LOD shape that shows a NeL Material whose texture moves (the growth of the aura: its second node made a LOD of the
// first, both showing the keyed material): the default animation of the shape holds the tracks of the materials the node with the list
// shows, by their names. With the node with the list showing another material, the texture of the level does not move, and the note of
// Export animated materials of the level (a row the export does not follow there) and the note of the placement of the material say
// so; with both showing the keyed material, neither does
TEST_F(CUTMtledDocMaxCorpus, TheTextureAnimationOfTheMaterialOfALevelOfAMultiLodShapeIsSaid)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "sfx/3dsmax_projects/aura_divinity_growth.max");
	ASSERT_TRUE(doc);
	TSceneNodeId first = NoSceneNode, second = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		first = doc->sceneNode(id)->Name == "aura_divinity_growth01" ? id : first;
		second = doc->sceneNode(id)->Name == "aura_divinity_growth02" ? id : second;
	}
	ASSERT_NE(NoSceneNode, first);
	ASSERT_NE(NoSceneNode, second);
	// the keyed material, and another one for the node with the list
	TNodeId keyed = NoNode, other = NoNode;
	uint slot = 0;
	for (TNodeId id : doc->nodeIds())
	{
		const CMaterialNode *m = doc->node(id);
		bool keys = false;
		for (uint s = 0; m && m->kind() == NodeNel && s < NumTextureSlots && !keys; ++s)
			for (uint c = 0; c < NumTexMatCoords && !keys; ++c)
				if (!m->params().Slots[s].Tracks[c].Keys.empty())
				{
					keys = true;
					slot = s;
				}
		if (keys && keyed == NoNode)
			keyed = id;
		else if (m && !keys && m->kind() != NodeMultiSub && other == NoNode)
			other = id;
	}
	ASSERT_NE(NoNode, keyed);
	ASSERT_NE(NoNode, other) << "the file has no second material";
	ASSERT_EQ(keyed, doc->sceneNode(second)->Material);
	QString error;
	ASSERT_TRUE(doc->setNodeProp(std::vector<TSceneNodeId>(1, first), NLSCENEPROPS::LodNames,
	    NLSCENEPROPS::CPropValue::fromStringList(std::vector<std::string>(1, "aura_divinity_growth02")), 0, &error))
	    << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_TRUE(doc->sceneNode(second)->Export & ExportLod) << doc->sceneNode(second)->ExportText.toStdString();
	ASSERT_EQ(first, doc->sceneNode(second)->LodOf);
	const auto levelNote = [&]() { return doc->nodePropNote(second, NLSCENEPROPS::AnimatedMaterials); };
	const QString level = "On 'aura_divinity_growth02' (a level of the multi-LOD shape of 'aura_divinity_growth01') the texture does not move";
	// both show the keyed material: the tracks of the node with the list move the level too
	EXPECT_TRUE(levelNote().isEmpty()) << levelNote().toStdString();
	EXPECT_EQ(std::string::npos, doc->placementNote(keyed, slot).find(level.toStdString())) << doc->placementNote(keyed, slot);
	// the node with the list shows another one
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, first), other, -1, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	const QString name = doc->node(keyed)->name();
	EXPECT_TRUE(levelNote().startsWith("This node is a level of the multi-LOD shape of 'aura_divinity_growth01': the shape process reads Export animated "
	                                   "materials on 'aura_divinity_growth01' alone"))
	    << levelNote().toStdString();
	EXPECT_TRUE(levelNote().contains(QString("The texture animation of '%1' does not play on this level, whatever this switch says").arg(name)))
	    << levelNote().toStdString();
	EXPECT_TRUE(doc->nodePropConsequence(second, NLSCENEPROPS::AnimatedMaterials).isEmpty());
	EXPECT_NE(std::string::npos, doc->placementNote(keyed, slot).find(level.toStdString())) << doc->placementNote(keyed, slot);
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(levelNote().isEmpty()) << levelNote().toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_FALSE(doc->sceneNode(second)->Export & ExportLod);
}

// What the editor's own reads of a .max scene (the places of the markers, the lights, the PACS primitives) do not read of a transform
// is a message of the load, with what to do, and not a line on the standard error: the tape measure of an animation file (a Look At
// node outside the biped) with the axis setting of its Look At controller made 3, which the reader does not know, in a copy. With the
// target of the tape made a bone of the biped instead, the tape is not placed through getNodeTM, which places no part of a biped (the
// target's place is the walk's): no message says a bone of the biped is placed without its transform
TEST_F(CUTMtledDocMaxCorpus, TheGapsOfTheTransformsTheEditorReadsAreMessagesOfTheLoad)
{
	const char *animation = "stuff/fyros/agents/actors/female/animation/anims/fy_hof_a_strafdroite.max";
	CScratchDir scratch("doc_max_transform_gaps");
	const std::string settings = scratch.dir() + "settings.max", target = scratch.dir() + "target.max";
	std::string tapeName, boneName;
	for (int copy = 0; copy < 2; ++copy)
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(m_Graphics + animation, err)) << err;
		PIPELINE::MAX::BUILTIN::CNodeImpl *tape = nullptr, *bone = nullptr;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(container->getByStorageIndex(i));
			if (!node)
				continue;
			if (!bone && PMAX_RIG::isBipedBoneNode(node))
				bone = node;
			bool biped = false;
			for (PIPELINE::MAX::BUILTIN::INode *p = node; p && dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(p); p = p->parent())
				biped = biped || PMAX_RIG::isBipedBoneNode(p) || PMAX_RIG::isBipedComNode(p);
			if (!tape && !biped && dynamic_cast<PIPELINE::MAX::BUILTIN::CControlLookAt *>(node->getReference(0)))
				tape = node;
		}
		ASSERT_TRUE(tape) << "no Look At node outside the biped";
		ASSERT_TRUE(bone);
		tapeName = ucstring(tape->userName()).toUtf8();
		boneName = ucstring(bone->userName()).toUtf8();
		PIPELINE::MAX::BUILTIN::CControlLookAt *lookAt = dynamic_cast<PIPELINE::MAX::BUILTIN::CControlLookAt *>(tape->getReference(0));
		if (copy == 0)
		{
			std::vector<uint8> *leaf = const_cast<std::vector<uint8> *>(lookAt->claimedLeaf(0x0100));
			ASSERT_TRUE(leaf && leaf->size() == 4);
			(*leaf)[0] = 3;
		}
		else
		{
			lookAt->setReference(0, bone);
		}
		ASSERT_TRUE(file.saveCopy(copy == 0 ? settings : target, err)) << err;
	}
	const auto said = [](const CDocument *doc, const std::string &node) {
		std::vector<SProblem> found;
		for (const SProblem &message : doc->messages())
			if (message.Text.startsWith(QString("The node '%1' is placed without part of its transform: ").arg(fromUtf8(node))))
				found.push_back(message);
		return found;
	};
	CSession session;
	ASSERT_TRUE(init(session));
	{
		SCOPED_TRACE("the axis setting of the Look At controller made 3");
		CDocument *doc = session.open(QString::fromStdString(settings), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		const std::vector<SProblem> tape = said(doc, tapeName);
		ASSERT_EQ(1u, tape.size()) << "the gap of the Look At node is no message of the load";
		EXPECT_TRUE(tape[0].Text.contains("its Look At controller has the axis setting 3, which is not read")) << toUtf8(tape[0].Text);
		EXPECT_EQ(SeverityWarning, tape[0].Severity);
		EXPECT_TRUE(tape[0].Remedy.contains("set the axis of its Look At controller to Z, not flipped")) << toUtf8(tape[0].Remedy);
		EXPECT_EQ(fromUtf8(tapeName), tape[0].Node);
		session.close(doc);
	}
	{
		SCOPED_TRACE("the target made a bone of the biped");
		CDocument *doc = session.open(QString::fromStdString(target), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		EXPECT_TRUE(said(doc, boneName).empty()) << "the tape is placed through getNodeTM, which does not place the bone it looks at: "
		                                         << toUtf8(said(doc, boneName).front().Text);
		EXPECT_TRUE(said(doc, tapeName).empty()) << toUtf8(said(doc, tapeName).front().Text);
		session.close(doc);
	}
}

TEST_F(CUTMtledDocMaxCorpus, ANodeIsHiddenInTheFileAsTheProgramShowsIt)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "stuff/fyros/decors/vegetations/fy_s1_baobab_a.max");
	ASSERT_TRUE(doc);
	std::map<QString, bool> hidden;
	for (TSceneNodeId id : doc->sceneNodeIds())
		hidden[doc->sceneNode(id)->Name] = doc->sceneNode(id)->Hidden;
	ASSERT_EQ(1u, hidden.count("FY_S1_baobab_A"));
	ASSERT_EQ(1u, hidden.count("Dummy01"));
	EXPECT_FALSE(hidden["FY_S1_baobab_A"]);
	EXPECT_TRUE(hidden["FY_S1_baobab_A_X"]);
	EXPECT_FALSE(hidden["Dummy01"]) << "a helper the program shows";
	EXPECT_TRUE(hidden["PACS Cyl01"]);
	session.close(doc);
}

// The bones of the view are the skeleton the skeleton export writes, asked of the function that export calls: a node has
// the mark of a bone when the walk has it, at the place of the walk, the root (Bip01) ringed, a line to each child; a
// node named as a part of a skeleton that the walk does not reach says so. A copy with Bip01 renamed: the skeleton
// export writes nothing of it, which the load and each such node say
TEST_F(CUTMtledDocMaxCorpus, TheBonesAreThoseOfTheSkeletonExport)
{
	const char *skeleton = "stuff/fyros/agents/actors/female/animation/skeletons/fy_hof_skel_big.max";
	// the walk of the skeleton export, on the file read here
	std::map<std::string, std::vector<NLMISC::CVector>> walked;
	std::string rootName;
	size_t boneCount = 0, children = 0;
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(m_Graphics + skeleton, err)) << err;
		std::vector<PMAX_RIG::Bone> bones;
		ASSERT_TRUE(PMAX_RIG::walkSkeleton(*file.scene(), *file.classDirectory(), bones));
		PMAX_RIG::clearRigState();
		for (const PMAX_RIG::Bone &bone : bones)
		{
			const std::string name = ucstring(bone.Node->userName()).toUtf8();
			walked[name].push_back(bone.WorldTM.getPos());
			if (bone.FatherId < 0)
				rootName = name;
			else
				++children;
		}
		boneCount = bones.size();
	}
	ASSERT_GT(boneCount, 50u);
	EXPECT_TRUE(nodeNameIsSkeletonRoot(rootName)) << rootName;

	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, skeleton);
	ASSERT_TRUE(doc);
	const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	size_t marked = 0, roots = 0, outside = 0;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *n = doc->sceneNode(id);
		const uint32 bone = n->Helpers & (SceneHelperBone | SceneHelperBoneRoot);
		const std::string name = toUtf8(n->Name);
		EXPECT_EQ(walked.count(name) != 0, bone != 0) << name;
		if (bone)
		{
			++marked;
			roots += (bone & SceneHelperBoneRoot) ? 1 : 0;
			EXPECT_EQ((bone & SceneHelperBoneRoot) != 0, name == rootName) << name;
		}
		else if (n->Export & ExportSkeleton)
		{
			++outside;
			EXPECT_TRUE(n->ExportText.contains("not under Bip01: no bone of the skeleton the export writes")) << toUtf8(n->ExportText);
		}
	}
	EXPECT_EQ(boneCount, marked);
	EXPECT_EQ(1u, roots);
	// each bone where the walk places it, with a line to each of its children
	size_t helpers = 0, links = 0;
	for (const SSceneHelper &helper : backend->sceneHelpers())
	{
		if (helper.Kind != SceneHelperBone && helper.Kind != SceneHelperBoneRoot)
			continue;
		++helpers;
		links += helper.Links.size();
		const std::string name = toUtf8(doc->sceneNode(helper.Node)->Name);
		ASSERT_EQ(1u, walked.count(name)) << name;
		bool at = false;
		for (const NLMISC::CVector &place : walked[name])
			at = at || (place - helper.Position).norm() < 1e-4f;
		EXPECT_TRUE(at) << name;
	}
	EXPECT_EQ(boneCount, helpers);
	EXPECT_EQ(children, links) << "a line to each child";
	std::cout << "[ INFO     ] " << boneCount << " bones, " << outside << " nodes named as parts of a skeleton outside the walk" << std::endl;
	for (const SProblem &message : doc->messages())
		EXPECT_FALSE(message.Text.contains("no node named Bip01")) << toUtf8(message.Text);
	session.close(doc);

	// Bip01 renamed: no skeleton, said once by the load and on each node named as a part of one
	CScratchDir scratch("doc_max_no_bip01");
	const std::string copy = scratch.dir() + "no_bip01.max";
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(m_Graphics + skeleton, err)) << err;
		PIPELINE::MAX::BUILTIN::CNodeImpl *root = nullptr;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		for (uint32 i = 0; i < container->storageObjectCount() && !root; ++i)
		{
			PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(container->getByStorageIndex(i));
			if (node && ucstring(node->userName()).toUtf8() == rootName)
				root = node;
		}
		ASSERT_TRUE(root);
		ASSERT_TRUE(root->setUserName("Bip_root", err)) << err;
		ASSERT_TRUE(file.saveCopy(copy, err)) << err;
	}
	doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	uint parts = 0;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *n = doc->sceneNode(id);
		EXPECT_EQ(0u, n->Helpers & (SceneHelperBone | SceneHelperBoneRoot)) << toUtf8(n->Name);
		if (!(n->Export & ExportSkeleton))
			continue;
		++parts;
		EXPECT_TRUE(n->ExportText.contains("the file has no node named Bip01: the skeleton export writes nothing of it")) << toUtf8(n->ExportText);
	}
	EXPECT_GT(parts, 0u);
	uint said = 0;
	for (const SProblem &message : doc->messages())
		said += message.Text.contains(QString("%1 nodes are named as parts of a skeleton, but the file has no node named Bip01: the skeleton export writes nothing").arg(parts)) ? 1 : 0;
	EXPECT_EQ(1u, said);
	session.close(doc);
}

// A file with several nodes named Bip01 (the male armor below has two): the skeleton export refuses it, so the Bones
// category has no bone to show, and says why instead of "no node named Bip01": each node named as a part of a skeleton
// says that several nodes are named Bip01, the load warns once with the objects of the file and the remedy, as the walk of
// the skeleton export gives them
TEST_F(CUTMtledDocMaxCorpus, SeveralBip01GiveNoBonesAndTheLoadSaysWhich)
{
	const char *several = "stuff/generique/agents/actors/male/wip/ge_hom_armor03_poor01.max";
	// the walk of the skeleton export, on the file read here
	std::string why;
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(m_Graphics + several, err)) << err;
		std::vector<PMAX_RIG::Bone> bones;
		EXPECT_FALSE(PMAX_RIG::walkSkeleton(*file.scene(), *file.classDirectory(), bones, &why));
		PMAX_RIG::clearRigState();
		EXPECT_TRUE(bones.empty());
	}
	ASSERT_FALSE(why.empty()) << "the walk gives no reason for a file with several Bip01";
	EXPECT_NE(std::string::npos, why.find("2 nodes are named Bip01 (the objects ")) << why;
	EXPECT_NE(std::string::npos, why.find("Rename all of them but one.")) << why;

	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, several);
	ASSERT_TRUE(doc);
	const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	// no bone: no mark on a node, no helper, and each node named as a part of a skeleton says why it is none
	uint parts = 0;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *n = doc->sceneNode(id);
		EXPECT_EQ(0u, n->Helpers & (SceneHelperBone | SceneHelperBoneRoot)) << toUtf8(n->Name);
		if (!(n->Export & ExportSkeleton))
			continue;
		++parts;
		EXPECT_TRUE(n->ExportText.contains("several nodes of the file are named Bip01: the skeleton export writes nothing of it")) << toUtf8(n->ExportText);
		EXPECT_FALSE(n->ExportText.contains("has no node named Bip01")) << toUtf8(n->ExportText);
	}
	EXPECT_GT(parts, 0u);
	for (const SSceneHelper &helper : backend->sceneHelpers())
		EXPECT_TRUE(helper.Kind != SceneHelperBone && helper.Kind != SceneHelperBoneRoot) << "a bone helper at node " << helper.Node;
	// the load warns once, with the reason of the walk as its remedy
	uint said = 0;
	for (const SProblem &message : doc->messages())
	{
		EXPECT_FALSE(message.Text.contains("has no node named Bip01")) << toUtf8(message.Text);
		if (message.Text != QString("%1 nodes are named as parts of a skeleton, but several nodes of the file are named Bip01: the skeleton export writes "
		                            "nothing of this file.")
		                        .arg(parts))
			continue;
		++said;
		EXPECT_EQ(SeverityWarning, message.Severity);
		EXPECT_EQ(fromUtf8(why), message.Remedy);
	}
	EXPECT_EQ(1u, said);
	session.close(doc);
}

// The instances of the view are those the instance group export writes as instances of a shape that is not their own,
// and the particle systems those it reads as such, asked of the functions that export calls (MAXSCENE, the XRef objects
// through XREFRESOLVE): in a room of the Zorai, a mesh with an Instance shape, two Dummies and a particle system, three of
// them XRef objects. Each is placed, an instance with the three axes of its node. A copy whose particle system names no
// file: the problem mark, its Export line and the load say it
TEST_F(CUTMtledDocMaxCorpus, TheInstancesAreThoseOfTheInstanceGroupExport)
{
	const char *room = "stuff/zorai/decors/constructions/salle_npc/zo_bt_piece_npc.max";
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, room);
	ASSERT_TRUE(doc);
	const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);

	// what the export takes, on the file read here (the load configured the resolution of the XRef objects)
	std::set<std::string> instances, particles;
	std::string particleName;
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(m_Graphics + room, err)) << err;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(container->getByStorageIndex(i));
			if (!node)
				continue;
			const std::string name = ucstring(node->userName()).toUtf8();
			if (!APPDATA::getScriptAppDataStr(node, NEL3D_APPDATA_IGNAME, "").empty() && MAXSCENE::isInstanceGroupInstance(*node)
			    && (MAXSCENE::isDummy(*node) || MAXSCENE::instanceShapeName(*node) != name))
				instances.insert(name);
			if (MAXSCENE::isParticleSystemObject(XREFRESOLVE::baseObjectOf(*node)))
			{
				particles.insert(name);
				particleName = name;
			}
		}
	}
	EXPECT_EQ(4u, instances.size()) << "a mesh with an Instance shape, two Dummies, a particle system";
	ASSERT_EQ(1u, particles.size());
	EXPECT_EQ(1u, instances.count(particleName)) << "a particle system is an instance of its .ps";

	uint marked = 0;
	TSceneNodeId particleNode = NoSceneNode;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *n = doc->sceneNode(id);
		const std::string name = toUtf8(n->Name);
		EXPECT_EQ(instances.count(name) != 0, (n->Helpers & SceneHelperInstance) != 0) << name;
		EXPECT_EQ(particles.count(name) != 0, (n->Helpers & SceneHelperParticles) != 0) << name;
		EXPECT_EQ(0u, n->HelperProblems) << name;
		marked += (n->Helpers & SceneHelperInstance) ? 1 : 0;
		if (n->Helpers & SceneHelperParticles)
		{
			particleNode = id;
			EXPECT_TRUE(n->ExportText.contains("a particle system of '") && n->ExportText.contains("zo_acc_ascenseur.ps'")) << toUtf8(n->ExportText);
		}
	}
	EXPECT_EQ(4u, marked);
	ASSERT_NE(NoSceneNode, particleNode);
	uint instanceHelpers = 0, particleHelpers = 0;
	for (const SSceneHelper &helper : backend->sceneHelpers())
	{
		if (helper.Kind == SceneHelperInstance)
		{
			++instanceHelpers;
			ASSERT_EQ(3u, helper.Axes.size()) << "the three axes of the node";
			for (const NLMISC::CVector &tip : helper.Axes)
				EXPECT_GT((tip - helper.Position).norm(), 0.f);
		}
		if (helper.Kind == SceneHelperParticles)
		{
			++particleHelpers;
			EXPECT_FALSE(helper.Problem);
			EXPECT_EQ((uint32)particleNode, helper.Node);
		}
	}
	EXPECT_EQ(4u, instanceHelpers);
	EXPECT_EQ(1u, particleHelpers);
	session.close(doc);

	// the particle system without its file: the problem mark, said on its node and by the load
	CScratchDir scratch("doc_max_ps_without_file");
	const std::string copy = scratch.dir() + "ps_without_file.max";
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(m_Graphics + room, err)) << err;
		PIPELINE::MAX::BUILTIN::CNelParticleSystem *system = nullptr;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		for (uint32 i = 0; i < container->storageObjectCount() && !system; ++i)
			system = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelParticleSystem *>(container->getByStorageIndex(i));
		ASSERT_TRUE(system);
		ASSERT_TRUE(system->setFileName("", err)) << err;
		ASSERT_TRUE(file.saveCopy(copy, err)) << err;
	}
	doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	const SSceneNode *system = nullptr;
	for (TSceneNodeId id : doc->sceneNodeIds())
		if (doc->sceneNode(id)->Helpers & SceneHelperParticles)
			system = doc->sceneNode(id);
	ASSERT_TRUE(system);
	EXPECT_EQ((uint32)SceneHelperParticles, system->HelperProblems);
	EXPECT_TRUE(system->ExportText.contains("a particle system that names no .ps file")) << toUtf8(system->ExportText);
	bool marked2 = false;
	for (const SSceneHelper &helper : backend->sceneHelpers())
		marked2 = marked2 || (helper.Kind == SceneHelperParticles && helper.Problem && helper.Node == (uint32)system->Id);
	EXPECT_TRUE(marked2) << "the problem mark";
	uint loadSaid = 0;
	for (const SProblem &message : doc->messages())
		loadSaid += message.Text.contains(QString("Node '%1': its particle system names no .ps file").arg(system->Name)) ? 1 : 0;
	EXPECT_EQ(1u, loadSaid);
	session.close(doc);
}

// A brick of a jungle village alone in the graphics folder of a project: the file its node ma_imm_ext-NB_01 shows as an XRef object
// (ma_immeuble_exterieur.max) is not there, and the file holds no copy of the object. The node gives no shape, and the load says it
// as an error of the node, with what the record names, the rule that looked for it, and that the export fails on it
TEST_F(CUTMtledDocMaxCorpus, AnXRefObjectWhoseSourceIsNotFoundIsAnErrorOfItsNode)
{
	const char *brick = "landscape/ligo/jungle/max/zonematerial-foret-village_nb_01.max";
	CScratchProject project("doc_max_xref_missing");
	const std::string copy = project.graphics() + "/" + brick;
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
	ASSERT_TRUE(NLMISC::CFile::copyFile(copy, m_Graphics + brick));
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	for (const SDocShape &shape : doc->shapes())
		EXPECT_NE("ma_imm_ext-NB_01", shape.Name.toStdString());
	uint said = 0;
	for (const SProblem &message : doc->messages())
	{
		if (message.Node != "ma_imm_ext-NB_01")
			continue;
		const std::string text = message.Text.toStdString();
		if (text.find("XRef") == std::string::npos)
			continue;
		++said;
		EXPECT_EQ(SeverityError, message.Severity) << text;
		EXPECT_EQ(0u, text.find("Node 'ma_imm_ext-NB_01' gives no shape: the object of another file its XRef object shows is not found, and the file "
		                        "holds no copy of it: "))
		    << text;
		EXPECT_NE(std::string::npos,
		    text.find("the XRef object shows the node 'MA_immeuble_exterieur' of "
		              "'R:\\graphics\\stuff\\matis\\decors\\constructions\\immeuble_exterieur\\ma_immeuble_exterieur.max', and that file is not found: "
		              "the drive and the first folder 'graphics' (or 'database') of the stored path are dropped and the rest is looked up without case "
		              "in the graphics folder"))
		    << text;
		EXPECT_EQ(text.size() - std::string("The export fails on it.").size(), text.rfind("The export fails on it.")) << text;
	}
	EXPECT_EQ(1u, said);
	session.close(doc);
}

// The particle systems at the foot and at the top of a waterfall of the jungle: each node names its .ps file, which the editor finds by
// its name in the particle folders of the project (the folders PsSourceDirectories of its build workspace lists) and reads; the Export line of the node says what an instance group writes of it (an instance of the shape the file name is) and
// which file the view shows; each is placed where the instance group export places its instance (the place of its marker)
TEST_F(CUTMtledDocMaxCorpus, TheParticleSystemsOfAWaterfallAreFoundInTheParticleFolders)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, CORPUS_WATERFALL);
	ASSERT_TRUE(doc);
	const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	const std::vector<SDocParticleSystem> &systems = doc->particleSystems();
	ASSERT_FALSE(systems.empty());
	std::set<QString> files;
	uint marked = 0;
	for (TSceneNodeId id : doc->sceneNodeIds())
		marked += (doc->sceneNode(id)->Helpers & SceneHelperParticles) ? 1 : 0;
	EXPECT_EQ(marked, (uint)systems.size()) << "every particle system of the file names a file, and is placed";
	for (const SDocParticleSystem &system : systems)
	{
		const SSceneNode *n = doc->sceneNode((TSceneNodeId)system.SceneNode);
		ASSERT_TRUE(n);
		EXPECT_EQ(SceneNodeParticles, n->Kind) << toUtf8(n->Name);
		EXPECT_NE(0u, n->Export & ExportParticles);
		EXPECT_EQ(0u, n->HelperProblems & SceneHelperParticles) << toUtf8(n->Name);
		// the file of the particle folders of its name, read
		const QFileInfo found(system.Found.File);
		EXPECT_TRUE(found.isFile()) << toUtf8(system.Found.File);
		EXPECT_TRUE(system.Found.File.startsWith(QString::fromStdString(m_Graphics) + "sfx/", Qt::CaseInsensitive)) << toUtf8(system.Found.File);
		EXPECT_EQ(QString::fromStdString(NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(system.Authored, false))).toLower(), found.fileName().toLower());
		EXPECT_TRUE(system.Found.Problem.isEmpty()) << toUtf8(system.Found.Problem);
		EXPECT_TRUE(system.Found.Others.isEmpty());
		EXPECT_TRUE(dynamic_cast<NL3D::CParticleSystemShape *>((NL3D::IShape *)system.Found.Shape) != nullptr);
		files.insert(found.fileName().toLower());
		// the Export line: the instance an instance group writes of it, and the file the view shows
		const QString shapeName = QString::fromStdString(NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(system.Authored, false)));
		EXPECT_TRUE(n->ExportText.contains(QString("a particle system of '%1', which an instance group places as an instance of the shape '%2'")
		        .arg(QString::fromStdString(system.Authored), shapeName)))
		    << toUtf8(n->ExportText);
		EXPECT_TRUE(n->ExportText.contains(QString("the view shows '%1'").arg(shownInGraphics(system.Found.File)))) << toUtf8(n->ExportText);
		// in a few words, by its name alone
		EXPECT_TRUE(n->ExportLabel.startsWith(QString("the particle system '%1'").arg(shapeName))) << toUtf8(n->ExportLabel);
		EXPECT_FALSE(n->ExportLabel.contains('\\') || n->ExportLabel.contains('/')) << toUtf8(n->ExportLabel);
		// where the export places it: the place of its marker
		bool placed = false;
		for (const SSceneHelper &helper : backend->sceneHelpers())
		{
			if (helper.Kind != SceneHelperParticles || helper.Node != system.SceneNode)
				continue;
			placed = true;
			EXPECT_LT((system.Matrix.getPos() - helper.Position).norm(), 0.001f);
		}
		EXPECT_TRUE(placed);
	}
	EXPECT_EQ(1u, files.count("ju_waterfall_base.ps")) << "the splash at the foot of the waterfall";
	EXPECT_EQ(1u, files.count("ju_waterfall_source.ps"));
	session.close(doc);
}

// A particle system whose file is in none of the particle folders: the view draws none of it, which its Export line says with where the
// file was looked for, its marker has the problem mark, and the load says it with the remedy; and one whose file does not load (the
// reader's error), and a name two files of the particle folders have (the view shows the first by the order of the folders, and the
// load says which the ps process keeps), in a project of their own whose workspace lists the two particle folders
TEST_F(CUTMtledDocMaxCorpus, AParticleSystemNotFoundOrNotLoadedIsAProblemOfItsNode)
{
	const char *table = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CScratchProject project("doc_max_ps_files");
	const std::string candle = m_Graphics + "sfx/buildings/fy_candle_flame.ps";
	ASSERT_TRUE(NLMISC::CFile::fileExists(candle));
	project.write("sfx/aaa/twice.ps", fileText(candle));
	project.write("sfx/bbb/twice.ps", fileText(candle));
	project.write("sfx/aaa/broken.ps", "this is no particle system");
	{
		const QString workspace = QString::fromStdString(project.root()) + "/leveldesign/workspace/common/sfx/directories.py";
		QDir().mkpath(QFileInfo(workspace).absolutePath());
		QFile file(workspace);
		ASSERT_TRUE(file.open(QIODevice::WriteOnly));
		file.write("PsSourceDirectories = [ ]\nPsSourceDirectories += [ \"sfx/aaa\" ]\nPsSourceDirectories += [ \"sfx/bbb\" ]\n");
	}
	const char *names[] = { "R:\\graphics\\sfx\\buildings\\no_such_system.ps", "R:\\graphics\\sfx\\broken.ps", "W:\\database\\sfx\\TWICE.ps" };
	for (uint k = 0; k < 3; ++k)
	{
		const std::string copy = project.graphics() + NLMISC::toString("/stuff/table_%u.max", k);
		{
			PIPELINE::MAX::CMaxDocument file;
			std::string err;
			ASSERT_TRUE(file.load(m_Graphics + table, err)) << err;
			PIPELINE::MAX::BUILTIN::CNelParticleSystem *object = nullptr;
			PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
			for (uint32 i = 0; i < container->storageObjectCount() && !object; ++i)
				object = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelParticleSystem *>(container->getByStorageIndex(i));
			ASSERT_TRUE(object);
			ASSERT_TRUE(object->setFileName(names[k], err)) << err;
			NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
			ASSERT_TRUE(file.saveCopy(copy, err)) << err;
		}
		CSession session;
		ASSERT_TRUE(project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		ASSERT_EQ(1u, doc->particleSystems().size());
		const SDocParticleSystem &system = doc->particleSystems()[0];
		const SSceneNode *n = doc->sceneNode((TSceneNodeId)system.SceneNode);
		ASSERT_TRUE(n);
		EXPECT_EQ(names[k], system.Authored);
		QStringList said;
		for (const SProblem &message : doc->messages())
			if (message.Text.startsWith(QString("Node '%1': ").arg(n->Name)))
				said << message.Text + " " + message.Remedy;
		if (k == 0)
		{
			EXPECT_TRUE(system.Found.File.isEmpty());
			EXPECT_TRUE(!system.Found.Shape);
			EXPECT_NE(0u, n->HelperProblems & SceneHelperParticles) << "the problem mark";
			EXPECT_TRUE(n->ExportText.contains(QString("that file is in none of the 2 folders of PsSourceDirectories of the build workspace ('%1'), so the "
			                                           "view draws none")
			        .arg(pathInText(QString::fromStdString(project.root()) + "/leveldesign/workspace"))))
			    << toUtf8(n->ExportText);
			ASSERT_EQ(1, said.size()) << toUtf8(said.join("\n"));
			EXPECT_TRUE(said[0].contains("its particle system 'R:\\graphics\\sfx\\buildings\\no_such_system.ps' is in none of the 2 folders of "
			                             "PsSourceDirectories"))
			    << toUtf8(said[0]);
			EXPECT_TRUE(said[0].contains("Put no_such_system.ps into one of those folders")) << toUtf8(said[0]);
		}
		else if (k == 1)
		{
			EXPECT_TRUE(system.Found.File.endsWith("sfx/aaa/broken.ps")) << toUtf8(system.Found.File);
			EXPECT_TRUE(!system.Found.Shape);
			EXPECT_TRUE(system.Found.Problem.startsWith("which does not load (")) << toUtf8(system.Found.Problem);
			EXPECT_NE(0u, n->HelperProblems & SceneHelperParticles) << "the problem mark";
			EXPECT_TRUE(n->ExportText.contains(QString("that file is '%1', which does not load (").arg(shownInGraphics(system.Found.File)))) << toUtf8(n->ExportText);
			EXPECT_FALSE(n->ExportText.contains(QString::fromStdString(project.root()), Qt::CaseInsensitive)) << toUtf8(n->ExportText);
			EXPECT_TRUE(n->ExportLabel.contains("the particle system 'broken.ps', whose file does not load")) << toUtf8(n->ExportLabel);
			ASSERT_EQ(1, said.size()) << toUtf8(said.join("\n"));
			EXPECT_TRUE(said[0].contains("Save it again from the particle editor")) << toUtf8(said[0]);
		}
		else
		{
			// the first by the order of the folders, the case of the letters aside; the other named
			EXPECT_TRUE(system.Found.File.endsWith("sfx/aaa/twice.ps")) << toUtf8(system.Found.File);
			ASSERT_EQ(1, system.Found.Others.size());
			EXPECT_TRUE(system.Found.Others[0].endsWith("sfx/bbb/twice.ps")) << toUtf8(system.Found.Others[0]);
			EXPECT_TRUE(system.Found.Problem.isEmpty());
			EXPECT_TRUE(system.Found.Shape);
			EXPECT_EQ(0u, n->HelperProblems & SceneHelperParticles);
			EXPECT_TRUE(n->ExportText.contains("(the first of 2 files of that name in the particle folders)")) << toUtf8(n->ExportText);
			ASSERT_EQ(1, said.size()) << toUtf8(said.join("\n"));
			EXPECT_TRUE(said[0].contains("several files of the particle folders are named TWICE.ps")) << toUtf8(said[0]);
			EXPECT_TRUE(said[0].contains("The ps process of the project 'common/sfx' copies them into one folder of the game data: it keeps the file of "
			                             "the folder it lists first"))
			    << toUtf8(said[0]);
			EXPECT_TRUE(said[0].contains(QString("The view shows '%1', of the folder listed first.").arg(shownInGraphics(system.Found.File)))) << toUtf8(said[0]);
		}
		session.close(doc);
	}
}

namespace {

/// A texture whose read fails to allocate, as a damaged size would make an allocation fail
class CUTAllocFailingTexture : public NL3D::CTextureFile
{
public:
	void serial(NLMISC::IStream &f) override
	{
		if (f.isReading())
			throw std::bad_alloc();
		NL3D::CTextureFile::serial(f);
	}
	NLMISC_DECLARE_CLASS(CUTAllocFailingTexture);
};

} // namespace

// A .ps file whose system bytes do not hold what NeL's particle readers expect (a stream error), or whose read throws anything else (an
// allocation that fails), loads no system and gives the reason: nothing leaves the document, nothing ends the program
TEST(CUTMtledDocParticles, ASystemThatDoesNotReadGivesItsReason)
{
	static bool registered = false;
	if (!registered)
		NLMISC_REGISTER_CLASS(CUTAllocFailingTexture);
	registered = true;
	QTemporaryDir dir;
	ASSERT_TRUE(dir.isValid());
	struct SCase
	{
		uint ExtraCollisions;
		NL3D::ITexture *Texture;
		const char *Reason;
	};
	const SCase cases[] = { { 0, new NL3D::CTextureFile("r26.tga"), nullptr }, { 2, new NL3D::CTextureFile("r26.tga"), "zones that collide" },
		{ 0, new CUTAllocFailingTexture(), "more memory than there is" } };
	for (const SCase &c : cases)
	{
		const QString path = writeParticleFile(dir.filePath(QString("r26_%1.ps").arg(c.Reason ? c.Reason : "good").replace(' ', '_')), c.ExtraCollisions, c.Texture);
		ASSERT_FALSE(path.isEmpty());
		NLMISC::CSmartPtr<NL3D::IShape> shape;
		QString error;
		ASSERT_TRUE(readParticleShape(path, shape, error)) << toUtf8(error);
		std::unique_ptr<NL3D::CParticleSystem> system(instanciateParticleSystem(*static_cast<NL3D::CParticleSystemShape *>((NL3D::IShape *)shape), error));
		if (!c.Reason)
		{
			EXPECT_TRUE(system) << toUtf8(error);
			continue;
		}
		EXPECT_FALSE(system);
		EXPECT_TRUE(error.contains(c.Reason)) << toUtf8(error);
	}
}

// What the document and its node say of a particle system follows the one decision of particleSystemState, at the load and after
// each reading of its file: a file whose shape reads while its system does not is drawn none of and has the problem mark, the Export
// line and the load's message that say why; fixed on disk, it is drawn and none of them says anything; broken then, and gone, the
// system read last stays drawn and the Export line and the message say what the file is now
TEST_F(CUTMtledDocMaxCorpus, WhatANodeSaysOfItsParticleSystemFollowsTheSystem)
{
	const char *table = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CScratchProject project("doc_max_ps_state");
	{
		const QString workspace = QString::fromStdString(project.root()) + "/leveldesign/workspace/common/sfx/directories.py";
		QDir().mkpath(QFileInfo(workspace).absolutePath());
		QFile file(workspace);
		ASSERT_TRUE(file.open(QIODevice::WriteOnly));
		file.write("PsSourceDirectories = [ \"sfx/aaa\" ]\n");
	}
	const QString ps = QString::fromStdString(project.graphics()) + "/sfx/aaa/inner.ps";
	QDir().mkpath(QFileInfo(ps).absolutePath());
	ASSERT_FALSE(writeParticleFile(ps, 2, new NL3D::CTextureFile("r26.tga")).isEmpty());
	const std::string copy = project.graphics() + "/stuff/table.max";
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(m_Graphics + table, err)) << err;
		PIPELINE::MAX::BUILTIN::CNelParticleSystem *object = nullptr;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		for (uint32 i = 0; i < container->storageObjectCount() && !object; ++i)
			object = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelParticleSystem *>(container->getByStorageIndex(i));
		ASSERT_TRUE(object);
		ASSERT_TRUE(object->setFileName("R:\\graphics\\sfx\\inner.ps", err)) << err;
		NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
		ASSERT_TRUE(file.saveCopy(copy, err)) << err;
	}
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	ASSERT_EQ(1u, doc->particleSystems().size());
	const auto said = [&]() {
		QStringList lines;
		for (const SProblem &message : doc->messages())
			if (message.Text.contains("particle system"))
				lines << message.Text + " " + message.Remedy;
		return lines;
	};
	const auto node = [&]() { return doc->sceneNode((TSceneNodeId)doc->particleSystems()[0].SceneNode); };
	ASSERT_TRUE(node());

	// the shape reads, its system does not
	{
		const SDocParticleSystem &system = doc->particleSystems()[0];
		EXPECT_TRUE(system.Found.Shape);
		EXPECT_TRUE(system.SystemError.contains("zones that collide")) << toUtf8(system.SystemError);
		const SParticleSystemState state = particleSystemState(system);
		EXPECT_FALSE(state.Drawn);
		EXPECT_TRUE(state.Problem.startsWith("whose system does not load (")) << toUtf8(state.Problem);
		EXPECT_NE(0u, node()->HelperProblems & SceneHelperParticles) << "the problem mark";
		EXPECT_TRUE(node()->ExportText.contains(QString("that file is '%1', whose system does not load (").arg(shownInGraphics(system.Found.File))))
		    << toUtf8(node()->ExportText);
		ASSERT_EQ(1, said().size()) << toUtf8(said().join("\n"));
		EXPECT_TRUE(said()[0].contains("whose system does not load (")) << toUtf8(said()[0]);
		EXPECT_TRUE(said()[0].contains("Save it again from the particle editor")) << toUtf8(said()[0]);
	}

	// fixed on disk: drawn, nothing said
	std::vector<SParticleFileNote> notes;
	ASSERT_FALSE(writeParticleFile(ps, 0, new NL3D::CTextureFile("r26.tga")).isEmpty());
	EXPECT_TRUE(doc->rereadParticleSystems(QStringList() << ps, notes));
	{
		const SDocParticleSystem &system = doc->particleSystems()[0];
		EXPECT_TRUE(system.SystemError.isEmpty()) << toUtf8(system.SystemError);
		const SParticleSystemState state = particleSystemState(system);
		EXPECT_TRUE(state.Drawn);
		EXPECT_TRUE(state.Problem.isEmpty()) << toUtf8(state.Problem);
		EXPECT_EQ(0u, node()->HelperProblems & SceneHelperParticles);
		EXPECT_TRUE(node()->ExportText.contains(QString("the view shows '%1'").arg(shownInGraphics(system.Found.File)))) << toUtf8(node()->ExportText);
		EXPECT_TRUE(said().isEmpty()) << toUtf8(said().join("\n"));
	}

	// broken (its system), then gone: the system read last stays drawn, and what the file is now is said
	ASSERT_FALSE(writeParticleFile(ps, 2, new NL3D::CTextureFile("r26.tga")).isEmpty());
	EXPECT_FALSE(doc->rereadParticleSystems(QStringList() << ps, notes));
	{
		const SDocParticleSystem &system = doc->particleSystems()[0];
		EXPECT_TRUE(system.Stale.startsWith("does not load (its system does not load: ")) << toUtf8(system.Stale);
		const SParticleSystemState state = particleSystemState(system);
		EXPECT_TRUE(state.Drawn);
		EXPECT_EQ(0u, node()->HelperProblems & SceneHelperParticles) << "drawn: no problem mark";
		EXPECT_TRUE(node()->ExportText.contains("which does not load (its system does not load: ")) << toUtf8(node()->ExportText);
		EXPECT_TRUE(node()->ExportText.contains("the view keeps the particle system it read last")) << toUtf8(node()->ExportText);
		ASSERT_EQ(1, said().size()) << toUtf8(said().join("\n"));
		EXPECT_TRUE(said()[0].contains("the view keeps the particle system it read last")) << toUtf8(said()[0]);
	}
	ASSERT_TRUE(QFile::remove(ps));
	EXPECT_FALSE(doc->rereadParticleSystems(QStringList() << ps, notes));
	EXPECT_TRUE(node()->ExportText.contains("which is no longer on disk")) << toUtf8(node()->ExportText);
	ASSERT_EQ(1, said().size()) << toUtf8(said().join("\n"));
	EXPECT_TRUE(said()[0].contains("Put the file back")) << toUtf8(said()[0]);
	session.close(doc);
}

namespace {

/// A copy of the table of fyros whose particle system names name, in a project whose workspace lists the particle folders folders
bool tableProject(const std::string &graphics, const CScratchProject &project, const char *name, const QStringList &folders, std::string &copy, std::string &err)
{
	const QString workspace = QString::fromStdString(project.root()) + "/leveldesign/workspace/common/sfx/directories.py";
	QDir().mkpath(QFileInfo(workspace).absolutePath());
	QFile list(workspace);
	if (!list.open(QIODevice::WriteOnly))
		return false;
	list.write("PsSourceDirectories = [ ]\n");
	for (const QString &folder : folders)
		list.write(QString("PsSourceDirectories += [ \"%1\" ]\n").arg(folder).toUtf8());
	list.close();
	PIPELINE::MAX::CMaxDocument file;
	if (!file.load(graphics + "stuff/fyros/decors/constructions/fy_acc_table_b.max", err))
		return false;
	PIPELINE::MAX::BUILTIN::CNelParticleSystem *object = nullptr;
	PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
	for (uint32 i = 0; i < container->storageObjectCount() && !object; ++i)
		object = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelParticleSystem *>(container->getByStorageIndex(i));
	if (!object || !object->setFileName(name, err))
		return false;
	copy = project.graphics() + "/stuff/table.max";
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
	return file.saveCopy(copy, err);
}

} // namespace

// A file of a particle system gone from disk while another file of its name is in another particle folder: the system read again is
// that file, which the load would have found, and its node and the load say it as they would have at the load
TEST_F(CUTMtledDocMaxCorpus, AParticleSystemWhoseFileIsGoneTakesAnotherFileOfItsName)
{
	CScratchProject project("doc_max_ps_other");
	const std::string candle = m_Graphics + "sfx/buildings/fy_candle_flame.ps";
	project.write("sfx/aaa/twice.ps", fileText(candle));
	project.write("sfx/bbb/twice.ps", fileText(candle));
	std::string copy, err;
	ASSERT_TRUE(tableProject(m_Graphics, project, "R:\\graphics\\sfx\\twice.ps", QStringList() << "sfx/aaa" << "sfx/bbb", copy, err)) << err;
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	ASSERT_EQ(1u, doc->particleSystems().size());
	const QString first = doc->particleSystems()[0].Found.File;
	ASSERT_TRUE(first.endsWith("sfx/aaa/twice.ps")) << toUtf8(first);
	ASSERT_EQ(1, doc->particleSystems()[0].Found.Others.size());
	const auto duplicates = [&]() {
		int count = 0;
		for (const SProblem &message : doc->messages())
			count += message.Text.contains("several files of the particle folders") ? 1 : 0;
		return count;
	};
	EXPECT_EQ(1, duplicates());

	ASSERT_TRUE(QFile::remove(first));
	std::vector<SParticleFileNote> notes;
	EXPECT_TRUE(doc->rereadParticleSystems(QStringList() << first, notes));
	const SDocParticleSystem &system = doc->particleSystems()[0];
	EXPECT_TRUE(system.Found.File.endsWith("sfx/bbb/twice.ps")) << toUtf8(system.Found.File);
	EXPECT_TRUE(system.Found.Others.isEmpty());
	EXPECT_TRUE(system.Stale.isEmpty()) << toUtf8(system.Stale);
	EXPECT_EQ(1u, system.Revision);
	EXPECT_TRUE(particleSystemState(system).Drawn);
	// the file gone is said with the file the view shows in its place, which loads
	ASSERT_EQ(1u, notes.size());
	EXPECT_EQ(first, notes[0].File);
	EXPECT_TRUE(notes[0].Gone);
	EXPECT_EQ(QString("the view shows '%1', the file of its name in another particle folder").arg(shownInGraphics(system.Found.File)), notes[0].Meanwhile);
	EXPECT_TRUE(notes[0].Other.isEmpty()) << toUtf8(notes[0].Other);
	const SSceneNode *n = doc->sceneNode((TSceneNodeId)system.SceneNode);
	ASSERT_TRUE(n);
	EXPECT_TRUE(n->ExportText.contains(QString("the view shows '%1'").arg(shownInGraphics(system.Found.File)))) << toUtf8(n->ExportText);
	EXPECT_FALSE(n->ExportText.contains("the first of")) << toUtf8(n->ExportText);
	EXPECT_EQ(0, duplicates()) << "one file of the name now";
	session.close(doc);
}

// A particle system whose file no particle folder has at the load: a file of its name that appears in a particle folder is read (the
// view watches the file of its name there), as the load would have found it
TEST_F(CUTMtledDocMaxCorpus, AParticleSystemNotFoundIsReadWhenItsFileAppears)
{
	CScratchProject project("doc_max_ps_late");
	std::string copy, err;
	ASSERT_TRUE(tableProject(m_Graphics, project, "R:\\graphics\\sfx\\late.ps", QStringList() << "sfx/aaa", copy, err)) << err;
	QDir().mkpath(QString::fromStdString(project.graphics()) + "/sfx/aaa");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	ASSERT_EQ(1u, doc->particleSystems().size());
	EXPECT_TRUE(doc->particleSystems()[0].Found.File.isEmpty());
	const SSceneNode *n = doc->sceneNode((TSceneNodeId)doc->particleSystems()[0].SceneNode);
	ASSERT_TRUE(n);
	EXPECT_NE(0u, n->HelperProblems & SceneHelperParticles);

	std::vector<SParticleFileNote> notes;
	const QString other = QString::fromStdString(project.write("sfx/aaa/other.ps", fileText(m_Graphics + "sfx/buildings/fy_candle_flame.ps")));
	EXPECT_FALSE(doc->rereadParticleSystems(QStringList() << other, notes)) << "a file of another name";
	const QString late = QString::fromStdString(project.write("sfx/aaa/LATE.ps", fileText(m_Graphics + "sfx/buildings/fy_candle_flame.ps")));
	EXPECT_TRUE(doc->rereadParticleSystems(QStringList() << late, notes));
	const SDocParticleSystem &system = doc->particleSystems()[0];
	EXPECT_EQ(QDir::cleanPath(late).toLower(), system.Found.File.toLower());
	EXPECT_EQ(1u, system.Revision);
	EXPECT_TRUE(particleSystemState(system).Drawn);
	n = doc->sceneNode((TSceneNodeId)system.SceneNode);
	EXPECT_EQ(0u, n->HelperProblems & SceneHelperParticles) << "the problem mark goes";
	EXPECT_TRUE(n->ExportText.contains("the view shows")) << toUtf8(n->ExportText);
	session.close(doc);
}

// The particle folders are those of PsSourceDirectories of the workspace, whose files the ps process copies without their subfolders:
// a file of a folder no list names is not found, and the lookup says where it is; files of one name in unlisted folders are no
// duplicates of the listed one
TEST_F(CUTMtledDocMaxCorpus, TheParticleFoldersAreThoseThePsProcessCopies)
{
	const QString graphics = QString::fromStdString(m_Graphics);
	const SParticleFolders folders = readParticleFolders(QString::fromStdString(m_Root), graphics);
	ASSERT_TRUE(folders.WorkspaceExists);
	QStringList common;
	for (const SParticleFolder &folder : folders.Folders)
		if (folder.Project == "common/sfx")
			common << folder.Written;
	EXPECT_EQ(QStringList() << "sfx/buildings" << "sfx/environment" << "sfx/fighting" << "sfx/magic" << "sfx/moving" << "sfx/teaser" << "sfx/forage"
	                        << "sfx/monsters",
	    common);
	const QStringList paths = particleFolderPaths(folders);
	for (const QString &unlisted : { "sfx/monsters/pws", "sfx/magic/pws", "sfx/interface", "sfx/telepod/fyros" })
		EXPECT_FALSE(paths.contains(QDir::cleanPath(graphics + "/" + unlisted), Qt::CaseInsensitive)) << toUtf8(unlisted);

	const CParticleFiles files(folders);
	// a file in a subfolder of a listed folder
	const SParticleFileLookup tempsol = lookUpParticleFile(files, "tempsol.ps");
	EXPECT_TRUE(tempsol.File.isEmpty());
	ASSERT_EQ(1, tempsol.Uncopied.size());
	EXPECT_TRUE(tempsol.Uncopied[0].endsWith("sfx/monsters/pws/tempsol.ps", Qt::CaseInsensitive)) << toUtf8(tempsol.Uncopied[0]);
	EXPECT_TRUE(tempsol.Problem.contains("in a folder no list names, which the ps process does not copy")) << toUtf8(tempsol.Problem);
	EXPECT_TRUE(tempsol.Problem.contains(shownInGraphics(tempsol.Uncopied[0]))) << toUtf8(tempsol.Problem);
	EXPECT_FALSE(lookUpParticleFile(files, "sfx_interface_selectioncadre.ps").Uncopied.isEmpty());
	// the telepods: the one of sfx/magic, which the folders of sfx/telepod do not duplicate
	for (const char *telepod : { "fy_land_telepod.ps", "ma_land_telepod.ps", "tr_land_telepod.ps" })
	{
		const SParticleFileLookup found = lookUpParticleFile(files, std::string("telepod/x/") + telepod);
		EXPECT_TRUE(found.File.endsWith(QString("sfx/magic/") + telepod, Qt::CaseInsensitive)) << toUtf8(found.File);
		EXPECT_TRUE(found.Others.isEmpty()) << toUtf8(found.Others.join(", "));
		EXPECT_TRUE(found.Problem.isEmpty()) << toUtf8(found.Problem);
	}
}

// Files of one name in the particle folders: the ps process of one project keeps the one of the folder it lists first, the processes of
// several projects copy theirs into folders of their own; a project without a workspace has no particle folders, and says so
TEST(CUTMtledDocParticles, TheCopiesOfFilesOfOneNameAreThoseOfThePsProcesses)
{
	QTemporaryDir dir;
	ASSERT_TRUE(dir.isValid());
	const QString root = dir.path();
	const QString graphics = root + "/graphics";
	const auto put = [](const QString &path, const QByteArray &bytes) {
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile file(path);
		ASSERT_TRUE(file.open(QIODevice::WriteOnly)) << toUtf8(path);
		file.write(bytes);
	};
	put(root + "/leveldesign/workspace/common/sfx/directories.py", "PsSourceDirectories = [ ]\nPsSourceDirectories += [ \"sfx/b\" ]\nPsSourceDirectories += [ \"sfx/a\" ]\n");
	put(root + "/leveldesign/workspace/continents/c/directories.py", "ContinentName = \"c\"\nPsSourceDirectories = [ \"sfx/\" + ContinentName ]\n");
	for (const char *file : { "sfx/a/twice.ps", "sfx/b/twice.ps", "sfx/a/across.ps", "sfx/c/across.ps", "sfx/b/sub/below.ps" })
		put(graphics + "/" + file, "not a particle system");

	const CParticleFiles files(readParticleFolders(root, graphics));
	ASSERT_EQ(3u, files.folders().Folders.size());
	EXPECT_EQ("sfx/b", files.folders().Folders[0].Written);
	EXPECT_EQ("common/sfx/directories.py:2", files.folders().Folders[0].Source);
	EXPECT_EQ("sfx/c", files.folders().Folders[2].Written);
	EXPECT_EQ("continents/c", files.folders().Folders[2].Project);

	const SParticleFileLookup twice = lookUpParticleFile(files, "twice.ps");
	EXPECT_EQ(QDir::cleanPath(graphics + "/sfx/b/twice.ps"), twice.File);
	ASSERT_EQ(1, twice.Others.size());
	const QString kept = particleCopiesText(files, twice);
	EXPECT_TRUE(kept.contains("The ps process of the project 'common/sfx' copies them into one folder of the game data: it keeps the file of the "
	                          "folder it lists first"))
	    << toUtf8(kept);
	EXPECT_TRUE(kept.contains(QString("'%1'").arg(pathInGraphics(twice.File, graphics)))) << toUtf8(kept);
	const QString across = particleCopiesText(files, lookUpParticleFile(files, "across.ps"));
	EXPECT_TRUE(across.contains("The ps processes of several projects copy them into folders of the game data of their own")) << toUtf8(across);
	const SParticleFileLookup below = lookUpParticleFile(files, "below.ps");
	EXPECT_TRUE(below.File.isEmpty());
	EXPECT_EQ(1, below.Uncopied.size());

	// no workspace: no particle folders, the files below sfx are not copied either
	const CParticleFiles none(readParticleFolders(QString(), graphics));
	EXPECT_TRUE(none.folders().Folders.empty());
	const SParticleFileLookup alone = lookUpParticleFile(none, "twice.ps");
	EXPECT_TRUE(alone.File.isEmpty());
	EXPECT_EQ(2, alone.Uncopied.size());
	EXPECT_TRUE(alone.Problem.contains("the project has no root folder, so no workspace")) << toUtf8(alone.Problem);
	QDir(root + "/leveldesign").removeRecursively();
	EXPECT_TRUE(CParticleFiles(readParticleFolders(root, graphics)).foldersText().contains("the project has no workspace"));
}

// Every particle system of the particle folders reads, its system is made as NeL makes the system of an instance, and every texture file
// its particles hold is replaced by the one given for it: a shape made from the system again holds the replacements alone, which the
// system NeL makes of that shape reads back (the view gives exactly the files of the project's path rules this way)
TEST_F(CUTMtledDocMaxCorpus, EveryParticleSystemTakesTheTexturesGivenForItsFiles)
{
	const QStringList folders = particleFolderPaths(readParticleFolders(QString::fromStdString(m_Root), QString::fromStdString(m_Graphics)));
	ASSERT_FALSE(folders.isEmpty());
	uint systems = 0, textures = 0, groups = 0;
	QStringList failed;
	for (const QString &folder : folders)
	{
		for (const QFileInfo &info : QDir(folder).entryInfoList(QStringList() << "*.ps", QDir::Files, QDir::Name))
		{
			NLMISC::CSmartPtr<NL3D::IShape> shape;
			QString error;
			if (!readParticleShape(info.absoluteFilePath(), shape, error))
			{
				failed << error;
				continue;
			}
			NL3D::CParticleSystemShape *source = static_cast<NL3D::CParticleSystemShape *>((NL3D::IShape *)shape);
			std::unique_ptr<NL3D::CParticleSystem> system(instanciateParticleSystem(*source, error));
			if (!system)
			{
				failed << info.absoluteFilePath() + ": " + error;
				continue;
			}
			++systems;
			SParticleNeeds before;
			describeParticleSystem(*system, before);
			uint replaced = 0;
			replaceParticleTextures(*system, [&replaced](NL3D::CTextureFile &file) -> NL3D::ITexture * {
				++replaced;
				NL3D::CTextureFile *other = new NL3D::CTextureFile(file);
				other->setFileName("replaced/" + file.getFileName());
				return other;
			});
			std::unique_ptr<NL3D::CParticleSystemShape> made(particleShapeFrom(*source, *system));
			std::unique_ptr<NL3D::CParticleSystem> again(instanciateParticleSystem(*made, error));
			ASSERT_TRUE(again) << toUtf8(info.absoluteFilePath()) << ": " << toUtf8(error);
			SParticleNeeds after;
			describeParticleSystem(*again, after);
			ASSERT_EQ(before.Textures.size(), after.Textures.size()) << toUtf8(info.absoluteFilePath());
			for (size_t t = 0; t < after.Textures.size(); ++t)
				EXPECT_EQ("replaced/" + before.Textures[t], after.Textures[t]) << toUtf8(info.absoluteFilePath());
			EXPECT_GE(replaced, (uint)before.Textures.size());
			EXPECT_EQ(before.Meshes, after.Meshes);
			EXPECT_EQ(before.Sounds, after.Sounds);
			textures += (uint)before.Textures.size();
			groups += (uint)(replaced > before.Textures.size() ? 1 : 0);
			// the default tracks of the shape stay
			EXPECT_EQ(source->getDefaultTriggerTrack()->getDefaultValue(), made->getDefaultTriggerTrack()->getDefaultValue());
			for (uint k = 0; k < 4; ++k)
				EXPECT_EQ(source->getUserParamDefaultTrack(k)->getDefaultValue(), made->getUserParamDefaultTrack(k)->getDefaultValue());
		}
	}
	EXPECT_TRUE(failed.isEmpty()) << toUtf8(failed.join("\n"));
	EXPECT_GT(systems, 700u);
	EXPECT_GT(textures, systems);
	std::cout << systems << " particle systems, " << textures << " texture names" << std::endl;
}

// A PACS primitive whose parameters the PACS primitive export cannot read (one of them is no stored value, as a
// parameter a controller drives is none): the export stops on it and writes no primitive of the file. The node says so,
// with the reason the export gives and the remedy, the view has no primitive for it, the load says it, and the other
// primitives of the file, which the view draws, say that the export does not write them. The file is a copy of one with
// three primitives, written with the library: no file of the graphics folder is known to hold such a primitive.
TEST_F(CUTMtledDocMaxCorpus, APacsPrimitiveTheExportCannotReadSaysWhy)
{
	const char *threePrimitives = "stuff/tryker/decors/vegetations/tr_s2_mangrove_b.max";
	CScratchDir scratch("doc_max_pacs_unread");
	const std::string copy = scratch.dir() + "unread.max";
	QString unreadName;
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(m_Graphics + threePrimitives, err)) << err;
		std::vector<PIPELINE::MAX::BUILTIN::INode *> nodes;
		MAXSCENE::pacsPrimitiveNodes(file.scene()->container(), nodes);
		ASSERT_EQ(3u, nodes.size());
		PIPELINE::MAX::BUILTIN::CNelPacsPrimitive *primitive = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelPacsPrimitive *>(nodes[1]->getReference(1));
		ASSERT_TRUE(primitive && primitive->paramBlock());
		const PIPELINE::MAX::BUILTIN::CParamBlock2::SParam *mask
		    = primitive->paramBlock()->findParam((uint16)PIPELINE::MAX::BUILTIN::CNelPacsPrimitive::ParamCollisionMask);
		ASSERT_TRUE(mask && mask->HasConstant && mask->Chunk && mask->PayloadOff > 0);
		// (the mark of the record that says a value follows)
		mask->Chunk->Value[mask->PayloadOff - 1] &= (uint8)~0x40;
		unreadName = fromUtf8(ucstring(nodes[1]->userName()).toUtf8());
		ASSERT_TRUE(file.saveCopy(copy, err)) << err;
	}
	CSession session;
	ASSERT_TRUE(init(session));

	// the file as it is: three primitives the export writes and the view draws, and no word
	{
		CDocument *doc = open(session, threePrimitives);
		ASSERT_TRUE(doc);
		uint primitives = 0;
		for (TSceneNodeId id : doc->sceneNodeIds())
		{
			const SSceneNode *n = doc->sceneNode(id);
			if (!(n->Export & ExportPacs))
				continue;
			++primitives;
			EXPECT_TRUE(n->HelperProblem.isEmpty()) << toUtf8(n->HelperProblem);
			EXPECT_TRUE(n->ExportText.split(", ").contains("a PACS primitive")) << toUtf8(n->ExportText);
		}
		EXPECT_EQ(3u, primitives);
		EXPECT_EQ(3u, dynamic_cast<CMaxBackend *>(doc->backend())->pacsPrimitives().size());
		for (const SProblem &message : doc->messages())
			EXPECT_FALSE(message.Text.contains("PACS primitive")) << toUtf8(message.Text);
		session.close(doc);
	}

	// the copy
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const SSceneNode *unread = nullptr;
	uint others = 0;
	for (TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *n = doc->sceneNode(id);
		if (!(n->Export & ExportPacs))
			continue;
		if (n->Name == unreadName)
		{
			unread = n;
			continue;
		}
		++others;
		// a primitive the export can read is drawn, and says that the export writes none while it stops on the other
		EXPECT_TRUE(n->HelperProblem.isEmpty()) << toUtf8(n->HelperProblem);
		EXPECT_TRUE(n->ExportText.contains(QString("a PACS primitive, which the export does not write while it stops on '%1'").arg(unreadName)))
		    << toUtf8(n->ExportText);
	}
	ASSERT_TRUE(unread) << "no node " << toUtf8(unreadName);
	EXPECT_EQ(2u, others);
	const std::string reason = "one of the twelve parameters of the PACS primitive is missing from its parameter block, or is not stored as a value (a "
	                           "controller drives it)";
	EXPECT_TRUE(unread->ExportText.contains("a PACS primitive whose parameters the export cannot read")) << toUtf8(unread->ExportText);
	EXPECT_EQ(QString("The PACS primitive export cannot read the parameters of this primitive: %1. It stops on such a primitive and writes no PACS "
	                  "primitive of this file, the others included, and the view draws nothing for this one. In 3ds Max, give each parameter of the "
	                  "primitive a plain value (remove what animates it), or make the primitive again.")
	              .arg(fromUtf8(reason)),
	    unread->HelperProblem);
	// the view has the two primitives the export can read
	const std::vector<CMaxBackend::SPacsPrimitive> &drawn = dynamic_cast<CMaxBackend *>(doc->backend())->pacsPrimitives();
	EXPECT_EQ(2u, drawn.size());
	for (const CMaxBackend::SPacsPrimitive &primitive : drawn)
		EXPECT_NE(unread->Id, primitive.Node);
	// the load says it, once
	uint said = 0;
	for (const SProblem &message : doc->messages())
	{
		if (message.Severity == SeverityWarning && message.Text == QString("Node '%1': %2").arg(unread->Name, unread->HelperProblem))
			++said;
	}
	EXPECT_EQ(1u, said);
	// the export tool stops on that node with the same reason, and writes nothing
	const QString written = fromUtf8(scratch.dir()) + "unread.pacs_prim";
	QString output;
	EXPECT_EQ(1, runProgram(exportToolPath("pipeline_max_export_pacs_prim"), QStringList() << QString::fromStdString(copy) << written, &output))
	    << toUtf8(output);
	EXPECT_TRUE(output.contains(QString("ERROR: \"%1\": %2").arg(unreadName, fromUtf8(reason)))) << toUtf8(output);
	EXPECT_FALSE(QFile::exists(written));
	session.close(doc);
}

// A load with the geometry the export writes no shape of, as the window loads, adds shapes to the scene of the
// exported nodes and changes nothing else of it: each shape says what it is to the export, the exported shapes are
// those of the other load in their order, and the top level, what the export makes of every node and the warnings
// are the same. The LODs of a node and the parts of a skeleton get no shape of their own.
TEST_F(CUTMtledDocMaxCorpus, EveryGeometryNodeAddsShapesAndKeepsTheScene)
{
	const char *character = "stuff/fyros/agents/actors/male/fy_hom_armor00.max";
	// (the last one is an animation scene: most of its geometry is labels and frames the export does not write)
	const char *files[] = { character, CORPUS_MULTI_LOD, CORPUS_COLLISION, CORPUS_XREF,
		"stuff/zorai/agents/actors/male/animation/anims/zo_hom_assi_loop.max" };
	uint collisions = 0, accelerators = 0;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		CSession session;
		ASSERT_TRUE(init(session));
		CDocument *exported = open(session, files[f]);
		ASSERT_TRUE(exported);
		const std::vector<TNodeId> topLevel = exported->topLevel();
		std::vector<QString> shapeNames;
		for (size_t s = 0; s < exported->shapes().size(); ++s)
		{
			EXPECT_EQ(ShapeExported, exported->shapes()[s].Role);
			shapeNames.push_back(exported->shapes()[s].Name);
		}
		std::map<TSceneNodeId, SSceneNode> nodes;
		for (TSceneNodeId id : exported->sceneNodeIds())
			nodes[id] = *exported->sceneNode(id);
		QStringList warnings;
		for (const SProblem &message : exported->messages())
			if (message.Severity != SeverityInfo)
				warnings << message.Text;
		session.close(exported);

		SDocumentOptions options;
		options.AllGeometryNodes = true;
		session.setOptions(options);
		CDocument *all = open(session, files[f]);
		ASSERT_TRUE(all);
		EXPECT_EQ(topLevel, all->topLevel());
		std::vector<QString> exportedNames;
		uint others = 0;
		for (size_t s = 0; s < all->shapes().size(); ++s)
		{
			const SDocShape &shape = all->shapes()[s];
			if (shape.Role == ShapeExported)
			{
				exportedNames.push_back(shape.Name);
				continue;
			}
			++others;
			// what the export writes no shape of is no shape of the shape process, and plays no default animation
			const SSceneNode *node = all->sceneNode(all->nodeOfShape((int)s));
			ASSERT_TRUE(node) << toUtf8(shape.Name);
			EXPECT_EQ(0u, node->Export & ExportShape) << toUtf8(shape.Name);
			EXPECT_FALSE(shape.HasAnimation) << toUtf8(shape.Name);
			EXPECT_EQ(0u, node->Export & (ExportLod | ExportSkeleton)) << toUtf8(shape.Name);
			switch (shape.Role)
			{
			case ShapeCollision:
			case ShapeCollisionExterior:
				EXPECT_NE(0u, node->Export & ExportCollision) << toUtf8(shape.Name);
				++collisions;
				break;
			case ShapePortal:
			case ShapeCluster:
				EXPECT_NE(0u, node->Export & ExportAccelerator) << toUtf8(shape.Name);
				++accelerators;
				break;
			default:
				EXPECT_EQ(ShapeNotExported, shape.Role);
				break;
			}
		}
		EXPECT_EQ(shapeNames, exportedNames);
		// the LODs of the tree are in its multi-LOD shape alone
		if (files[f] == std::string(CORPUS_MULTI_LOD))
			EXPECT_EQ(0u, others);
		else
			EXPECT_GT(others, 0u) << "the file has no geometry the export writes no shape of: it tests nothing here";
		ASSERT_EQ(nodes.size(), all->sceneNodeIds().size());
		for (TSceneNodeId id : all->sceneNodeIds())
		{
			const SSceneNode &now = *all->sceneNode(id);
			const SSceneNode &before = nodes[id];
			QString difference;
			EXPECT_TRUE(before.sameContent(now, &difference)) << toUtf8(now.Name) << ": " << toUtf8(difference);
		}
		QStringList warningsNow;
		for (const SProblem &message : all->messages())
			if (message.Severity != SeverityInfo)
				warningsNow << message.Text;
		EXPECT_EQ(warnings, warningsNow);

		if (files[f] == character)
		{
			// the face of the character is flagged not to export: a shape for the view that shows everything
			bool found = false;
			for (size_t s = 0; s < all->shapes().size(); ++s)
			{
				if (all->shapes()[s].Name != "FY_HOM_visage")
					continue;
				found = true;
				EXPECT_EQ(ShapeNotExported, all->shapes()[s].Role);
				EXPECT_TRUE(all->shapes()[s].Shape);
				const SSceneNode *node = all->sceneNode(all->nodeOfShape((int)s));
				ASSERT_TRUE(node);
				EXPECT_NE(0u, node->Export & ExportFlaggedOff);
				EXPECT_FALSE(node->ShapeProcess);
				EXPECT_EQ(QString("flagged not to export"), node->ExportText);
			}
			EXPECT_TRUE(found) << "no shape of FY_HOM_visage";
		}
		session.close(all);
	}
	EXPECT_GT(collisions, 0u) << "no collision mesh among the files";
	EXPECT_GT(accelerators, 0u) << "no portal or cluster among the files";
}

// The flags that follow the shader type are driven by controllers in most NeL materials of the characters: they are
// no remark about the material (no load note), and the parameters still know they are not stored constants; a
// value a controller drives that the build reads keeps its note
TEST_F(CUTMtledDocMaxCorpus, TheFlagsThatFollowTheShaderTypeAreNoRemark)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "interfaces/anims_max/cp_hof_select.max");
	ASSERT_TRUE(doc);
	uint driven = 0, read = 0;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = doc->node(ids[i]);
		if (n->kind() != NodeNel)
			continue;
		if (!n->params().isConstant(P_bLightMap))
			++driven;
		for (const SProblem &p : n->problems())
		{
			for (TParamId flag : { P_bLightMap, P_bNormalShader, P_bSpecular, P_bUserColor, P_bWater, P_bPerPixelLightingShader })
				EXPECT_FALSE(p.Text.startsWith(QString::fromStdString(paramInfo(flag).Name + ":"))) << p.Text.toStdString();
			if (!p.Text.startsWith("iShader:"))
				continue;
			++read;
			// (in a few words without the name of the parameter: no control of the panel has it)
			EXPECT_EQ("A value without a field is animated in the file", toUtf8(p.Label));
		}
	}
	EXPECT_GT(driven, 0u) << "no NeL material of the file has a controller on bLightMap";
	EXPECT_GT(read, 0u) << "the note of iShader, driven by a controller whose value is read, is gone";
	session.close(doc);
}

// A texture slot that holds a texmap the editor does not read (a Mix) marks its material with what the slot holds,
// that the view shows no texture for it, and the remedy
TEST_F(CUTMtledDocMaxCorpus, ATexmapTheEditorDoesNotReadIsSaid)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, CORPUS_STATIC_MESH);
	ASSERT_TRUE(doc);
	uint marks = 0;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
		for (const SProblem &p : doc->node(ids[i])->problems())
		{
			if (p.Text.contains("holds a Mix texmap, from which no texture is built: the view shows none for this slot") && !p.Remedy.isEmpty())
			{
				++marks;
				EXPECT_EQ("Texture 1: a Mix texmap gives no texture", toUtf8(p.Label));
			}
			// (said once, by its name and not by the id of its class)
			EXPECT_FALSE(p.Text.contains("texmap class")) << toUtf8(p.Text);
		}
	EXPECT_EQ(1u, marks);
	session.close(doc);
}

namespace {

/// The NeL Materials of a document whose texture slot holds a cube map
std::vector<TNodeId> cubeMapMaterials(CDocument *doc, uint slot)
{
	std::vector<TNodeId> found;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
		if (doc->node(ids[i])->kind() == NodeNel && doc->node(ids[i])->params().Slots[slot].Kind == TexMapCube)
			found.push_back(ids[i]);
	return found;
}

/// The problems of a node that contain a text
std::vector<SProblem> problemsWith(const CMaterialNode *node, const QString &words)
{
	std::vector<SProblem> found;
	for (const SProblem &p : node->problems())
		if (p.Text.contains(words))
			found.push_back(p);
	return found;
}

} // namespace

// A texture slot that holds a Reflect/Refract texmap (the snowman's slot 2, of a specular material, its source From File)
// is a cube map of its six bitmaps on the faces of NL3D; a note of the load names them by the faces of the texmap and says
// that the view draws the cube and that the editor does not change it, as it writes no cube map into a .max file; its
// files are refused for an edit with that reason; the view's material has the cube of the six files found in the
// graphics folder, and the material built from the document is that of the built shape. Before, the slot was said not to
// be read
TEST_F(CUTMtledDocMaxCorpus, ACubeMapIsShownAndNotChanged)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "stuff/generique/agents/accessories/ge_mission_snowman.max");
	ASSERT_TRUE(doc);
	const std::vector<TNodeId> cubes = cubeMapMaterials(doc, 1);
	ASSERT_EQ(1u, cubes.size()) << "no NeL Material with a cube map in texture slot 2";
	const CMaterialNode *node = doc->node(cubes[0]);
	const CTextureSlot &slot = node->params().Slots[1];
	const char *faces[NumCubeFaces] = { "spec_box_right.png", "spec_box_left.png", "spec_box_back.png", "spec_box_front.png", "spec_box_top.png", "spec_box_bottom.png" };
	for (uint f = 0; f < NumCubeFaces; ++f)
		EXPECT_TRUE(fromUtf8(slot.CubeFiles[f]).endsWith(QString("\\") + faces[f])) << "face " << f << ": " << slot.CubeFiles[f];
	const std::vector<SProblem> notes = problemsWith(node, "holds the Reflect/Refract cube map");
	ASSERT_EQ(1u, notes.size());
	EXPECT_EQ(SeverityInfo, notes[0].Severity);
	EXPECT_EQ(QString("Texture slot 2 holds the Reflect/Refract cube map 'Map #27', of the bitmaps Up spec_box_top.png, Down spec_box_bottom.png, Left "
	                  "spec_box_left.png, Right spec_box_right.png, Front spec_box_front.png, Back spec_box_back.png. The view draws the cube; the editor does "
	                  "not change it, as it writes no cube map into a .max file."),
	    notes[0].Text);
	EXPECT_FALSE(notes[0].Remedy.isEmpty());
	EXPECT_TRUE(problemsWith(node, "does not read").empty());
	QString why;
	EXPECT_FALSE(doc->canEditParam(cubes[0], CParamKey(textureParam(1), TexFieldCubeFile1), &why));
	EXPECT_TRUE(why.contains("cube maps are not written into .max files")) << why.toStdString();
	NL3D::CMaterial preview;
	ASSERT_TRUE(doc->buildMaterial(cubes[0], TexturesForPreview, preview, &why)) << why.toStdString();
	NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(preview.getTexture(1));
	ASSERT_TRUE(cube) << "the view's material has no cube in stage 1";
	for (uint f = 0; f < NumCubeFaces; ++f)
	{
		const NL3D::CTextureFile *face = dynamic_cast<const NL3D::CTextureFile *>(cube->getTexture((NL3D::CTextureCube::TFace)f));
		ASSERT_TRUE(face) << "face " << f;
		EXPECT_TRUE(QString::fromStdString(face->getFileName()).endsWith(QString("/") + faces[f])) << "face " << f << ": " << face->getFileName();
	}
	uint nel = 0, places = 0;
	checkMaxDocument(doc, nel, places);
	EXPECT_GT(places, 0u);
	session.close(doc);
}

// The Reflect/Refract texmap of the test scene's nel_reflect, made with its default source (Automatic) and no bitmap
// names, is a cube map too: the note names no bitmap on any face, and the load says, as the export does, that the cube the
// modelling program renders from the scene is not exported
TEST(CUTMtledDocMax, ACubeMapWithoutBitmapsIsShownAndItsSourceIsSaid)
{
	CScratchProject project("doc_max_cube_map");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	const std::string copy = project.scratch().dir() + "test_scene.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(copy, std::string(NEL_REPO_SOURCE) + "nel/tools/3d/pipeline_max/test_scene/test_scene.max"));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const std::vector<TNodeId> cubes = cubeMapMaterials(doc, 1);
	ASSERT_EQ(1u, cubes.size()) << "no NeL Material with a cube map in texture slot 2";
	const CMaterialNode *node = doc->node(cubes[0]);
	EXPECT_EQ(QString("nel_reflect"), node->name());
	for (uint f = 0; f < NumCubeFaces; ++f)
		EXPECT_TRUE(node->params().Slots[1].CubeFiles[f].empty()) << "face " << f;
	const std::vector<SProblem> notes = problemsWith(node, "holds the Reflect/Refract cube map");
	ASSERT_EQ(1u, notes.size());
	EXPECT_TRUE(notes[0].Text.startsWith("Texture slot 2 holds the Reflect/Refract cube map 'map_reflect_refract', of the bitmaps Up (no bitmap), Down (no "
	                                     "bitmap), Left (no bitmap), Right (no bitmap), Front (no bitmap), Back (no bitmap). "))
	    << notes[0].Text.toStdString();
	const std::vector<SProblem> source = problemsWith(node, "takes its cube from the scene (source Automatic), which is not exported");
	ASSERT_EQ(1u, source.size());
	EXPECT_EQ(SeverityWarning, source[0].Severity);
	EXPECT_TRUE(problemsWith(node, "does not read").empty());
	session.close(doc);
}

// What the export makes of a node follows its material without a save: an edit that takes a map a water needs leaves the node
// without a shape, and so does the assignment of such a water; a node the load gave no shape gets one from an edit of its
// material and from another material
TEST(CUTMtledDocMax, WhatTheExportMakesOfANodeFollowsItsMaterial)
{
	CScratchProject project("doc_max_export_follows_material");
	const std::string copy = project.scratch().dir() + "test_scene.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(copy, std::string(NEL_REPO_SOURCE) + "nel/tools/3d/pipeline_max/test_scene/test_scene.max"));
	const CParamKey bumpMap(enableSlotParam(4));
	const auto nodeNamed = [](const CDocument *doc, const char *name) {
		for (TSceneNodeId id : doc->sceneNodeIds())
			if (doc->sceneNode(id)->Name == name)
				return id;
		return NoSceneNode;
	};
	QString error;
	{
		CSession session;
		ASSERT_TRUE(project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		const TSceneNodeId pond = nodeNamed(doc, "water_a"), box = nodeNamed(doc, "nel_specular_node");
		ASSERT_NE(NoSceneNode, pond);
		ASSERT_NE(NoSceneNode, box);
		const TNodeId water = doc->sceneNode(pond)->Material;
		const QString pondText = doc->sceneNode(pond)->ExportText, boxText = doc->sceneNode(box)->ExportText;
		ASSERT_TRUE(doc->sceneNode(pond)->Export & ExportShape) << pondText.toStdString();
		ASSERT_TRUE(doc->sceneNode(box)->Export & ExportShape) << boxText.toStdString();
		QList<quint32> told;
		QObject::connect(doc, &CDocument::sceneNodesChanged, [&told](const QList<quint32> &nodes) { told += nodes; });
		const auto noShape = [&](TSceneNodeId id, const char *after) {
			SCOPED_TRACE(after);
			ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
			const SSceneNode *n = doc->sceneNode(id);
			EXPECT_TRUE(n->Export & ExportNoShape) << n->ExportText.toStdString();
			EXPECT_FALSE(n->Export & ExportShape) << n->ExportText.toStdString();
			EXPECT_TRUE(n->ExportText.contains("no shape")) << n->ExportText.toStdString();
			EXPECT_TRUE(told.contains(id));
			told.clear();
		};
		const auto asLoaded = [&](TSceneNodeId id, const QString &text, const char *after) {
			SCOPED_TRACE(after);
			ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
			const SSceneNode *n = doc->sceneNode(id);
			EXPECT_FALSE(n->Export & ExportNoShape) << n->ExportText.toStdString();
			EXPECT_TRUE(n->Export & ExportShape) << n->ExportText.toStdString();
			EXPECT_EQ(text.toStdString(), n->ExportText.toStdString());
			ASSERT_EQ(1u, n->Shapes.size());
			EXPECT_TRUE(doc->shapes()[n->Shapes[0]].Shape != nullptr) << doc->shapes()[n->Shapes[0]].SkipReason.toStdString();
			told.clear();
		};
		ASSERT_TRUE(doc->setParam(water, bumpMap, CParamValue::fromBool(false), 0, &error)) << error.toStdString();
		noShape(pond, "the bump map of the water switched off");
		ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, box), water, -1, &error)) << error.toStdString();
		noShape(box, "the water without a bump map assigned");
		// the material of the box is one its last shape did not read: the edit reaches it all the same
		ASSERT_TRUE(doc->setParam(water, bumpMap, CParamValue::fromBool(true), 0, &error)) << error.toStdString();
		asLoaded(pond, pondText, "the bump map of the water switched on");
		asLoaded(box, boxText, "the bump map of the water of the box switched on");
		EXPECT_EQ(QString("water"), doc->shapes()[doc->sceneNode(box)->Shapes[0]].ClassName);
		doc->undoStack()->undo();
		noShape(box, "the undo of the bump map");
		doc->undoStack()->undo();
		asLoaded(box, boxText, "the undo of the assignment");
		EXPECT_TRUE(doc->sceneNode(pond)->Export & ExportNoShape) << "the water has no bump map still";
		// saved so: the next load gives the pond no shape
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		session.close(doc);
	}
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const TSceneNodeId pond = nodeNamed(doc, "water_a"), box = nodeNamed(doc, "nel_specular_node");
	ASSERT_NE(NoSceneNode, pond);
	ASSERT_NE(NoSceneNode, box);
	ASSERT_TRUE(doc->sceneNode(pond)->Export & ExportNoShape) << doc->sceneNode(pond)->ExportText.toStdString();
	ASSERT_TRUE(doc->sceneNode(pond)->Shapes.empty());
	const size_t shapes = doc->shapes().size();
	const TNodeId water = doc->sceneNode(pond)->Material;
	ASSERT_TRUE(doc->assignMaterial(std::vector<TSceneNodeId>(1, pond), doc->sceneNode(box)->Material, -1, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNode(pond)->Export & ExportShape) << doc->sceneNode(pond)->ExportText.toStdString();
	ASSERT_EQ(1u, doc->sceneNode(pond)->Shapes.size());
	EXPECT_EQ((int)shapes, doc->sceneNode(pond)->Shapes[0]);
	ASSERT_EQ(shapes + 1, doc->shapes().size());
	EXPECT_NE(QString("water"), doc->shapes()[shapes].ClassName);
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNode(pond)->Export & ExportNoShape) << doc->sceneNode(pond)->ExportText.toStdString();
	ASSERT_TRUE(doc->setParam(water, bumpMap, CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->sceneNode(pond)->Export & ExportShape) << doc->sceneNode(pond)->ExportText.toStdString();
	ASSERT_EQ(shapes + 1, doc->shapes().size());
	EXPECT_EQ(QString("water"), doc->shapes()[shapes].ClassName);
	session.close(doc);
}

// What the evaluation of a mesh leaves out, which the exporter tells on its standard error only, is said by the node
// (what the export makes of it, in the Scene panel) and in the load messages: a modifier it does not evaluate, a
// spline it does not turn into a mesh
TEST_F(CUTMtledDocMaxCorpus, WhatTheEvaluationLeavesOutIsSaid)
{
	CSession session;
	ASSERT_TRUE(init(session));
	const struct
	{
		const char *File;
		const char *Node;
		const char *Words;
	} cases[] = { { "stuff/fyros/agents/actors/male/animation/anims/fy_hom_co_a1m_tournegauche.max", nullptr, "without its Edit Spline modifier, which the editor does not evaluate" },
		{ "stuff/fyros/agents/actors/male/animation/anims/fy_hom_ad_idle_attente1.max", "Circle01", "the editor does not evaluate its Circle spline" } };
	for (const auto &c : cases)
	{
		SCOPED_TRACE(c.File);
		CDocument *doc = open(session, c.File);
		ASSERT_TRUE(doc);
		uint nodes = 0;
		const std::vector<TSceneNodeId> ids = doc->sceneNodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
		{
			const SSceneNode *node = doc->sceneNode(ids[i]);
			if (node->ExportText.contains(c.Words) && (!c.Node || node->Name == c.Node))
				++nodes;
			// (never by the id of a class)
			EXPECT_FALSE(node->ExportText.contains("(0x")) << toUtf8(node->ExportText);
		}
		EXPECT_GT(nodes, 0u);
		uint messages = 0;
		for (const SProblem &p : doc->messages())
		{
			messages += p.Text.contains(c.Words) ? 1 : 0;
			EXPECT_FALSE(p.Text.contains("(0x")) << toUtf8(p.Text);
		}
		EXPECT_GT(messages, 0u);
		session.close(doc);
	}
}

// A node whose object is a Boolean, whose mesh the file does not store: the view does not draw it, and the load, with the
// geometry the export writes no shape of as the window loads, says it once with the remedy: an error of a node of the
// shape export, and of a collision mesh (the node flagged so in a copy of the file) why the view does not draw it
TEST_F(CUTMtledDocMaxCorpus, ABooleanObjectIsAnErrorOfItsNodeWithTheRemedy)
{
	const std::string flag = m_Graphics + "interfaces/r2_wk/road_flag.max";
	QTemporaryDir dir;
	ASSERT_TRUE(dir.isValid());
	const std::string collision = dir.filePath("road_flag_collision.max").toStdString();
	{
		using PIPELINE::MAX::BUILTIN::CNodeImpl;
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(flag, err)) << err;
		CNodeImpl *box = nullptr;
		PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
		for (uint32 i = 0; i < container->storageObjectCount() && !box; ++i)
			box = dynamic_cast<CNodeImpl *>(container->getByStorageIndex(i));
		ASSERT_TRUE(box);
		NODEPROPS::CMaxNodeProps props(box);
		ASSERT_TRUE(props.set(NLSCENEPROPS::Collision, NLSCENEPROPS::CPropValue::fromBool(true), err)) << err;
		ASSERT_TRUE(file.saveCopy(collision, err)) << err;
	}
	CSession session;
	ASSERT_TRUE(init(session));
	SDocumentOptions options;
	options.AllGeometryNodes = true;
	session.setOptions(options);
	const struct
	{
		std::string File;
		const char *Node;
		TSeverity Severity;
		const char *Head;
		const char *Counts;
		const char *Tail;
	} cases[] = { { flag, "Box01", SeverityError, "Node 'Box01' gives no shape", "24 vertices and 44 faces", "The export fails on it." },
		{ collision, "Box01", SeverityInfo, "Node 'Box01', which the export writes no shape of, is not drawn when View > Show shows its kind",
		    "24 vertices and 44 faces", "The collision export fails on it." } };
	for (const auto &c : cases)
	{
		SCOPED_TRACE(c.File);
		CDocument *doc = session.open(QString::fromStdString(c.File), OpenBlocking);
		ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
		for (const SDocShape &shape : doc->shapes())
			EXPECT_NE(QString(c.Node), shape.Name);
		std::vector<SProblem> said;
		for (const SProblem &message : doc->messages())
			if (message.Node == c.Node && message.Text.contains("Boolean"))
				said.push_back(message);
		ASSERT_EQ(1u, said.size());
		EXPECT_EQ(c.Severity, said[0].Severity);
		// (the class by its name, without the id the tools' own lines have)
		EXPECT_EQ(QString("%1: its object is a Boolean compound object: the file stores its operands and its "
		                  "operation, not the mesh they give, and the export does not make that mesh. Collapse the object to an Editable Mesh; the Edit "
		                  "Mesh modifier on it was made when the object had %2, and its edits land on other vertices and faces when the object has other "
		                  "counts: check the mesh before collapsing it. %3")
		              .arg(c.Head, c.Counts, c.Tail)
		              .toStdString(),
		    said[0].Text.toStdString());
		// the Export line of a node of the shape export: the object by its name in a few words, the remedy behind it
		const SSceneNode *node = nullptr;
		for (TSceneNodeId id : doc->sceneNodeIds())
			node = doc->sceneNode(id)->Name == c.Node ? doc->sceneNode(id) : node;
		ASSERT_TRUE(node);
		if (c.Severity == SeverityError)
		{
			EXPECT_NE(0u, node->Export & ExportNoShape);
			EXPECT_TRUE(node->ExportLabel.startsWith("no shape: its Boolean object is not evaluated")) << toUtf8(node->ExportLabel);
			EXPECT_TRUE(node->ExportText.startsWith("no shape: its object is a Boolean compound object: the file stores its operands")) << toUtf8(node->ExportText);
			EXPECT_TRUE(node->ExportText.contains("Collapse the object to an Editable Mesh")) << toUtf8(node->ExportText);
			EXPECT_FALSE(node->ExportText.contains("the editor does not evaluate")) << toUtf8(node->ExportText);
		}
		EXPECT_FALSE(node->ExportText.contains("(0x")) << toUtf8(node->ExportText);
		session.close(doc);
	}
}

// A node whose shape has no vertex (an open spline converts to an empty mesh) says so in what the export makes of
// it, which the Scene panel shows; a spline that gives a surface does not
TEST_F(CUTMtledDocMaxCorpus, AShapeWithoutAVertexIsSaid)
{
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "stuff/fyros/agents/actors/male/animation/anims/fy_hom_co_fu_engarde.max");
	ASSERT_TRUE(doc);
	uint empty = 0, full = 0;
	const std::vector<TSceneNodeId> ids = doc->sceneNodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const SSceneNode *node = doc->sceneNode(ids[i]);
		if (node->Name == "Line04" || node->Name == "Line05" || node->Name == "Line06")
		{
			EXPECT_TRUE(node->ExportText.contains("without a vertex: an open spline gives no surface")) << node->ExportText.toStdString();
			++empty;
		}
		else if (node->Name == "Line01")
		{
			EXPECT_FALSE(node->ExportText.contains("without a vertex")) << node->ExportText.toStdString();
			++full;
		}
	}
	EXPECT_EQ(3u, empty);
	EXPECT_EQ(1u, full);
	session.close(doc);
}

TEST_F(CUTMtledDocMaxCorpus, WaterShapesFromTheParameters)
{
	// the shape the view shows for a water, made from the parameters, is the shape process's water
	// shape byte for byte while the parameters are as loaded; an edit reaches it
	const char *files[] = { "landscape/water/meshes/lacustre/r2_lacustre/water_r2_lacustre.max", CORPUS_WATERFALL };
	uint waters = 0;
	for (const char *file : files)
	{
		SCOPED_TRACE(file);
		CSession session;
		ASSERT_TRUE(init(session));
		CDocument *doc = open(session, file);
		ASSERT_TRUE(doc);
		for (size_t s = 0; s < doc->shapes().size(); ++s)
		{
			if (doc->shapes()[s].ClassName != "water")
				continue;
			SCOPED_TRACE(doc->shapes()[s].Name.toStdString());
			const TNodeId material = doc->waterMaterial((int)s);
			ASSERT_NE(NoNode, material);
			NLMISC::CSmartPtr<NL3D::IShape> rebuilt;
			QString error;
			ASSERT_TRUE(doc->buildWaterShape((int)s, TexturesAsExported, rebuilt, &error)) << error.toStdString();
			EXPECT_TRUE(shapeBytes(rebuilt) == shapeBytes(doc->shapes()[s].Shape)) << "the water shape differs from the shape process's";
			++waters;
		}
		// an edit of the scale of the bump map, and a required map switched off
		for (size_t s = 0; s < doc->shapes().size(); ++s)
		{
			const TNodeId material = doc->waterMaterial((int)s);
			if (material == NoNode)
				continue;
			ASSERT_TRUE(doc->setParam(material, CParamKey(P_fBumpUScale), CParamValue::fromFloat(0.25f)));
			NLMISC::CSmartPtr<NL3D::IShape> edited;
			ASSERT_TRUE(doc->buildWaterShape((int)s, TexturesAsExported, edited));
			NL3D::CWaterShape *water = dynamic_cast<NL3D::CWaterShape *>((NL3D::IShape *)edited);
			ASSERT_TRUE(water);
			EXPECT_FLOAT_EQ(0.25f, water->getHeightMapScale(1).x);
			ASSERT_TRUE(doc->setParam(material, CParamKey(enableSlotParam(4)), CParamValue::fromBool(false)));
			QString error;
			EXPECT_FALSE(doc->buildWaterShape((int)s, TexturesAsExported, edited, &error));
			EXPECT_TRUE(error.contains("slot 5")) << error.toStdString();
			doc->undoStack()->undo();
			doc->undoStack()->undo();
			break;
		}
	}
	EXPECT_GE(waters, 9u);
}

TEST_F(CUTMtledDocMaxCorpus, TheColorMapOfAWaterStaysWithTheSwitchOfItsSlotOff)
{
	// the export builds the colour map of a water from the map of its texture slot 7 whether the switch of the slot is on
	// or off: the shape the view shows for a water with a colour map, made from the parameters with that switch off, is
	// still the shape process's water shape byte for byte
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, "landscape/water/meshes/lacustre/watertrykerwhole.max");
	ASSERT_TRUE(doc);
	uint checked = 0;
	for (size_t s = 0; s < doc->shapes().size(); ++s)
	{
		NL3D::CWaterShape *built = dynamic_cast<NL3D::CWaterShape *>((NL3D::IShape *)doc->shapes()[s].Shape);
		if (!built || !built->getColorMap())
			continue;
		SCOPED_TRACE(doc->shapes()[s].Name.toStdString());
		const TNodeId material = doc->waterMaterial((int)s);
		ASSERT_NE(NoNode, material);
		ASSERT_TRUE(doc->setParam(material, CParamKey(enableSlotParam(6)), CParamValue::fromBool(false)));
		NLMISC::CSmartPtr<NL3D::IShape> edited;
		QString error;
		ASSERT_TRUE(doc->buildWaterShape((int)s, TexturesAsExported, edited, &error)) << error.toStdString();
		EXPECT_TRUE(shapeBytes(edited) == shapeBytes(doc->shapes()[s].Shape)) << "the switch of the texture slot 7 changes the water shape";
		doc->undoStack()->undo();
		++checked;
	}
	EXPECT_GE(checked, 9u);
	session.close(doc);
}

// ---------------------------------------------------------------------------------------------
// Loads in the background: a deliberately slow load (a hook that holds the load, while it holds the
// shared build, until the test lets it go on)

namespace {

class CSlowLoad
{
public:
	CSlowLoad()
	{
		s_Entered = 0;
		s_Release = false;
		CMaxBackend::setLoadHookForTests(&CSlowLoad::hook);
	}
	~CSlowLoad()
	{
		release();
		CMaxBackend::setLoadHookForTests(nullptr);
	}
	/// Waits, turning the event loop (the probe and the start of the load come from it), until loads
	/// have reached the hook.
	bool waitEntered(int count, int msecs = 60000)
	{
		return waitFor([count]() {
			std::lock_guard<std::mutex> lock(s_Mutex);
			return s_Entered >= count;
		},
		    msecs);
	}
	int entered() const
	{
		std::lock_guard<std::mutex> lock(s_Mutex);
		return s_Entered;
	}
	void release()
	{
		{
			std::lock_guard<std::mutex> lock(s_Mutex);
			s_Release = true;
		}
		s_Condition.notify_all();
	}

private:
	static void hook()
	{
		std::unique_lock<std::mutex> lock(s_Mutex);
		++s_Entered;
		s_Condition.notify_all();
		s_Condition.wait(lock, [] { return s_Release; });
	}
	static std::mutex s_Mutex;
	static std::condition_variable s_Condition;
	static int s_Entered;
	static bool s_Release;
};
std::mutex CSlowLoad::s_Mutex;
std::condition_variable CSlowLoad::s_Condition;
int CSlowLoad::s_Entered = 0;
bool CSlowLoad::s_Release = false;

/// A copy of the street sample in the project
std::string streetCopy(const CScratchProject &project, const std::string &name)
{
	return project.write("props/" + name, fileText(s_Street));
}

} // namespace

TEST(CUTMtledDocMax, ALoadInTheBackgroundDoesNotStopTheWindow)
{
	CScratchProject project("doc_max_background");
	const std::string a = streetCopy(project, "a.max");
	const std::string b = streetCopy(project, "b.max");
	const std::string c = streetCopy(project, "c.max");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	ASSERT_TRUE(session.backgroundLoads());
	// one model open before
	CDocument *loaded = session.open(QString::fromStdString(c), OpenBlocking);
	ASSERT_TRUE(loaded && loaded->isLoaded());
	CMaxBackend *loadedBackend = dynamic_cast<CMaxBackend *>(loaded->backend());
	ASSERT_TRUE(loadedBackend);

	CSlowLoad slow;
	CDocument *doc = session.open(QString::fromStdString(a), OpenAsync);
	ASSERT_TRUE(doc);
	ASSERT_TRUE(slow.waitEntered(1));
	EXPECT_TRUE(doc->isLoading());
	// the event loop turns while the load holds the shared build
	int ticks = 0;
	QTimer timer;
	QObject::connect(&timer, &QTimer::timeout, [&ticks]() { ++ticks; });
	timer.start(5);
	EXPECT_TRUE(waitFor([&ticks]() { return ticks >= 5; }, 30000));
	timer.stop();
	// the same model asked again is the same load; a revert of it waits for its end
	EXPECT_EQ(doc, session.open(QString::fromStdString(a), OpenAsync));
	QString error;
	EXPECT_FALSE(doc->startRevert(&error));
	EXPECT_TRUE(error.contains("still loading")) << error.toStdString();
	// a second model opened meanwhile is queued: its load waits for the shared build in its own thread
	CDocument *second = session.open(QString::fromStdString(b), OpenAsync);
	ASSERT_TRUE(second);
	EXPECT_FALSE(waitFor([second]() { return second->isLoaded(); }, 300));
	EXPECT_TRUE(second->isLoading());
	EXPECT_EQ(1, slow.entered());
	// what the window would do with the shared build meanwhile does not wait: a save of the open model
	EXPECT_FALSE(loadedBackend->save(*loaded, error));
	EXPECT_TRUE(error.contains("another file is loading in the background, or the lightmap preview is reading the scene")) << error.toStdString();
	// the load goes on: both models open, one after the other
	slow.release();
	EXPECT_TRUE(waitFor([doc, second]() { return doc->isLoaded() && second->isLoaded(); }, 60000));
	EXPECT_EQ(2, slow.entered());
}

TEST_F(CUTMtledDocMaxCorpus, AnEditDuringALoadIsBuiltAfterIt)
{
	// a .max of the graphics checkout with NeL materials is open; another model loads, slowly: an edit
	// that builds shapes again is taken at once, and its shapes are built when the load ends
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *doc = open(session, CORPUS_STATIC_MESH);
	ASSERT_TRUE(doc);
	TNodeId id = NoNode;
	int shape = -1;
	for (size_t i = 0; i < doc->topLevel().size() && id == NoNode; ++i)
	{
		const TNodeId candidate = doc->topLevel()[i];
		const std::vector<int> using_ = doc->shapesUsing(candidate);
		if (doc->node(candidate)->kind() == NodeNel && !using_.empty() && doc->canEditParam(candidate, CParamKey(P_bColorVertex)))
		{
			id = candidate;
			shape = using_[0];
		}
	}
	ASSERT_NE(NoNode, id) << "no NeL material whose vertex colour flag can be edited";
	const uint32 revision = doc->shapes()[shape].Revision;
	CScratchProject project("doc_max_corpus_queue");
	const std::string other = project.write("props/street.max", fileText(s_Street));

	CSlowLoad slow;
	CDocument *loading = session.open(QString::fromStdString(other), OpenAsync);
	ASSERT_TRUE(loading);
	ASSERT_TRUE(slow.waitEntered(1));
	const int steps = doc->undoStack()->count();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bColorVertex), CParamValue::fromBool(!doc->node(id)->params().bColorVertex)));
	EXPECT_EQ(steps + 1, doc->undoStack()->count());
	QString error;
	EXPECT_FALSE(doc->flushRebuild(&error));
	EXPECT_TRUE(doc->rebuildQueued()) << error.toStdString();
	EXPECT_EQ(revision, doc->shapes()[shape].Revision);
	slow.release();
	EXPECT_TRUE(waitFor([loading]() { return loading->isLoaded(); }, 60000));
	EXPECT_TRUE(waitFor([doc, shape, revision]() { return !doc->rebuildPending() && doc->shapes()[shape].Revision > revision; }, 60000));
	EXPECT_FALSE(doc->rebuildQueued());
	EXPECT_TRUE(doc->shapes()[shape].Shape);
}

TEST(CUTMtledDocMax, ClosingDuringALoadInTheBackground)
{
	CScratchProject project("doc_max_background_close");
	const std::string a = streetCopy(project, "a.max");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CSlowLoad slow;
	CDocument *doc = session.open(QString::fromStdString(a), OpenAsync);
	ASSERT_TRUE(doc);
	ASSERT_TRUE(slow.waitEntered(1));
	QPointer<CDocument> guarded(doc);
	int told = 0;
	QObject::connect(doc, &CDocument::loaded, [&told]() { ++told; });
	QObject::connect(doc, &CDocument::loadFailed, [&told](const QString &) { ++told; });
	int closed = 0;
	QObject::connect(&session, &CSession::documentClosed, [&closed](CDocument *) { ++closed; });
	// the close does not wait for the load: the document leaves the session at once and goes when its load ends
	session.close(doc);
	EXPECT_EQ(closed, 1);
	EXPECT_TRUE(session.documents().empty());
	EXPECT_EQ(session.document(QString::fromStdString(a)), (CDocument *)nullptr);
	EXPECT_EQ(session.closingCount(), 1u);
	EXPECT_TRUE(guarded);
	EXPECT_TRUE(guarded->isClosed());
	// the session may take another project meanwhile: the load keeps the one it started with
	CScratchProject other("doc_max_background_close_other");
	ASSERT_TRUE(other.initSession(session));
	EXPECT_EQ(session.graphics(), QString::fromStdString(other.graphics()));
	// the same file opens again as another document, which waits for the shared build the first load holds
	ASSERT_TRUE(project.initSession(session));
	CDocument *again = session.open(QString::fromStdString(a), OpenAsync);
	ASSERT_TRUE(again);
	EXPECT_NE(again, doc);
	slow.release();
	EXPECT_TRUE(waitFor([&guarded]() { return !guarded; }, 60000));
	EXPECT_EQ(session.closingCount(), 0u);
	EXPECT_EQ(told, 0) << "a closed document tells nothing of its load";
	EXPECT_TRUE(waitFor([again]() { return again->isLoaded(); }, 60000));
	EXPECT_EQ(session.documents().size(), 1u);
}

TEST(CUTMtledDocMax, TheSessionGoesWhileAClosedDocumentLoads)
{
	CScratchProject project("doc_max_background_close_end");
	const std::string a = streetCopy(project, "a.max");
	std::unique_ptr<CSession> session(new CSession());
	ASSERT_TRUE(project.initSession(*session));
	CSlowLoad slow;
	CDocument *doc = session->open(QString::fromStdString(a), OpenAsync);
	ASSERT_TRUE(doc);
	ASSERT_TRUE(slow.waitEntered(1));
	session->close(doc);
	ASSERT_EQ(session->closingCount(), 1u);
	// the session waits for the load of the closed document as it goes: the hook is let go a while after that
	// began, and the session is gone no sooner
	std::atomic<bool> going(false);
	std::thread releaser([&going, &slow]() {
		while (!going)
			std::this_thread::yield();
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		slow.release();
	});
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	going = true;
	session.reset();
	const long long waited = (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	releaser.join();
	EXPECT_GE(waited, 250) << "the session went before the load of the closed document ended";
	// the end of the load, posted to the session that went, is not delivered
	EXPECT_FALSE(waitFor([]() { return false; }, 100));
}

TEST(CUTMtledDocMax, ARevertLoadsInTheBackground)
{
	CScratchProject project("doc_max_revert");
	const std::string a = streetCopy(project, "a.max");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(a), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded());
	IBackend *before = doc->backend();
	const size_t shapes = doc->shapes().size();
	ASSERT_GT(shapes, 0u);
	QStringList stages;
	QObject::connect(doc, &CDocument::loadStage, [&stages](const QString &what) { stages << what; });
	int reverted = 0;
	QObject::connect(doc, &CDocument::reverted, [&reverted]() { ++reverted; });

	CSlowLoad slow;
	QString error;
	ASSERT_TRUE(doc->startRevert(&error)) << error.toStdString();
	ASSERT_TRUE(slow.waitEntered(1));
	// the last load stays shown, read-only, with its backend, while the new one reads in its thread
	EXPECT_TRUE(doc->reloading());
	EXPECT_TRUE(doc->isLoading());
	EXPECT_FALSE(stages.isEmpty());
	EXPECT_EQ(shapes, doc->shapes().size());
	EXPECT_EQ(before, doc->backend());
	EXPECT_FALSE(doc->canEdit(doc->topLevel().empty() ? 1 : doc->topLevel()[0], &error));
	EXPECT_TRUE(error.contains("being loaded again")) << error.toStdString();
	EXPECT_EQ(SaveUnavailable, doc->save(SaveIfUnchangedOnDisk, &error));
	EXPECT_FALSE(doc->startRevert(&error));
	slow.release();
	ASSERT_TRUE(waitFor([&reverted]() { return reverted > 0; }, 60000));
	EXPECT_EQ(1, reverted);
	EXPECT_TRUE(doc->isLoaded());
	EXPECT_FALSE(doc->reloading());
	EXPECT_NE(before, doc->backend());
	EXPECT_EQ(shapes, doc->shapes().size());
	EXPECT_EQ(0, doc->undoStack()->count());

	// a file that does not load any more: as an open that fails, its content goes
	QFile file(QString::fromStdString(a));
	ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
	file.write("not a scene");
	file.close();
	QString failure;
	QObject::connect(doc, &CDocument::loadFailed, [&failure](const QString &message) { failure = message; });
	ASSERT_TRUE(doc->startRevert(&error)) << error.toStdString();
	ASSERT_TRUE(waitFor([doc]() { return !doc->isLoading(); }, 60000));
	EXPECT_EQ(LoadFailed, doc->loadState());
	EXPECT_FALSE(failure.isEmpty());
	EXPECT_TRUE(doc->shapes().empty());
	EXPECT_TRUE(doc->nodeIds().empty());
	EXPECT_FALSE(doc->reloading());
}

// A copy of the file of the probe P_keyed_default (saved with the time slider at frame 50) whose stored time says frame 25, where
// its controllers with keys hold the values of frame 50 and none of frame 25: the document opens, the boxes without keys have their
// shapes, and each box with keys gives none and is not placed, which one error says, naming it, its controller and the frame
namespace {

/// A copy of a scene file of the repository, under the project's graphics folder as rel, whose stored time says the given
/// ticks instead of those it has (the leaf 0x0070 of the time configuration of the Config stream, which the file has once).
/// With unordered its keys are not in the order of their times, and no value of them is read but the one the file stores
void copyAtTime(const CScratchProject &project, const std::string &source, sint32 storedTicks, sint32 ticks, const std::string &rel, std::string &copy,
    bool unordered = false)
{
	PIPELINE::MAX::CMaxDocument file;
	std::string err;
	ASSERT_TRUE(file.load(std::string(NEL_REPO_SOURCE) + source, err, false)) << err;
	if (unordered)
		EXPECT_GT(PIPELINE_TEST::unorderKeys(file.scene()), 0u);
	ASSERT_TRUE(file.stream("Config"));
	std::vector<uint8> config = *file.stream("Config");
	const uint8 leaf[] = { 0x70, 0x00, 0x0a, 0x00, 0x00, 0x00, (uint8)(storedTicks & 0xff), (uint8)((storedTicks >> 8) & 0xff),
		(uint8)((storedTicks >> 16) & 0xff), (uint8)((storedTicks >> 24) & 0xff) };
	std::vector<size_t> found;
	for (size_t i = 0; i + sizeof(leaf) <= config.size(); ++i)
		if (memcmp(&config[i], leaf, sizeof(leaf)) == 0)
			found.push_back(i);
	ASSERT_EQ(1u, found.size());
	for (uint b = 0; b < 4; ++b)
		config[found[0] + 6 + b] = (uint8)((ticks >> (8 * b)) & 0xff);
	copy = project.write(rel, std::string());
	PIPELINE::MAX::CMaxDocument::SSaveOptions options;
	options.ReplaceStreams.push_back(PIPELINE::MAX::CMaxDocument::TStream("Config", config));
	ASSERT_TRUE(file.saveCopy(copy, err, options)) << err;
}

} // namespace

TEST(CUTMtledDocMax, AValueNotReadAtTheTimeOfTheFileLeavesItsNodeOut)
{
	CScratchProject project("doc_max_file_time");
	// frame 50 is 8000 ticks, frame 25 4000
	std::string copy;
	copyAtTime(project, "nel/tools/3d/pipeline_max/test_scene/keyed_default_50.max", 8000, 4000, "max/keyed_default_25.max", copy, true);
	ASSERT_FALSE(copy.empty());

	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	EXPECT_EQ("frame 25", doc->timeText().toStdString());
	std::set<std::string> withShape;
	for (const SDocShape &shape : doc->shapes())
		withShape.insert(shape.Name.toStdString());
	EXPECT_EQ(1u, withShape.count("K1_prekey"));
	EXPECT_EQ(1u, withShape.count("K5_nokeys"));
	for (const char *keyed : { "K2_twokeys", "K3_key100", "K4_editoff" })
	{
		EXPECT_EQ(0u, withShape.count(keyed)) << keyed;
		// one error, which names the node once and says both what the shape and what the place of the node miss (its transform
		// is the value)
		uint said = 0;
		for (const SProblem &message : doc->messages())
			if (message.Severity == SeverityError && message.Node == QString::fromUtf8(keyed) && message.Text.contains("has no value at frame 25 that the tools read"))
			{
				++said;
				EXPECT_TRUE(message.Text.startsWith(QString("Node '%1' gives no shape, and the view does not place it: ").arg(keyed))) << message.Text.toStdString();
				EXPECT_FALSE(message.Text.contains(QString("node '%1'").arg(keyed))) << message.Text.toStdString();
			}
		EXPECT_EQ(1u, said) << keyed;
	}
	bool note = false;
	for (const SProblem &message : doc->messages())
		note = note || message.Text.startsWith("The file was saved with the time slider at frame 25:");
	EXPECT_TRUE(note);
}

// A copy of the test scene whose stored time says frame 25 and whose keys are not evaluated: the NeL Material nel_keyed, whose
// shader type a Bezier Float controller drives, is not read, takes no edit, and says why; and so is the skeleton. The Export
// texture matrix of nel_onoff, driven by an On/Off controller with a key at frame 10, has the state of its toggles there
TEST(CUTMtledDocMax, AMaterialNotReadAtTheTimeOfTheFileIsNotShown)
{
	CScratchProject project("doc_max_file_time_material");
	std::string copy;
	copyAtTime(project, "nel/tools/3d/pipeline_max/test_scene/test_scene.max", 0, 4000, "max/test_scene_25.max", copy, true);
	ASSERT_FALSE(copy.empty());
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const CMaterialNode *keyed = nullptr, *onOff = nullptr;
	for (TNodeId id : doc->nodeIds())
	{
		if (doc->node(id)->name() == "nel_keyed")
			keyed = doc->node(id);
		if (doc->node(id)->name() == "nel_onoff")
			onOff = doc->node(id);
	}
	ASSERT_TRUE(keyed && onOff);
	EXPECT_NE(NodeUnsupported, onOff->kind()) << onOff->readOnlyReason().toStdString();
	EXPECT_EQ(NodeUnsupported, keyed->kind());
	// (the value is named as one of the parameter of the material, not of a node)
	EXPECT_TRUE(keyed->readOnlyReason().startsWith("The material is not read at the time the file was saved at: the parameter 'iShader' of "
	                                               "the material 'nel_keyed': its Bezier Float controller"))
	    << keyed->readOnlyReason().toStdString();
	bool said = false;
	for (const SProblem &problem : keyed->problems())
		said = said || (problem.Severity == SeverityError && problem.Text.contains("has no value at frame 25 that the tools read"));
	EXPECT_TRUE(said);
	// its node gives no shape, which its error says of the parameter of the material
	for (const SDocShape &shape : doc->shapes())
		EXPECT_NE("nel_keyed_node", shape.Name.toStdString());
	bool nodeSaid = false;
	for (const SProblem &message : doc->messages())
		nodeSaid = nodeSaid
		    || (message.Node == "nel_keyed_node" && message.Text.startsWith("Node 'nel_keyed_node' gives no shape: ")
		        && message.Text.contains("(the parameter 'iShader' of the material 'nel_keyed': its Bezier Float controller"));
	EXPECT_TRUE(nodeSaid);
	// the skeleton (Bip01, whose spine and head have TCB Rotation keys, which are not evaluated at frame 25) is not read, which
	// is said as such, and not as a file without Bip01
	uint skeleton = 0, noRoot = 0;
	for (const SProblem &message : doc->messages())
	{
		if (message.Severity == SeverityError && message.Text.startsWith("The skeleton is not read at the time the file was saved at, and the view shows none: "))
			++skeleton;
		if (message.Text.contains("has no node named Bip01"))
			++noRoot;
	}
	EXPECT_EQ(1u, skeleton);
	EXPECT_EQ(0u, noRoot);
}

// The instance group export places the instances at tick 0, whatever the time the file was saved at, as the export plugin
// places them: in a copy of the file of the probe P_keyed_default (saved at frame 50) whose box K2_twokeys is an instance of a
// group with another shape, the marker of the instance is where the box is at frame 0 (x 1), and its shape where it is at
// frame 50 (x 2)
TEST(CUTMtledDocMax, TheInstanceMarkerOfAFileSavedAwayFromTick0IsAtTick0)
{
	CScratchProject project("doc_max_instance_tick0");
	PIPELINE::MAX::CMaxDocument file;
	std::string err;
	ASSERT_TRUE(file.load(std::string(NEL_REPO_SOURCE) + "nel/tools/3d/pipeline_max/test_scene/keyed_default_50.max", err, false)) << err;
	PIPELINE::MAX::BUILTIN::CNodeImpl *box = nullptr;
	PIPELINE::MAX::CSceneClassContainer *container = file.scene()->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(container->getByStorageIndex(i));
		if (node && ucstring(node->userName()).toUtf8() == "K2_twokeys")
			box = node;
	}
	ASSERT_TRUE(box);
	NODEPROPS::CMaxNodeProps props(box);
	ASSERT_TRUE(props.set(NLSCENEPROPS::InstanceGroup, NLSCENEPROPS::CPropValue::fromString("tick0_group"), err)) << err;
	ASSERT_TRUE(props.set(NLSCENEPROPS::InstanceShape, NLSCENEPROPS::CPropValue::fromString("other_shape.shape"), err)) << err;
	const std::string copy = project.write("max/keyed_instance_50.max", std::string());
	ASSERT_TRUE(file.saveCopy(copy, err)) << err;

	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	EXPECT_EQ("frame 50", doc->timeText().toStdString());
	const CMaxBackend *backend = dynamic_cast<const CMaxBackend *>(doc->backend());
	ASSERT_TRUE(backend);
	TSceneNodeId id = NoSceneNode;
	for (TSceneNodeId n : doc->sceneNodeIds())
		if (doc->sceneNode(n)->Name == "K2_twokeys")
			id = n;
	ASSERT_NE(NoSceneNode, id);
	EXPECT_TRUE(doc->sceneNode(id)->Helpers & SceneHelperInstance);
	uint markers = 0;
	for (const SSceneHelper &helper : backend->sceneHelpers())
	{
		if (helper.Kind != SceneHelperInstance || helper.Node != (uint32)id)
			continue;
		++markers;
		EXPECT_EQ(NLMISC::CVector(1.f, 0.f, 0.f), helper.Position) << "the place at frame 0";
	}
	EXPECT_EQ(1u, markers);
	bool shape = false;
	for (const SDocShape &s : doc->shapes())
		if (s.Name == "K2_twokeys")
		{
			shape = true;
			EXPECT_EQ(NLMISC::CVector(2.f, 0.f, 0.f), s.WorldMatrix.getPos()) << "the place at frame 50";
		}
	EXPECT_TRUE(shape);
	session.close(doc);
}

// A file saved at another frame shown at frame 0 (CDocument::setReadAtFrame0): the copy of the probe's file whose stored time
// says frame 25 shows the boxes with keys at their keys of frame 0, says so, and its export plan runs the tools that
// read the scene at a time with --frame 0 (not the animation nor the skeleton weight template); at the frame it was saved
// at, before and again after, they are where their keys have them there (K2_twokeys 5/32 of the way from x 1 to 3)
TEST(CUTMtledDocMax, AFileSavedAtAnotherFrameIsShownAtFrame0)
{
	CScratchProject project("doc_max_frame0");
	std::string copy;
	copyAtTime(project, "nel/tools/3d/pipeline_max/test_scene/keyed_default_50.max", 8000, 4000, "max/keyed_default_25.max", copy);
	ASSERT_FALSE(copy.empty());
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	const auto shapesOf = [doc]() {
		std::set<std::string> names;
		for (const SDocShape &shape : doc->shapes())
			names.insert(shape.Name.toStdString());
		return names;
	};
	const auto placeOfK2 = [doc]() {
		for (const SDocShape &shape : doc->shapes())
			if (shape.Name == "K2_twokeys")
				return shape.WorldMatrix.getPos().x;
		return -1.f;
	};
	static const char *const boxes[] = { "K1_prekey", "K2_twokeys", "K3_key100", "K4_editoff", "K5_nokeys" };
	EXPECT_EQ(1.3125f, placeOfK2());
	EXPECT_FALSE(doc->shownAtFrame0());
	EXPECT_FALSE(doc->readAtFrame0());
	QString why;
	EXPECT_TRUE(doc->canReadAtFrame0(&why)) << why.toStdString();

	QString error;
	ASSERT_TRUE(doc->setReadAtFrame0(true, &error)) << error.toStdString();
	ASSERT_TRUE(waitFor([doc]() { return !doc->isLoading(); }, 60000));
	ASSERT_TRUE(doc->isLoaded()) << doc->lastMessage().toStdString();
	EXPECT_TRUE(doc->shownAtFrame0());
	EXPECT_TRUE(doc->readAtFrame0());
	EXPECT_EQ("frame 25", doc->timeText().toStdString());
	for (const char *box : boxes)
		EXPECT_EQ(1u, shapesOf().count(box)) << box;
	EXPECT_EQ(1.f, placeOfK2());
	bool note = false;
	for (const SProblem &message : doc->messages())
	{
		EXPECT_FALSE(message.Text.contains("that the tools read")) << message.Text.toStdString();
		note = note || message.Text.startsWith("The file was saved with the time slider at frame 25, and is shown at frame 0 (View > Show Frame 0)");
	}
	EXPECT_TRUE(note);
	SExportContent content;
	QString exportError;
	ASSERT_TRUE(exportContentOf(*doc, content, exportError)) << exportError.toStdString();
	EXPECT_TRUE(content.AtFrame0);
	SExportPlan plan;
	ASSERT_TRUE(planSceneExport(content, false, plan, exportError)) << exportError.toStdString();
	uint withFrame = 0;
	for (const SToolStep &step : plan.Steps)
	{
		const int at = step.Arguments.indexOf("--frame");
		const bool given = at >= 0 && at + 1 < step.Arguments.size() && step.Arguments.at(at + 1) == "0";
		if (step.Tool == "pipeline_max_export_anim" || step.Tool == "pipeline_max_export_swt")
			EXPECT_FALSE(given) << step.Tool.toStdString();
		else if (step.Tool.startsWith("pipeline_max_export_"))
			EXPECT_TRUE(given) << step.Tool.toStdString();
		withFrame += given ? 1 : 0;
	}
	EXPECT_GT(withFrame, 0u);

	ASSERT_TRUE(doc->setReadAtFrame0(false, &error)) << error.toStdString();
	ASSERT_TRUE(waitFor([doc]() { return !doc->isLoading(); }, 60000));
	ASSERT_TRUE(doc->isLoaded());
	EXPECT_FALSE(doc->shownAtFrame0());
	EXPECT_EQ(1.3125f, placeOfK2());
	EXPECT_EQ(1u, shapesOf().count("K5_nokeys"));
	ASSERT_TRUE(exportContentOf(*doc, content, exportError)) << exportError.toStdString();
	EXPECT_FALSE(content.AtFrame0);
}

// A file saved at frame 0 is shown there already: the document refuses frame 0, with the reason
TEST(CUTMtledDocMax, AFileSavedAtFrame0RefusesFrame0)
{
	CScratchProject project("doc_max_frame0_street");
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *doc = session.open(QString::fromStdString(s_Street), OpenBlocking);
	ASSERT_TRUE(doc && doc->isLoaded()) << (doc ? doc->lastMessage().toStdString() : std::string());
	QString why;
	EXPECT_FALSE(doc->canReadAtFrame0(&why));
	EXPECT_EQ("The file was saved with the time slider at frame 0, where the scene is shown already.", why.toStdString());
	QString error;
	EXPECT_FALSE(doc->setReadAtFrame0(true, &error));
	EXPECT_EQ(why, error);
	EXPECT_FALSE(doc->readAtFrame0());
}

#endif
