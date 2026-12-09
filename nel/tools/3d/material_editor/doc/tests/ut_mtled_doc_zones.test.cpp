/**
 * \file ut_mtled_doc_zones.test.cpp
 * \brief The patch nodes of .max scenes: what the zone export makes of them, and their zones against the exporter's.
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
#include <QUndoStack>

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <set>

#include <nel/misc/file.h>
#include <nel/3d/landscape.h>
#include <nel/pipeline/asset_paths.h>

#include "doc/document.h"
#include "doc/landscape.h"
#include "doc/session.h"
#include "doc_test_util.h"

#ifdef NL_MTLED_WITH_MAX
#include "../../../pipeline_max_export_zone/zone_export.h"
#define PIPELINE_PATCH_EVAL_MESSAGES_ONLY
#include "../../../pipeline_max_export_common/patch_eval.h"
#undef PIPELINE_PATCH_EVAL_MESSAGES_ONLY
#endif

using namespace NLMTLDOC;
using namespace MTLEDTEST;

#ifdef NL_MTLED_WITH_MAX

namespace {

// a brick without meshes; a city brick with buildings (XRefs) and trees; a brick with frozen neighbours; a
// transition of nine bricks; a file of the direct zone process with four zones
#define ZONE_PLAIN "landscape/ligo/jungle/max/zonematerial-jungle-1.max"
#define ZONE_CITY "landscape/ligo/jungle/max/zonematerial-foret-20_village_c.max"
#define ZONE_SPECIAL "landscape/ligo/jungle/max/zonespecial-fj_3az.max"
#define ZONE_TRANSITION "landscape/ligo/jungle/max/zonetransition-foret-jungle-1.max"
#define ZONE_DIRECT "landscape/water/datasreusable/ecume/testzone.max"

class CUTMtledDocZones : public testing::Test
{
protected:
	void SetUp() override
	{
		m_Graphics = graphicsDir();
		if (m_Graphics.empty())
			GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
		m_Root = NLPIPELINE::CAssetPaths::findProjectRoot(m_Graphics);
	}

	CDocument *open(CSession &session, const char *rel)
	{
		session.setProbing(false);
		QString error;
		EXPECT_TRUE(session.useProject(QString::fromStdString(m_Root), QString::fromStdString(m_Graphics), &error)) << error.toStdString();
		CDocument *doc = session.open(QString::fromStdString(m_Graphics + rel), OpenBlocking);
		EXPECT_TRUE(doc && doc->isLoaded()) << rel << ": " << (doc ? doc->lastMessage().toStdString() : std::string());
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	/// A copy of a file of the graphics folder in a folder of the test, opened: it takes edits and a save.
	CDocument *openCopy(CSession &session, const CScratchDir &scratch, const char *rel, std::string &copy)
	{
		session.setProbing(false);
		QString error;
		EXPECT_TRUE(session.useProject(QString::fromStdString(m_Root), QString::fromStdString(m_Graphics), &error)) << error.toStdString();
		copy = scratch.dir() + NLMISC::CFile::getFilename(rel);
		if (NLMISC::CFile::fileExists(copy))
			NLMISC::CFile::deleteFile(copy);
		if (NLMISC::CFile::fileExists(copy + ".bak"))
			NLMISC::CFile::deleteFile(copy + ".bak");
		if (!NLMISC::CFile::copyFile(copy, m_Graphics + rel))
		{
			ADD_FAILURE() << "cannot copy " << rel;
			return nullptr;
		}
		CDocument *doc = session.open(QString::fromStdString(copy), OpenBlocking);
		EXPECT_TRUE(doc && doc->isLoaded()) << rel << ": " << (doc ? doc->lastMessage().toStdString() : std::string());
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	/// The patch nodes of a document, in the order of its zones.
	static std::vector<const SSceneNode *> patchNodes(const CDocument &doc)
	{
		std::vector<const SSceneNode *> nodes;
		for (const SDocZone &zone : doc.zones())
			nodes.push_back(doc.sceneNode(zone.SceneNode));
		return nodes;
	}

	/// The zone as the zone exporter writes it: CZone::build of the patches, version 4.
	static std::vector<uint8> zoneBytes(const SDocZone &zone)
	{
		NL3D::CZone built;
		built.build((uint16)zone.ZoneId, zone.Patches, std::vector<NL3D::CBorderVertex>());
		std::vector<uint8> bytes;
		std::string warning;
		EXPECT_TRUE(MAXZONE::serialZoneV4(built, bytes, warning));
		EXPECT_TRUE(warning.empty()) << warning;
		return bytes;
	}

	static std::vector<uint8> fileBytes(const QString &path)
	{
		QFile f(path);
		if (!f.open(QIODevice::ReadOnly))
			return std::vector<uint8>();
		const QByteArray data = f.readAll();
		return std::vector<uint8>(data.begin(), data.end());
	}

	std::string m_Graphics;
	std::string m_Root;
};

} // namespace

TEST_F(CUTMtledDocZones, PatchNodesSayWhatTheExportMakesOfThem)
{
	CSession session;
	CDocument *doc = open(session, ZONE_PLAIN);
	ASSERT_TRUE(doc);
	ASSERT_EQ(doc->zones().size(), 1u);
	const SDocZone &zone = doc->zones()[0];
	EXPECT_TRUE(zone.Exported);
	EXPECT_EQ(zone.Name, "jungle-1");
	EXPECT_EQ(zone.ZoneId, 0);
	EXPECT_EQ(zone.Patches.size(), 167u);
	const SSceneNode *n = doc->sceneNode(zone.SceneNode);
	ASSERT_TRUE(n);
	EXPECT_EQ(n->Kind, SceneNodePatch);
	EXPECT_TRUE(n->Export & ExportZone);
	EXPECT_TRUE(n->ExportText.contains("the zone brick 'jungle-1' the export writes")) << n->ExportText.toStdString();
	// the look of a patch is its painted tiles: no material
	EXPECT_FALSE(n->TakesMaterial);
	EXPECT_TRUE(n->MaterialUnavailable.contains("tiles and colors painted on it")) << n->MaterialUnavailable.toStdString();
	// what the file holds elsewhere (the sample slots of the material editor) is no material of a node
	for (TNodeId id : doc->materialList())
		EXPECT_TRUE(doc->materialUseText(id).startsWith("not ")) << doc->materialUseText(id).toStdString();
	QString why;
	EXPECT_FALSE(doc->canAssignMaterial(n->Id, -1, NoNode, &why));
	EXPECT_FALSE(why.isEmpty());
}

/// A modifier on a patch that the evaluation of the export passes through is said with the load, once per modifier, not
/// left to the standard error of the zone tool; the evaluation's sink is the program's again after the load.
TEST_F(CUTMtledDocZones, AModifierTheExportPassesThroughIsSaid)
{
	CSession session;
	CDocument *doc = open(session, "landscape/ligo/jungle/max/zonematerial-foret-arene_newbieland.max");
	ASSERT_TRUE(doc);
	int said = 0;
	for (const SProblem &problem : doc->messages())
	{
		if (problem.Text.contains("on the patch 'QuadPatch01' is not a NeL patch modifier"))
		{
			++said;
			EXPECT_TRUE(problem.Text.contains("(0xde17a34e, 0x8a41e2a0)")) << problem.Text.toStdString();
			EXPECT_TRUE(problem.Text.contains("leave it out")) << problem.Text.toStdString();
			EXPECT_EQ(problem.Severity, SeverityWarning);
		}
	}
	EXPECT_EQ(said, 1) << "once, though the load evaluates the patch more than once";
	EXPECT_EQ(patchEvalMessages(), nullptr);
}

TEST_F(CUTMtledDocZones, ZoneDataTheLandscapeWouldStopOnIsRefused)
{
	CSession session;
	CDocument *doc = open(session, ZONE_PLAIN);
	ASSERT_TRUE(doc);
	ASSERT_EQ(doc->zones().size(), 1u);
	const std::vector<NL3D::CPatchInfo> &good = doc->zones()[0].Patches;
	QString problem;
	EXPECT_TRUE(checkZonePatches(good, 0, problem)) << problem.toStdString();
	// a tile order NeL's patch asserts on, with tiles and colors that match it
	std::vector<NL3D::CPatchInfo> bad = good;
	bad[3].OrderS = 3;
	bad[3].Tiles.resize((size_t)bad[3].OrderS * bad[3].OrderT);
	bad[3].TileColors.resize((size_t)(bad[3].OrderS + 1) * (bad[3].OrderT + 1));
	EXPECT_FALSE(checkZonePatches(bad, 0, problem));
	EXPECT_TRUE(problem.contains("patch 4 has 3 x")) << problem.toStdString();
	// counts that do not match the orders
	bad = good;
	bad[0].Tiles.pop_back();
	EXPECT_FALSE(checkZonePatches(bad, 0, problem));
	// a binding to a patch the zone does not have
	bad = good;
	bad[0].BindEdges[0].NPatchs = 1;
	bad[0].BindEdges[0].ZoneId = 0;
	bad[0].BindEdges[0].Next[0] = (uint16)good.size();
	EXPECT_FALSE(checkZonePatches(bad, 0, problem));
	EXPECT_TRUE(problem.contains("binds to a patch")) << problem.toStdString();
	// a number of bound patches NeL does not know
	bad = good;
	bad[0].BindEdges[1].NPatchs = 3;
	EXPECT_FALSE(checkZonePatches(bad, 0, problem));
}

TEST_F(CUTMtledDocZones, FrozenNeighboursAreShownAndNotExported)
{
	CSession session;
	CDocument *doc = open(session, ZONE_SPECIAL);
	ASSERT_TRUE(doc);
	ASSERT_EQ(doc->zones().size(), 4u);
	uint exported = 0;
	for (const SDocZone &zone : doc->zones())
	{
		const SSceneNode *n = doc->sceneNode(zone.SceneNode);
		ASSERT_TRUE(n);
		EXPECT_FALSE(zone.Patches.empty()) << n->Name.toStdString();
		if (zone.Exported)
		{
			++exported;
			EXPECT_EQ(zone.Name, "fj_3az");
			EXPECT_TRUE(n->Export & ExportZone);
		}
		else
		{
			EXPECT_TRUE(n->ExportText.contains("a frozen neighbour brick")) << n->ExportText.toStdString();
			EXPECT_FALSE(n->Export & ExportZone);
		}
	}
	EXPECT_EQ(exported, 1u);
}

TEST_F(CUTMtledDocZones, TransitionBricksAreShownWhereTheNodesAre)
{
	CSession session;
	CDocument *doc = open(session, ZONE_TRANSITION);
	ASSERT_TRUE(doc);
	ASSERT_EQ(doc->zones().size(), 9u);
	for (const SDocZone &zone : doc->zones())
	{
		const SSceneNode *n = doc->sceneNode(zone.SceneNode);
		ASSERT_TRUE(n);
		// the export mirrors, rotates and places them: the view shows the patches as authored
		EXPECT_FALSE(zone.Exported);
		EXPECT_TRUE(n->Export & ExportZone);
		EXPECT_TRUE(n->ExportText.contains("moves onto the transition scheme")) << n->ExportText.toStdString();
		EXPECT_FALSE(zone.Patches.empty());
	}
}

// The transition scheme of a zonetransition file is nine cells, one for each brick, and the export puts the patch of a brick
// on the cell of its number: the cell of the centre of the patch as the file has it (the zones of the document are the
// patches where the nodes are)
TEST_F(CUTMtledDocZones, TheTransitionSchemeIsTheOneThePatchesAreClassifiedBy)
{
	std::vector<MAXZONE::STransitionCell> cells;
	MAXZONE::ligoTransitionCells(cells);
	ASSERT_EQ(9u, cells.size());
	std::set<std::pair<int, int>> places;
	std::map<std::string, uint> types;
	for (size_t b = 0; b < cells.size(); ++b)
	{
		EXPECT_EQ((int)b, cells[b].Brick);
		EXPECT_GE(cells[b].X, 0);
		EXPECT_GE(cells[b].Y, 0);
		places.insert(std::make_pair(cells[b].X, cells[b].Y));
		++types[cells[b].Type];
	}
	EXPECT_EQ(9u, places.size()) << "a cell for each brick";
	EXPECT_EQ(3u, types["CornerA"]);
	EXPECT_EQ(3u, types["CornerB"]);
	EXPECT_EQ(3u, types["Flat"]);
	EXPECT_STREQ("CornerA", cells[0].Type);
	EXPECT_STREQ("Flat", cells[2].Type);
	EXPECT_STREQ("CornerB", cells[4].Type);

	CSession session;
	CDocument *doc = open(session, ZONE_TRANSITION);
	ASSERT_TRUE(doc);
	ASSERT_EQ(9u, doc->zones().size());
	std::set<int> bricks;
	for (const SDocZone &zone : doc->zones())
	{
		bool ok = false;
		const int brick = zone.Name.section('-', -1).toInt(&ok);
		ASSERT_TRUE(ok) << zone.Name.toStdString();
		ASSERT_TRUE(brick >= 0 && brick < 9) << brick;
		bricks.insert(brick);
		NLMISC::CVector low(1e30f, 1e30f, 0.f), high(-1e30f, -1e30f, 0.f);
		for (const NL3D::CPatchInfo &patch : zone.Patches)
		{
			for (uint v = 0; v < 4; ++v)
			{
				low.x = std::min(low.x, patch.Patch.Vertices[v].x);
				low.y = std::min(low.y, patch.Patch.Vertices[v].y);
				high.x = std::max(high.x, patch.Patch.Vertices[v].x);
				high.y = std::max(high.y, patch.Patch.Vertices[v].y);
			}
		}
		EXPECT_EQ(cells[brick].X, (int)((low.x + high.x) * 0.5f / 160.f)) << zone.Name.toStdString();
		EXPECT_EQ(cells[brick].Y, (int)((low.y + high.y) * 0.5f / 160.f)) << zone.Name.toStdString();
	}
	EXPECT_EQ(9u, bricks.size());
}

TEST_F(CUTMtledDocZones, TheDirectZoneProcessExportsTheFirstPatch)
{
	CSession session;
	CDocument *doc = open(session, ZONE_DIRECT);
	ASSERT_TRUE(doc);
	ASSERT_EQ(doc->zones().size(), 4u);
	const std::vector<const SSceneNode *> nodes = patchNodes(*doc);
	EXPECT_TRUE(doc->zones()[0].Exported);
	EXPECT_EQ(nodes[0]->Name, "193_EE");
	// 193_EE: (193 - 1) * 256 + (E - A) * 26 + (E - A + 1) - 1
	EXPECT_EQ(doc->zones()[0].ZoneId, 192 * 256 + 4 * 26 + 4);
	EXPECT_TRUE(nodes[0]->ExportText.contains("the zone the export writes (zone number")) << nodes[0]->ExportText.toStdString();
	for (size_t i = 1; i < nodes.size(); ++i)
	{
		EXPECT_FALSE(doc->zones()[i].Exported);
		EXPECT_TRUE(nodes[i]->ExportText.contains("writes the first patch of the scene only ('193_EE')")) << nodes[i]->ExportText.toStdString();
		EXPECT_FALSE(doc->zones()[i].Patches.empty());
	}
}

// The direct zone process takes the number of the zone it writes from the name of its patch, and leaves out a patch whose
// name gives none. The rename of a patch says what the export then writes, with the cells of the zone numbers and what the
// export says of the name; the zones of the document and the words of the patch nodes follow the rename, its undo and its
// redo without a load; and what the document says then is what the zone exporter makes of the saved file
TEST_F(CUTMtledDocZones, ARenameOfAPatchSaysTheZoneTheExportWritesAndTheZonesFollow)
{
	CScratchDir scratch("doc_zones_rename");
	CSession session;
	std::string copy;
	CDocument *doc = openCopy(session, scratch, ZONE_DIRECT, copy);
	ASSERT_TRUE(doc);
	ASSERT_EQ(doc->zones().size(), 4u);
	const TSceneNodeId first = doc->zones()[0].SceneNode;
	ASSERT_EQ("193_EE", doc->sceneNode(first)->Name.toStdString());
	// (200_AB: (200 - 1) * 256 + (A - A) * 26 + (B - A + 1) - 1, the name of no patch of the file)
	const sint32 was = 192 * 256 + 4 * 26 + 4, moved = 199 * 256 + 1;
	ASSERT_EQ(was, doc->zones()[0].ZoneId);
	const QString lead = "The zone export takes the number of the zone it writes from the name of its patch: renamed to '%1', it %2";
	QString error;
	// the rename and its check say the same; the zones follow with the rebuild
	const auto rename = [&](const QString &name) {
		QStringList checked, said;
		EXPECT_TRUE(doc->checkSceneNodeRename(first, name, &error, nullptr, &checked)) << error.toStdString();
		EXPECT_TRUE(doc->renameSceneNode(first, name, &error, &said)) << error.toStdString();
		EXPECT_EQ(checked.join("\n").toStdString(), said.join("\n").toStdString());
		EXPECT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		return said;
	};
	// the patches the document says the zone export writes a zone of
	const auto written = [&]() {
		std::vector<size_t> zones;
		for (size_t z = 0; z < doc->zones().size(); ++z)
			if (doc->sceneNode(doc->zones()[z].SceneNode)->Export & ExportZone)
				zones.push_back(z);
		return zones;
	};
	// what the zone exporter makes of the file as saved is what the document says: the zone of the patch it says the export
	// writes, byte for byte, or no zone
	const auto expectTheExporterAgrees = [&](const char *tag) {
#ifdef MTLED_ZONE_EXPORT_EXE
		QString saveError;
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &saveError)) << saveError.toStdString();
		const QString out = QString::fromStdString(scratch.dir()) + tag + ".zone";
		QFile::remove(out);
		QString output;
		const int rc = runProgram(MTLED_ZONE_EXPORT_EXE, QStringList() << "--zone" << out << QString::fromStdString(copy), &output);
		const std::vector<size_t> zones = written();
		if (zones.empty())
		{
			EXPECT_EQ(2, rc) << tag << ": " << output.toStdString();
			EXPECT_FALSE(QFileInfo::exists(out)) << tag;
			return;
		}
		ASSERT_EQ(1u, zones.size()) << tag;
		ASSERT_EQ(0, rc) << tag << ": " << output.toStdString();
		ASSERT_TRUE(doc->zones()[zones[0]].Exported) << tag << ": the zone the export writes is shown as authored";
		EXPECT_TRUE(zoneBytes(doc->zones()[zones[0]]) == fileBytes(out)) << tag << ": the zone of the document is not the exporter's";
#else
		(void)tag;
#endif
	};

	// another zone name: the same patch, written as the zone of another cell
	{
		const QStringList said = rename("200_AB");
		EXPECT_EQ(lead.arg("200_AB",
		                  QString("writes the zone of '193_EE' under zone number %1 (cell 200_AB) in place of %2 (cell 193_EE), which to the landscape is the "
		                          "zone of another cell.")
		                      .arg(moved)
		                      .arg(was))
		              .toStdString(),
		    said.join("\n").toStdString());
		EXPECT_TRUE(doc->zones()[0].Exported);
		EXPECT_EQ(moved, doc->zones()[0].ZoneId);
		const SSceneNode *n = doc->sceneNode(first);
		EXPECT_TRUE(n->Export & ExportZone) << n->ExportText.toStdString();
		EXPECT_TRUE(n->ExportText.contains(QString("the zone the export writes (zone number %1, from the patch's name)").arg(moved))) << n->ExportText.toStdString();
		expectTheExporterAgrees("moved");
		// undone and done again
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(was, doc->zones()[0].ZoneId);
		EXPECT_TRUE(n->ExportText.contains(QString("zone number %1, from the patch's name").arg(was))) << n->ExportText.toStdString();
		doc->undoStack()->redo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(moved, doc->zones()[0].ZoneId);
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(std::vector<size_t>(1, 0), written());
	}

	// a name that gives no zone number: the export leaves the patch out with an error, and writes the next patch whose name
	// gives one, or no zone
	{
		const std::vector<const SSceneNode *> nodes = patchNodes(*doc);
		int next = -1, nextId = 0;
		for (size_t z = 1; z < nodes.size() && next < 0; ++z)
			if (MAXZONE::zoneIdFromName(nodes[z]->Name.toStdString(), nextId))
				next = (int)z;
		const QString nextName = next >= 0 ? nodes[next]->Name : QString();
		const QStringList said = rename("main_patch");
		ASSERT_EQ(1, said.size()) << said.join("\n").toStdString();
		const QString gone = QString("no longer writes the zone of '193_EE' (zone number %1, cell 193_EE)").arg(was);
		const QString says = " It then says: The name of the patch 'main_patch' gives no zone number (a zone is named like 193_EE).";
		if (next >= 0)
		{
			std::string cell;
			NL3D::CLandscape::buildZoneName(nextId, cell);
			EXPECT_EQ((lead.arg("main_patch", QString("%1 and writes the zone of '%2' (zone number %3, cell %4).").arg(gone, nextName).arg(nextId).arg(QString::fromStdString(cell))) + says).toStdString(),
			    said[0].toStdString());
			EXPECT_EQ(std::vector<size_t>(1, (size_t)next), written());
			EXPECT_EQ(nextId, doc->zones()[next].ZoneId);
			EXPECT_TRUE(nodes[next]->ExportText.contains(QString("the zone the export writes (zone number %1, from the patch's name)").arg(nextId))) << nodes[next]->ExportText.toStdString();
		}
		else
		{
			EXPECT_EQ((lead.arg("main_patch", gone + ", and writes no zone of this file.") + says + " No patch of the scene is exported as a zone.").toStdString(),
			    said[0].toStdString());
			EXPECT_TRUE(written().empty());
		}
		EXPECT_FALSE(doc->zones()[0].Exported);
		const SSceneNode *n = doc->sceneNode(first);
		EXPECT_FALSE(n->Export & ExportZone) << n->ExportText.toStdString();
		EXPECT_TRUE(n->ExportText.contains("no zone: the name of the patch gives no zone number (a zone is named like 193_EE), so the export leaves it out")) << n->ExportText.toStdString();
		expectTheExporterAgrees("unnumbered");
		// undone: the first patch is the zone again
		doc->undoStack()->undo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		EXPECT_EQ(std::vector<size_t>(1, 0), written());
		EXPECT_TRUE(doc->zones()[0].Exported);
		EXPECT_EQ(was, doc->zones()[0].ZoneId);
		// and a name that gives the number again, from none: the export writes the patch again
		doc->undoStack()->redo();
		ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
		const QStringList back = rename("193_EE");
		ASSERT_EQ(1, back.size()) << back.join("\n").toStdString();
		EXPECT_TRUE(back[0].startsWith(lead.arg("193_EE", QString()))) << back[0].toStdString();
		EXPECT_TRUE(back[0].contains(QString("writes the zone of 'main_patch' (zone number %1, cell 193_EE)").arg(was))) << back[0].toStdString();
		EXPECT_FALSE(back[0].contains("It then says")) << back[0].toStdString();
		EXPECT_EQ(std::vector<size_t>(1, 0), written());
	}
	session.close(doc);
}

// The ligo export leaves out a patch named as one of its markers: the rename of the patch of a brick to such a name says
// that the brick is no longer written, the zone of the document goes with the rebuild, and comes back with the undo
TEST_F(CUTMtledDocZones, ARenameToTheNameOfAMarkerSaysTheBrickTheExportNoLongerWrites)
{
	CScratchDir scratch("doc_zones_marker");
	CSession session;
	std::string copy;
	CDocument *doc = openCopy(session, scratch, ZONE_PLAIN, copy);
	ASSERT_TRUE(doc);
	ASSERT_EQ(doc->zones().size(), 1u);
	const TSceneNodeId patch = doc->zones()[0].SceneNode;
	const QString name = doc->sceneNode(patch)->Name;
	QString error;
	QStringList said;
	// (another name of a patch is nothing to the ligo export, which names a brick after the file)
	ASSERT_TRUE(doc->checkSceneNodeRename(patch, "another_patch", &error, nullptr, &said)) << error.toStdString();
	EXPECT_TRUE(said.isEmpty()) << said.join("\n").toStdString();
	ASSERT_TRUE(doc->renameSceneNode(patch, "[NELLIGO] marker", &error, &said)) << error.toStdString();
	EXPECT_EQ(QString("Renamed to '[NELLIGO] marker', the zone export no longer writes the brick 'jungle-1' of the patch '%1', and writes no brick of this file.")
	              .arg(name)
	              .toStdString(),
	    said.join("\n").toStdString());
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	EXPECT_TRUE(doc->zones().empty());
	EXPECT_FALSE(doc->sceneNode(patch)->Export & ExportZone) << doc->sceneNode(patch)->ExportText.toStdString();
	EXPECT_TRUE(doc->sceneNode(patch)->ExportText.contains("no zone: the export does not take this patch")) << doc->sceneNode(patch)->ExportText.toStdString();
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	ASSERT_EQ(doc->zones().size(), 1u);
	EXPECT_TRUE(doc->zones()[0].Exported);
	EXPECT_EQ(patch, doc->zones()[0].SceneNode);
	EXPECT_TRUE(doc->sceneNode(patch)->Export & ExportZone) << doc->sceneNode(patch)->ExportText.toStdString();
	session.close(doc);
}

TEST_F(CUTMtledDocZones, ACityBrickHasItsZoneBesideItsShapes)
{
	CSession session;
	CDocument *doc = open(session, ZONE_CITY);
	ASSERT_TRUE(doc);
	ASSERT_EQ(doc->zones().size(), 1u);
	EXPECT_TRUE(doc->zones()[0].Exported);
	EXPECT_EQ(doc->zones()[0].Name, "foret-20_village_c");
	EXPECT_FALSE(doc->shapes().empty());
	EXPECT_FALSE(doc->materialList().empty());
}

TEST_F(CUTMtledDocZones, TheZonesAreTheExportersBytes)
{
#ifndef MTLED_ZONE_EXPORT_EXE
	GTEST_SKIP() << "the zone exporter is not built";
#else
	CScratchDir scratch("doc_zones_export");
	const struct
	{
		const char *File;
		bool Ligo;
	} files[] = { { ZONE_PLAIN, true }, { ZONE_SPECIAL, true }, { ZONE_CITY, true }, { ZONE_DIRECT, false } };
	for (const auto &file : files)
	{
		CSession session;
		CDocument *doc = open(session, file.File);
		ASSERT_TRUE(doc);
		const SZoneBankPlace bank = findZoneBank(QString::fromStdString(m_Graphics), QString::fromStdString(m_Graphics + file.File));
		const QString out = QString::fromStdString(scratch.mkdir(QFileInfo(file.File).completeBaseName().toStdString()));
		QStringList args;
		if (file.Ligo)
			args << "--ligo" << out;
		else
			args << "--zone" << out + "direct.zone";
		if (!bank.Path.isEmpty())
			args << "--bank" << bank.Path;
		args << QString::fromStdString(m_Graphics + file.File);
		QString output;
		ASSERT_EQ(runProgram(MTLED_ZONE_EXPORT_EXE, args, &output), 0) << output.toStdString();
		uint compared = 0;
		for (const SDocZone &zone : doc->zones())
		{
			if (!zone.Exported)
				continue;
			const QString path = file.Ligo ? out + "zones/" + zone.Name + ".zone" : out + "direct.zone";
			const std::vector<uint8> expected = fileBytes(path);
			ASSERT_FALSE(expected.empty()) << path.toStdString();
			EXPECT_TRUE(zoneBytes(zone) == expected) << file.File << ": the zone of the document is not the exporter's " << path.toStdString();
			++compared;
		}
		EXPECT_EQ(compared, 1u) << file.File;
	}
#endif
}

#endif // NL_MTLED_WITH_MAX
