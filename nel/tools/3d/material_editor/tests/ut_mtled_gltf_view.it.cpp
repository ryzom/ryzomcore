/**
 * \file ut_mtled_gltf_view.it.cpp
 * \brief A scene of the graphics folder (NEL_GRAPHICS_DIR; skipped without it) in the window as its .max file and as the glTF the
 * .max converter of this build makes of it, as Save As glTF makes it: what the view is given of each is the same.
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

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QProcess>
#include <QSaveFile>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include <nel/misc/common.h>

#include "doc/document.h"
#include "doc/export_tools.h"
#include "doc/scene_export.h"
#include "doc/scene_node.h"
#include "integration_support.h"
#include "ui/dependency_watcher.h"
#include "ui/edit_interfaces.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/helper_overlay.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"

namespace {

/// The glTF the converter of this build makes of the shown .max file, with the arguments Save As glTF gives it
/// (gltfConverterSteps), into a folder of the project; empty, with the output of the converter, when it fails
QString convertShown(CEditorFixture &f, QString &said)
{
	NLMTLDOC::CDocument *max = f.document();
	if (!max)
		return QString();
	NLMTLDOC::SExportContent content;
	QString error, converter;
	if (!NLMTLDOC::exportContentOf(*max, content, error) || !NLMTLDOC::findExportTool("pipeline_max_export_gltf", converter, error))
	{
		said = error;
		return QString();
	}
	const std::vector<NLMTLDOC::SToolStep> steps = NLMTLDOC::gltfConverterSteps(content);
	if (steps.size() != 1)
		return QString();
	const QString out = f.Project.file("converted");
	QDir().mkpath(out);
	QStringList args;
	for (const QString &a : steps[0].Arguments)
		args << (a == "{source}" ? QDir::toNativeSeparators(max->path()) : (a.startsWith("{stage:") ? QDir::toNativeSeparators(out) : a));
	QProcess process;
	process.setProcessChannelMode(QProcess::MergedChannels);
	process.start(converter, args);
	if (!process.waitForStarted(30000) || !process.waitForFinished(900000))
	{
		said = "the converter did not run";
		return QString();
	}
	said = QString::fromUtf8(process.readAll());
	const QString gltf = out + "/" + QFileInfo(max->path()).completeBaseName().toLower() + ".gltf";
	return process.exitCode() == 0 && QFileInfo(gltf).isFile() ? gltf : QString();
}

/// What the view is given of the multi-LOD shapes of the shown model, a line each, sorted: each shape with levels and the nodes of its
/// levels, each numbered mark (its level, the node it selects, the shape of its row, where it stands), the levels of the LOD selector
/// and its entries, the LOD Nodes entry of the view filter and the nodes it counts
std::vector<std::string> lodViewFacts(CEditorFixture &f)
{
	std::vector<std::string> facts;
	IEditorDocument *doc = f.active();
	NLMTLDOC::CDocument *d = f.document();
	if (!doc || !d)
		return facts;
	const auto nodeName = [d](quint32 id) {
		const NLMTLDOC::SSceneNode *n = d->sceneNode((NLMTLDOC::TSceneNodeId)id);
		return n ? n->Name.toStdString() : NLMISC::toString("#%u", id);
	};
	std::map<quint32, std::string> shapeName;
	for (const SPreviewNode &n : doc->previewNodes())
	{
		shapeName[n.Id] = n.Name.toStdString();
		if (n.LodLevels.empty())
			continue;
		std::string line = "shape " + n.Name.toStdString() + ":";
		for (const SPreviewLodLevel &lod : n.LodLevels)
			line += " " + nodeName(lod.Node) + NLMISC::toString(" %.3f", lod.DistMax) + (lod.Coarse ? " coarse" : "");
		facts.push_back(line);
	}
	for (const SViewHelper &h : doc->previewHelpers())
	{
		if (h.Kind != HelperLodLevel)
			continue;
		facts.push_back(NLMISC::toString("mark %u of '%s': '%s' at %.3f %.3f %.3f%s", h.Level, shapeName[h.Group].c_str(), nodeName(h.ViewNode - HelperViewNodeBase).c_str(),
		    h.Position.x, h.Position.y, h.Position.z, h.Problem ? " problem" : ""));
	}
	IEditorScene *scene = f.controller()->activeScene();
	for (NLMTLDOC::TSceneNodeId id : d->sceneNodeIds())
		if (scene->nodeShowCategories((quint32)id) & showBit(ShowLods))
			facts.push_back("counted by LOD Nodes: " + nodeName(id));
	CMainWindow *window = f.window();
	facts.push_back(NLMISC::toString("selector: %u levels", f.controller()->scene()->lodLevels()));
	for (QAction *action : window->lodMenu()->actions())
		facts.push_back("selector entry: " + action->text().toStdString());
	facts.push_back("filter: " + window->showAction(ShowLods)->text().toStdString() + " " + scene->showCategoryNotShown(ShowLods).toStdString());
	std::sort(facts.begin(), facts.end());
	return facts;
}

} // namespace

// A plant whose node with a LOD list and its LOD node are one multi-LOD shape: the view of the glTF the converter makes of its .max
// file has the same shape with the same levels, the same numbered marks selecting the same nodes, the same entries of the LOD
// selector and of the view filter
TEST(CUTMtledGltfView, AMultiLodShapeOfAConvertedFileIsTheShapeOfItsMaxFile)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	for (const char *file : { "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max", "stuff/jungle/decors/vegetations/fo_s2_spiketree.max" })
	{
		SCOPED_TRACE(file);
		CEditorFixture f;
		QString error;
		ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
		ASSERT_TRUE(f.start(error)) << error.toStdString();
		ASSERT_TRUE(f.open(file, error)) << error.toStdString();
		const std::vector<std::string> max = lodViewFacts(f);
		QString said;
		const QString gltf = convertShown(f, said);
		ASSERT_FALSE(gltf.isEmpty()) << said.toStdString();
		ASSERT_TRUE(f.openFile(gltf, error)) << error.toStdString();
		ASSERT_EQ(NLMTLDOC::DocumentAssimp, f.document()->kind());
		const std::vector<std::string> converted = lodViewFacts(f);
		// (the plant has one multi-LOD shape of two levels: two marks)
		EXPECT_EQ(2, std::count_if(max.begin(), max.end(), [](const std::string &l) { return l.compare(0, 5, "mark ") == 0; }));
		EXPECT_NE(max.end(), std::find(max.begin(), max.end(), "selector: 2 levels"));
		EXPECT_EQ(max, converted);
	}
}

namespace {

/// What the view is given of the particle systems of the shown model, a line each, sorted: the node of each, its file, where it
/// stands, what the view says it does not show of it; the Particle Systems entry of the view filter and the nodes it counts
std::vector<std::string> particleViewFacts(CEditorFixture &f)
{
	std::vector<std::string> facts;
	IEditorDocument *doc = f.active();
	NLMTLDOC::CDocument *d = f.document();
	if (!doc || !d)
		return facts;
	const auto nodeName = [d](quint32 id) {
		const NLMTLDOC::SSceneNode *n = d->sceneNode((NLMTLDOC::TSceneNodeId)id);
		return n ? n->Name.toStdString() : NLMISC::toString("#%u", id);
	};
	for (const SPreviewParticleSystem &p : doc->previewParticles())
	{
		const NLMISC::CVector pos = p.Matrix.getPos();
		facts.push_back(NLMISC::toString("system of '%s': %s at %.3f %.3f %.3f, %u notes", nodeName(p.Node).c_str(),
		    QFileInfo(p.File).fileName().toLower().toStdString().c_str(), pos.x, pos.y, pos.z, (uint)p.Notes.size()));
		EXPECT_EQ(HelperViewNodeBase + p.Node, p.ViewNode);
		EXPECT_TRUE(p.Shape);
	}
	IEditorScene *scene = f.controller()->activeScene();
	for (NLMTLDOC::TSceneNodeId id : d->sceneNodeIds())
		if (scene->nodeShowCategories((quint32)id) & showBit(ShowParticles))
			facts.push_back("counted by Particle Systems: " + nodeName(id));
	facts.push_back("filter: " + f.window()->showAction(ShowParticles)->text().toStdString() + " " + scene->showCategoryNotShown(ShowParticles).toStdString());
	std::sort(facts.begin(), facts.end());
	return facts;
}

} // namespace

// A building that places a particle system: the view of the glTF the converter makes of its .max file runs the same system, read
// from the same file of the particle folders of the project, where the .max file places it, and the view filter counts the same node
TEST(CUTMtledGltfView, TheParticleSystemsOfAConvertedFileAreThoseOfItsMaxFile)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const char *file = "stuff/generique/decors/constructions/gen_bt_atelier.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	const std::vector<std::string> max = particleViewFacts(f);
	QString said;
	const QString gltf = convertShown(f, said);
	ASSERT_FALSE(gltf.isEmpty()) << said.toStdString();
	ASSERT_TRUE(f.openFile(gltf, error)) << error.toStdString();
	ASSERT_EQ(NLMTLDOC::DocumentAssimp, f.document()->kind());
	const std::vector<std::string> converted = particleViewFacts(f);
	// (the building places one system the view reads)
	EXPECT_EQ(1, std::count_if(max.begin(), max.end(), [](const std::string &l) { return l.compare(0, 10, "system of ") == 0; }));
	EXPECT_EQ(max, converted);
}

// A table whose .ps file is gone when the glTF the converter made of it is opened: the view watches for the file of its name in the
// particle folders, as for the .max file, and once the file appears it draws the system, its node no longer has the problem mark and
// View > Show counts no system it does not draw
TEST(CUTMtledGltfView, TheParticleSystemOfAConvertedFileNotFoundAtTheOpeningIsDrawnWhenItsFileAppears)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const char *file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	QString said;
	const QString gltf = convertShown(f, said);
	ASSERT_FALSE(gltf.isEmpty()) << said.toStdString();
	const QString ps = f.Project.file("sfx/buildings/fy_candle_flame.ps");
	QFile in(ps);
	ASSERT_TRUE(in.open(QIODevice::ReadOnly)) << ps.toStdString();
	const QByteArray bytes = in.readAll();
	in.close();
	ASSERT_TRUE(QFile::remove(ps));
	ASSERT_TRUE(f.openFile(gltf, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_EQ(NLMTLDOC::DocumentAssimp, doc->kind());
	ASSERT_EQ(1u, doc->particleSystems().size());
	ASSERT_TRUE(doc->particleSystems()[0].Found.File.isEmpty());
	const quint32 node = doc->particleSystems()[0].SceneNode;
	const quint32 view = HelperViewNodeBase + node;
	CSceneBinding *binding = f.controller()->scene();
	EXPECT_NE(0u, doc->sceneNode(node)->HelperProblems & NLMTLDOC::SceneHelperParticles);
	EXPECT_EQ(0u, binding->particleInstance(view));
	EXPECT_TRUE(f.window()->showAction(ShowParticles)->text().endsWith("(1, 1 not drawn)")) << f.window()->showAction(ShowParticles)->text().toStdString();
	CDependencyWatcher *watcher = f.controller()->dependencies();
	ASSERT_TRUE(waitUntil([&]() { return watcher->files().contains(QDir::cleanPath(ps), Qt::CaseInsensitive); }, 5000)) << "the .ps file is not watched for";

	QFile out(ps);
	ASSERT_TRUE(out.open(QIODevice::WriteOnly));
	ASSERT_EQ(bytes.size(), out.write(bytes));
	out.close();
	ASSERT_TRUE(waitUntil([&]() { return doc->particleSystems()[0].Revision > 0; }, 5000)) << "the .ps file that appeared was not read";
	f.settle(200);
	EXPECT_EQ(QDir::cleanPath(ps).toLower(), doc->particleSystems()[0].Found.File.toLower());
	EXPECT_EQ(0u, doc->sceneNode(node)->HelperProblems & NLMTLDOC::SceneHelperParticles) << "the problem mark goes";
	EXPECT_TRUE(doc->sceneNode(node)->ExportText.contains("the view shows")) << doc->sceneNode(node)->ExportText.toStdString();
	EXPECT_TRUE(f.window()->showAction(ShowParticles)->text().endsWith("(1)")) << f.window()->showAction(ShowParticles)->text().toStdString();
	EXPECT_NE(0u, binding->particleInstance(view));
	EXPECT_TRUE(binding->isParticleSystemDrawn(view));
}

// The .ps file of a table written after the load of the glTF the converter made of the table read it and before the watch of the view
// started (as the scene becomes open, before the view's files are listed for the watch) is taken, as for the .max file: the view keeps
// the system it read and says the file does not load; written whole again, it is read
TEST(CUTMtledGltfView, TheParticleSystemOfAConvertedFileWrittenAsTheSceneOpensIsTaken)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const char *file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	QString said;
	const QString gltf = convertShown(f, said);
	ASSERT_FALSE(gltf.isEmpty()) << said.toStdString();
	const QString ps = f.Project.file("sfx/buildings/fy_candle_flame.ps");
	QFile in(ps);
	ASSERT_TRUE(in.open(QIODevice::ReadOnly)) << ps.toStdString();
	const QByteArray bytes = in.readAll();
	in.close();
	// written to another file and renamed over it, as a save does
	const auto replace = [&ps](const QByteArray &with) {
		QSaveFile out(ps);
		if (!out.open(QIODevice::WriteOnly))
			return false;
		out.write(with);
		return out.commit();
	};
	// written broken as the glTF's scene becomes open, in the same turn of the event loop
	bool written = false;
	QObject context;
	QObject::connect(f.controller(), &CSessionController::sceneChanged, &context, [&]() {
		NLMTLDOC::CDocument *doc = f.document();
		if (!written && f.controller()->sceneState() == CSessionController::SceneOpen && doc && doc->kind() == NLMTLDOC::DocumentAssimp)
			written = replace(bytes.left(bytes.size() / 3));
	});
	ASSERT_TRUE(f.openFile(gltf, error)) << error.toStdString();
	ASSERT_TRUE(written);
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_EQ(NLMTLDOC::DocumentAssimp, doc->kind());
	ASSERT_EQ(1u, doc->particleSystems().size());
	ASSERT_EQ(0, QDir::cleanPath(ps).compare(doc->particleSystems()[0].Found.File, Qt::CaseInsensitive)) << doc->particleSystems()[0].Found.File.toStdString();
	ASSERT_TRUE(doc->particleSystems()[0].Found.Shape) << "the load read the file whole";
	ASSERT_TRUE(waitUntil([&]() { return !doc->particleSystems()[0].Stale.isEmpty(); }, 5000)) << "the file written before the watch started was not taken";
	EXPECT_TRUE(doc->particleSystems()[0].Stale.startsWith("does not load")) << doc->particleSystems()[0].Stale.toStdString();
	const NLMTLDOC::SSceneNode *node = doc->sceneNode(doc->particleSystems()[0].SceneNode);
	ASSERT_TRUE(node);
	EXPECT_TRUE(node->ExportText.contains("the view keeps the particle system it read last")) << node->ExportText.toStdString();
	EXPECT_TRUE(f.window()->errorText().contains("keeps the particle system it read last")) << f.window()->errorText().toStdString();

	ASSERT_TRUE(replace(bytes));
	ASSERT_TRUE(waitUntil([&]() { return doc->particleSystems()[0].Revision == 1; }, 5000)) << "the file written whole again was not read";
	EXPECT_TRUE(doc->particleSystems()[0].Stale.isEmpty());
	EXPECT_TRUE(doc->sceneNode(doc->particleSystems()[0].SceneNode)->ExportText.contains("the view shows"))
	    << doc->sceneNode(doc->particleSystems()[0].SceneNode)->ExportText.toStdString();
}

// A skinned character piece: the view of the glTF the converter makes of its .max file draws the shapes the export builds, skinned
// shapes with their skin weights, without a skeleton at the pose they were skinned in, about where the view of the .max file draws
// its rigid build of them
TEST(CUTMtledGltfView, TheSkinnedShapesOfAConvertedFileAreDrawnWithoutASkeleton)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const char *file = "stuff/fyros/agents/actors/male/fy_hom_armor01.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CViewportCore &core = f.window()->viewport()->core();
	core.frameAll();
	f.settle(300);
	const NLMISC::CRGBA back = core.options().Background;
	const int maxPixels = foregroundPixels(f.frame(), QColor(back.R, back.G, back.B));
	NLMISC::CAABBox maxBox;
	ASSERT_TRUE(core.sceneBounds(maxBox));
	QString said;
	const QString gltf = convertShown(f, said);
	ASSERT_FALSE(gltf.isEmpty()) << said.toStdString();
	ASSERT_TRUE(f.openFile(gltf, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_EQ(NLMTLDOC::DocumentAssimp, doc->kind());
	uint skinned = 0;
	for (const NLMTLDOC::SDocShape &shape : doc->shapes())
		skinned += shape.Skinned && shape.Shape ? 1 : 0;
	EXPECT_LT(0u, skinned) << "the piece has no skinned shape the export builds";
	core.frameAll();
	f.settle(300);
	const int gltfPixels = foregroundPixels(f.frame(), QColor(back.R, back.G, back.B));
	EXPECT_GT(gltfPixels, 2000) << "the skinned shapes are drawn";
	NLMISC::CAABBox gltfBox;
	ASSERT_TRUE(core.sceneBounds(gltfBox));
	// (the same piece, about the same size and place: the bind pose of the skin and the rigid build of the .max file)
	EXPECT_LT((gltfBox.getCenter() - maxBox.getCenter()).norm(), 0.1f * maxBox.getRadius());
	EXPECT_NEAR(gltfBox.getRadius(), maxBox.getRadius(), 0.1f * maxBox.getRadius());
	EXPECT_GT(maxPixels, 2000);
}
