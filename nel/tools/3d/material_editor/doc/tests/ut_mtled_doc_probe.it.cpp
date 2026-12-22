/**
 * \file ut_mtled_doc_probe.it.cpp
 * \brief The probe: the editor's --probe mode run as a child process on a file that loads, a file
 * that does not, a file the libraries stop on (the session stays alive), a missing file; the cache
 * by path, size and modification time, its invalidation, and a cache folder that cannot be written.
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

#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <gtest/gtest.h>

#include <iostream>

#include <nel/misc/file.h>
#include <nel/pipeline/asset_paths.h>

#include "doc/document.h"
#include "doc/probe.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include "doc_test_util.h"
#include "../../../../nel_unit_test/ut_max_material_block.h"

using namespace NLMTLDOC;
using namespace MTLEDTEST;

#ifdef MTLED_EDITOR_EXE

namespace {

class CUTMtledDocProbe : public testing::Test
{
protected:
	CUTMtledDocProbe()
	    : m_Project("doc_probe")
	{
	}

	void SetUp() override
	{
		m_Good = m_Project.write("props/good.obj", objText(false));
		m_Project.write("props/model.mtl", mtlText(false));
		m_Bad = m_Project.write("props/bad.max", "this is not a max file");
		m_Cache = m_Project.scratch().dir() + "cache/probe/";
	}

	void configure(CProbe &probe, const std::string &graphics, const std::string &root = std::string())
	{
		SProbeSettings settings;
		settings.Executable = MTLED_EDITOR_EXE;
		settings.Graphics = QString::fromStdString(graphics);
		settings.Root = QString::fromStdString(root);
		settings.TimeoutMs = 120000;
		probe.setSettings(settings);
		probe.setWorkingFolder(QString::fromStdString(m_Project.scratch().dir() + "probe_work/"));
	}

	CScratchProject m_Project;
	std::string m_Good, m_Bad, m_Cache;
};

} // namespace

TEST_F(CUTMtledDocProbe, GoodBadAndMissingFiles)
{
	CProbe probe;
	configure(probe, m_Project.graphics(), m_Project.root());
	SProbeResult good = probe.run(QString::fromStdString(m_Good));
	EXPECT_EQ(SProbeResult::Ok, good.Outcome) << good.Message.toStdString() << "\n"
	                                          << good.Output.toStdString();
	EXPECT_EQ(ProbeExitOk, good.ExitCode);
	EXPECT_TRUE(good.Message.contains("2 shapes")) << good.Message.toStdString();
	EXPECT_FALSE(good.FromCache);
	SProbeResult bad = probe.run(QString::fromStdString(m_Bad));
	EXPECT_EQ(SProbeResult::Failed, bad.Outcome) << bad.Output.toStdString();
	EXPECT_EQ(ProbeExitFailed, bad.ExitCode);
	EXPECT_TRUE(bad.Message.contains("cannot be read as a .max file")) << bad.Message.toStdString();
	SProbeResult missing = probe.run(QString::fromStdString(m_Project.graphics() + "/props/missing.max"));
	EXPECT_EQ(SProbeResult::Failed, missing.Outcome);
	EXPECT_TRUE(missing.Message.contains("does not exist")) << missing.Message.toStdString();
	// A program that does not exist
	SProbeSettings settings = probe.settings();
	settings.Executable = QString::fromStdString(m_Project.scratch().dir() + "no_such_editor.exe");
	probe.setSettings(settings);
	SProbeResult none = probe.run(QString::fromStdString(m_Bad));
	EXPECT_EQ(SProbeResult::NotStarted, none.Outcome);
}

TEST_F(CUTMtledDocProbe, TheConfigurationOfTheGraphicsFolderIsNotRead)
{
	// a nel.cfg the reader of NeL's configuration files refuses, with the line ends of Windows, for each of which that reader
	// writes a carriage return: the child does not read the file, and the probe's line is as without it
	m_Project.write("nel.cfg", "Identifier = \"NL_UT_CRLF\"\r\nDatabaseTextureSearchPaths = { \"props\" ;\r\n");
	CProbe probe;
	configure(probe, m_Project.graphics(), m_Project.root());
	SProbeResult good = probe.run(QString::fromStdString(m_Good));
	EXPECT_EQ(SProbeResult::Ok, good.Outcome) << good.Message.toStdString() << "\n"
	                                          << good.Output.toStdString();
	EXPECT_TRUE(good.Message.contains("2 shapes")) << good.Message.toStdString();
#ifdef NL_MTLED_WITH_MAX
	// a .max file without a sidecar or a referenced file: the probe's line is its first
	std::string bytes;
	ASSERT_TRUE(readFileBytes(std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max", bytes));
	const std::string street = m_Project.write("props/street.max", bytes);
	SProbeResult max = probe.run(QString::fromStdString(street));
	EXPECT_EQ(SProbeResult::Ok, max.Outcome) << max.Message.toStdString() << "\n"
	                                         << max.Output.toStdString();
	EXPECT_TRUE(max.Message.contains("8 shapes")) << max.Message.toStdString();
#endif
}

TEST_F(CUTMtledDocProbe, CacheByPathSizeAndTime)
{
	CProbe probe;
	configure(probe, m_Project.graphics(), m_Project.root());
	probe.setCacheFolder(QString::fromStdString(m_Cache));
	const QString good = QString::fromStdString(m_Good);
	SProbeResult first = probe.run(good);
	ASSERT_TRUE(first.ok()) << first.Message.toStdString();
	EXPECT_FALSE(first.FromCache);
	SProbeResult second = probe.run(good);
	EXPECT_TRUE(second.ok());
	EXPECT_TRUE(second.FromCache);
	// On disk: another probe object finds it
	{
		CProbe other;
		configure(other, m_Project.graphics(), m_Project.root());
		other.setCacheFolder(QString::fromStdString(m_Cache));
		SProbeResult cached;
		EXPECT_TRUE(other.cachedResult(good, cached));
		EXPECT_TRUE(cached.ok());
		// Other settings are another key
		SProbeSettings settings = other.settings();
		settings.AllGeometryNodes = true;
		other.setSettings(settings);
		EXPECT_FALSE(other.cachedResult(good, cached));
	}
	// The file changes: probed again
	m_Project.write("props/good.obj", objText(false) + "# changed\n");
	QFile file(good);
	ASSERT_TRUE(file.open(QIODevice::ReadWrite));
	ASSERT_TRUE(file.setFileTime(QDateTime::currentDateTime().addSecs(10), QFileDevice::FileModificationTime));
	file.close();
	SProbeResult cached;
	EXPECT_FALSE(probe.cachedResult(good, cached));
	SProbeResult third = probe.run(good);
	EXPECT_TRUE(third.ok());
	EXPECT_FALSE(third.FromCache);
	EXPECT_TRUE(probe.run(good).FromCache);
	probe.forget(good);
	EXPECT_FALSE(probe.cachedResult(good, cached));
	// A failure is kept for the session (its cause may pass): not on disk
	EXPECT_FALSE(probe.run(QString::fromStdString(m_Bad)).FromCache);
	SProbeResult badAgain = probe.run(QString::fromStdString(m_Bad));
	EXPECT_TRUE(badAgain.FromCache);
	EXPECT_EQ(SProbeResult::Failed, badAgain.Outcome);
	{
		CProbe other;
		configure(other, m_Project.graphics(), m_Project.root());
		other.setCacheFolder(QString::fromStdString(m_Cache));
		SProbeResult notKept;
		EXPECT_FALSE(other.cachedResult(QString::fromStdString(m_Bad), notKept)) << "a failure is not kept for the next session";
	}
	EXPECT_TRUE(probe.cacheError().isEmpty());
}

TEST_F(CUTMtledDocProbe, AResultHoldsWhileTheFilesTheLoadUsedAreAsTheyWere)
{
	// the sidecar of a generic model is read with it: a sidecar that appears or changes is another load
	CProbe probe;
	configure(probe, m_Project.graphics(), m_Project.root());
	probe.setCacheFolder(QString::fromStdString(m_Cache));
	const QString good = QString::fromStdString(m_Good);
	SProbeResult first = probe.run(good);
	ASSERT_TRUE(first.ok()) << first.Message.toStdString();
	ASSERT_EQ(1, first.Uses.size());
	EXPECT_EQ(QString::fromStdString(sidecarPathOf(m_Good)), first.Uses[0]);
	EXPECT_TRUE(probe.run(good).FromCache);
	{
		QFile sidecar(QString::fromStdString(sidecarPathOf(m_Good)));
		ASSERT_TRUE(sidecar.open(QIODevice::WriteOnly));
		sidecar.write("{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Wood\"}]}");
	}
	SProbeResult cached;
	EXPECT_FALSE(probe.cachedResult(good, cached)) << "the sidecar appeared";
	{
		CProbe other;
		configure(other, m_Project.graphics(), m_Project.root());
		other.setCacheFolder(QString::fromStdString(m_Cache));
		EXPECT_FALSE(other.cachedResult(good, cached)) << "the record on disk checks the sidecar too";
	}
	SProbeResult again = probe.run(good);
	EXPECT_TRUE(again.ok()) << again.Message.toStdString();
	EXPECT_FALSE(again.FromCache);
	EXPECT_TRUE(probe.run(good).FromCache);
}

TEST_F(CUTMtledDocProbe, TheChildWritesNothingBesideTheModelOrInTheCurrentFolder)
{
	// the editor's current folder may be the folder of the model it opens (the graphics folder): the
	// child neither logs there nor leaves the files of a stop of the libraries there
	const QString models = QString::fromStdString(m_Project.graphics() + "/props");
	const std::string stopped = m_Project.write("props/stopped.obj", objText(false));
	const QStringList before = QDir(models).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
	const QString current = QDir::currentPath();
	ASSERT_TRUE(QDir::setCurrent(models));
	CProbe probe;
	configure(probe, m_Project.graphics(), m_Project.root());
	SProbeResult good = probe.run(QString::fromStdString(m_Good));
	EXPECT_TRUE(good.ok()) << good.Message.toStdString();
	// a child the libraries stop (the switch of the tests)
	qputenv(ProbeStopVariable, "1");
	SProbeResult stop = probe.run(QString::fromStdString(stopped));
	qunsetenv(ProbeStopVariable);
	EXPECT_EQ(SProbeResult::Crashed, stop.Outcome) << stop.Message.toStdString();
	QDir::setCurrent(current);
	EXPECT_EQ(before, QDir(models).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name))
	    << "files appeared beside the model";
}

TEST_F(CUTMtledDocProbe, ACacheFolderThatCannotBeWritten)
{
	// A file where the folder should be
	const std::string blocker = m_Project.scratch().write("blocker", "x");
	CProbe probe;
	configure(probe, m_Project.graphics(), m_Project.root());
	probe.setCacheFolder(QString::fromStdString(blocker + "/probe"));
	int problems = 0;
	QObject::connect(&probe, &CProbe::cacheProblem, [&problems](const QString &) { ++problems; });
	const QString good = QString::fromStdString(m_Good);
	EXPECT_TRUE(probe.run(good).ok());
	EXPECT_EQ(1, problems);
	EXPECT_FALSE(probe.cacheError().isEmpty());
	// Kept in memory, reported once
	EXPECT_TRUE(probe.run(good).FromCache);
	EXPECT_TRUE(probe.run(QString::fromStdString(m_Bad)).Outcome == SProbeResult::Failed);
	EXPECT_EQ(1, problems);
}

/// A glTF nested deeper than the import takes (MeshUtilsMaxGltfNesting) is refused before assimp reads it: the probe
/// child says so with the reason, well within its time limit, and so does a load without a probe.
TEST_F(CUTMtledDocProbe, AGltfNestedTooDeep)
{
	std::string deep = "1";
	for (int i = 0; i < 30; ++i)
		deep = "{\"a\":" + deep + "}";
	const std::vector<int> meshMaterials(1, 0);
	const std::string model = m_Project.write("props/deep.gltf", gltfText("{\"name\":\"A\",\"mesh\":0,\"extras\":" + deep + "}", "{\"name\":\"Wood\"}", meshMaterials, "0"));
	CProbe probe;
	configure(probe, m_Project.graphics(), m_Project.root());
	QElapsedTimer timer;
	timer.start();
	const SProbeResult result = probe.run(QString::fromStdString(model));
	EXPECT_EQ(SProbeResult::Failed, result.Outcome) << result.Message.toStdString() << "\n"
	                                                << result.Output.toStdString();
	EXPECT_TRUE(result.Message.contains("nests")) << result.Message.toStdString();
	EXPECT_LT(timer.elapsed(), 60000);
	// a load without a probe
	{
		CSession session;
		ASSERT_TRUE(m_Project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
		ASSERT_TRUE(doc);
		EXPECT_EQ(LoadFailed, doc->loadState());
		EXPECT_TRUE(doc->lastMessage().contains("nests")) << doc->lastMessage().toStdString();
	}
	// the session's probe, as the window opens a file
	CSession session;
	ASSERT_TRUE(m_Project.initSession(session, true));
	session.setProbeExecutable(MTLED_EDITOR_EXE);
	session.setProbeCacheFolder(QString::fromStdString(m_Cache));
	CDocument *doc = session.open(QString::fromStdString(model), OpenBlocking);
	ASSERT_TRUE(doc);
	EXPECT_EQ(LoadFailed, doc->loadState());
	EXPECT_TRUE(doc->lastMessage().contains("nests")) << doc->lastMessage().toStdString();
}

TEST_F(CUTMtledDocProbe, TheSessionProbesBeforeItLoads)
{
	CSession session;
	ASSERT_TRUE(m_Project.initSession(session, true));
	session.setProbeExecutable(MTLED_EDITOR_EXE);
	session.setProbeCacheFolder(QString::fromStdString(m_Cache));
	// Blocking
	CDocument *good = session.open(QString::fromStdString(m_Good), OpenBlocking);
	ASSERT_TRUE(good);
	EXPECT_TRUE(good->isLoaded()) << good->lastMessage().toStdString();
	CDocument *bad = session.open(QString::fromStdString(m_Bad), OpenBlocking);
	ASSERT_TRUE(bad);
	EXPECT_EQ(LoadFailed, bad->loadState());
	EXPECT_TRUE(bad->lastMessage().contains("cannot be read")) << bad->lastMessage().toStdString();
	session.close(good);
	session.close(bad);
	// From the event loop: probing first, then loaded
	CDocument *later = session.open(QString::fromStdString(m_Good));
	ASSERT_TRUE(later);
	EXPECT_EQ(LoadProbing, later->loadState());
	bool loaded = false;
	QObject::connect(later, &CDocument::loaded, [&loaded]() { loaded = true; });
	EXPECT_TRUE(waitFor([&loaded]() { return loaded; }, 120000));
	EXPECT_TRUE(later->isLoaded());
	session.close(later);
	// Not cached: a child process runs
	m_Project.write("props/second.obj", objText(false));
	CDocument *async = session.open(QString::fromStdString(m_Project.graphics() + "/props/second.obj"));
	ASSERT_TRUE(async);
	EXPECT_EQ(LoadProbing, async->loadState());
	EXPECT_TRUE(session.probe()->running(async->path()));
	// the probe, then the load in a thread of its own, as for a .max file
	EXPECT_TRUE(waitFor([async]() { return async->loadState() != LoadProbing; }, 120000));
	EXPECT_TRUE(waitFor([async]() { return !async->isLoading(); }, 120000));
	EXPECT_TRUE(async->isLoaded()) << async->lastMessage().toStdString();
}

TEST_F(CUTMtledDocProbe, AFileTheLibrariesStopOn)
{
	// the switch of the tests stops the child as the libraries do on a file (nlerror or an assertion)
	const std::string stopped = m_Project.write("props/stopped.obj", objText(false));
	CSession session;
	session.setProbing(true);
	ASSERT_TRUE(session.useProject(QString::fromStdString(m_Project.root()), QString::fromStdString(m_Project.graphics())));
	session.setProbeExecutable(MTLED_EDITOR_EXE);
	qputenv(ProbeStopVariable, "1");
	SProbeResult result = session.probe()->run(QString::fromStdString(stopped));
	EXPECT_EQ(SProbeResult::Crashed, result.Outcome) << result.Message.toStdString();
	// no line of the probe, an exit code of their own
	EXPECT_NE(ProbeExitOk, result.ExitCode);
	EXPECT_NE(ProbeExitFailed, result.ExitCode);
	EXPECT_TRUE(result.Message.contains("exit code")) << result.Message.toStdString();
	// The session opens it as a failed document and goes on
	CDocument *doc = session.open(QString::fromStdString(stopped), OpenBlocking);
	qunsetenv(ProbeStopVariable);
	ASSERT_TRUE(doc);
	EXPECT_EQ(LoadFailed, doc->loadState());
	EXPECT_TRUE(doc->lastMessage().contains("would stop the editor")) << doc->lastMessage().toStdString();
	EXPECT_TRUE(doc->nodeIds().empty());
	CDocument *next = session.open(QString::fromStdString(m_Good), OpenBlocking);
	ASSERT_TRUE(next);
	EXPECT_TRUE(next->isLoaded()) << next->lastMessage().toStdString();
	EXPECT_FALSE(next->nodeIds().empty());
}

// A file whose NeL materials do not match the definition it stores: a copy of ma_hof_armor01.max whose 25 materials do
// not hold its block 'slot6' (materialsWithoutBlockCopy; a file of the graphics folder of an older time had them so, and
// the values a reader by position took from them stopped NeL in the load before the definition was checked). The child
// of the probe opens it, and so does the session: each such material is built as the default material and marked
TEST_F(CUTMtledDocProbe, AFileWhoseMaterialsDoNotMatchTheirDefinitionOpens)
{
	const std::string graphics = graphicsDir();
	if (graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const std::string root = NLPIPELINE::CAssetPaths::findProjectRoot(graphics);
	const std::string file = m_Project.scratch().dir() + "ma_hof_armor01.max";
	uint changed = 0;
	std::string why;
	ASSERT_TRUE(NLUTPIPELINE::materialsWithoutBlockCopy(graphics + "stuff/matis/agents/actors/female/ma_hof_armor01.max", file, "slot6", changed, why)) << why;
	EXPECT_EQ(25u, changed);
	CSession session;
	session.setProbing(true);
	ASSERT_TRUE(session.useProject(QString::fromStdString(root), QString::fromStdString(graphics)));
	session.setProbeExecutable(MTLED_EDITOR_EXE);
	SProbeResult result = session.probe()->run(QString::fromStdString(file));
	EXPECT_EQ(SProbeResult::Ok, result.Outcome) << result.Message.toStdString();
	CDocument *doc = session.open(QString::fromStdString(file), OpenBlocking);
	ASSERT_TRUE(doc);
	EXPECT_TRUE(doc->isLoaded()) << doc->lastMessage().toStdString();
	uint marked = 0;
	const std::vector<TNodeId> ids = doc->nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const std::vector<SProblem> &problems = doc->node(ids[i])->problems();
		for (size_t p = 0; p < problems.size(); ++p)
			if (problems[p].Text.contains("does not match the NeL Material definition stored in the file"))
			{
				++marked;
				break;
			}
	}
	EXPECT_EQ(25u, marked);
}

#endif
