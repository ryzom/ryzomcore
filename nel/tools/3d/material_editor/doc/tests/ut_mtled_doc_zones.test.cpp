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

#include <gtest/gtest.h>

#include <nel/misc/file.h>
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
