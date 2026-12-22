/**
 * \file ut_mtled_robustness.it.cpp
 * \brief What a first-time user meets: no project root, a project without a build workspace, or with
 * a damaged one, a folder of hundreds of models, a model whose textures are all missing, a sidecar
 * that cannot be written or read, models selected one after the other while they open, the window
 * closed while a model loads, and a large scene loading while the window stays alive.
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
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QListView>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>

#include "editor_app.h"
#include "editor_settings.h"
#include "integration_support.h"
#include "project.h"
#include "test_events.h"
#include "ui/document_binding.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/note_list.h"
#include "ui/notice_bar.h"
#include "ui/session_controller.h"
#include "viewport/preview_material.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/map_button.h"

#include "doc/document.h"
#include "doc/session.h"
#ifdef NL_MTLED_WITH_MAX
#include "doc/backend_max.h"
#endif

#include <nel/3d/mesh_base_instance.h>

#include <gtest/gtest.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

using namespace NLMTL;

namespace {

#define START_OR_FAIL(f)                                                \
	{                                                                   \
		QString startError;                                             \
		ASSERT_TRUE((f).start(startError)) << startError.toStdString(); \
	}

#define OPEN_OR_FAIL(f, file)                                              \
	{                                                                      \
		QString openError;                                                 \
		ASSERT_TRUE((f).open(file, openError)) << openError.toStdString(); \
	}

void writeFile(const QString &path, const QByteArray &content)
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile file(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		file.write(content);
}

} // namespace

TEST(CUTMtledRobustness, aFileInNoProjectIsRefused)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "bare/graphics/stuff/model.max");
	// the scratch folder lies in the build tree, and the build tree of a quick start (build_win32/tools) lies in its
	// project root
	if (!CProject::findRoot(scratch.path()).isEmpty())
		GTEST_SKIP() << "a folder above the build tree contains '.nel': " << CProject::findRoot(scratch.path()).toStdString();
	QSettings store(scratch.filePath("settings.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CEditorApp app(&settings, ViewportOpenGl);
	// no project stated: the file names its own, and has none; the reason names the file, the rule and the remedy
	QString error;
	EXPECT_FALSE(app.openFile(scratch.filePath("bare/graphics/stuff/model.max"), &error));
	EXPECT_TRUE(error.contains("model.max")) << error.toStdString();
	EXPECT_TRUE(error.contains("is in no project")) << error.toStdString();
	EXPECT_TRUE(error.contains("'.nel'")) << error.toStdString();
	EXPECT_TRUE(error.contains("--root")) << error.toStdString();
	EXPECT_TRUE(app.window()->errorText().contains("is in no project"));
	EXPECT_TRUE(app.window()->startMessage().contains("is in no project"));
	EXPECT_FALSE(app.documents()->initialised());
	EXPECT_EQ(app.window()->controller()->sceneState(), CSessionController::SceneNone);
	// nothing is made
	EXPECT_EQ(scratch.countNelDirectories(), 0);
}

namespace {

/// The notice of the texture folders above the view; null when there is none
SFileNotice textureFolderNotice(CEditorFixture &f)
{
	for (const SFileNotice &notice : f.window()->fileNotices()->notices())
		if (notice.Id == "textureFolderNotice")
			return notice;
	return SFileNotice();
}

} // namespace

TEST(CUTMtledRobustness, aProjectWithoutABuildWorkspace)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	writeFile(f.Project.file("props/lost.mtl"), "newmtl Bark\nKd 0.5 0.4 0.3\nmap_Kd bark.png\n");
	writeFile(f.Project.file("props/lost.obj"), "mtllib lost.mtl\no Stump\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl Bark\nf 1/1/1 2/2/1 3/3/1\n");
	f.Project.writeTexture("textures/bark.png", QColor(90, 60, 30), QColor(60, 40, 20));
	// a nel.cfg that lists the folder of the texture is not read
	writeFile(f.Project.file("nel.cfg"), "Identifier = \"NL_MTLED_ROBUSTNESS\";\nDatabaseTextureSearchPaths = {\n\t\"textures\",\n};\n");
	ASSERT_TRUE(QDir(f.Project.workspace()).removeRecursively());
	START_OR_FAIL(f);
	EXPECT_EQ(f.window()->errorText(), QString());
	// a model whose textures are found (beside it) has nothing to say
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	EXPECT_TRUE(f.target()->resolveTexture("wood.png").ok());
	EXPECT_EQ(textureFolderNotice(f).Text, QString());
	// one that is not found: said once above the view, with where the workspace is looked for and what to do behind it
	OPEN_OR_FAIL(f, "props/lost.obj");
	const SFileNotice notice = textureFolderNotice(f);
	EXPECT_EQ(notice.Text, QString("No build workspace: textures are found by their paths only, not by their names."));
	EXPECT_EQ(notice.Level, ProblemWarning);
	EXPECT_TRUE(notice.Actions.isEmpty());
	EXPECT_TRUE(notice.ToolTip.contains(QDir::toNativeSeparators(f.Project.workspace()))) << notice.ToolTip.toStdString();
	EXPECT_TRUE(notice.ToolTip.contains("Check out the leveldesign folder of the project there")) << notice.ToolTip.toStdString();
	// the workspace put there and the scene loaded again: the texture is found and the notice goes
	f.Project.writeConfig();
	OPEN_OR_FAIL(f, "props/crate.obj");
	OPEN_OR_FAIL(f, "props/lost.obj");
	EXPECT_EQ(textureFolderNotice(f).Text, QString());
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Bark")));
	EXPECT_TRUE(f.target()->resolveTexture("bark.png").ok());
	// an entry of a texture list the editor does not understand is nothing while every texture is found, and said once one is not
	f.Project.writeWorkspaceProject("common/odd", "MapSourceDirectories = [ Somewhere + \"/maps\" ]\n");
	OPEN_OR_FAIL(f, "props/crate.obj");
	EXPECT_EQ(textureFolderNotice(f).Text, QString());
	ASSERT_TRUE(QFile::remove(f.Project.file("textures/bark.png")));
	OPEN_OR_FAIL(f, "props/lost.obj");
	EXPECT_EQ(textureFolderNotice(f).Text, QString("Not all of the build workspace is understood: the folder of a texture that is not found may be missing."));
	EXPECT_TRUE(textureFolderNotice(f).ToolTip.startsWith("common/odd/directories.py:1: ")) << textureFolderNotice(f).ToolTip.toStdString();
}

TEST(CUTMtledRobustness, aModelWhoseTexturesAreAllMissing)
{
	CEditorFixture f;
	writeFile(f.Project.file("props/lost.mtl"), "newmtl Bark\nKd 0.5 0.4 0.3\nmap_Kd bark_lost.png\n\nnewmtl Moss\nKd 0.2 0.5 0.2\nmap_Kd moss_lost.png\n");
	writeFile(f.Project.file("props/lost.obj"), "mtllib lost.mtl\no Stump\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\n"
	                                            "vn 0 0 1\nusemtl Bark\nf 1/1/1 2/2/1 3/3/1\nusemtl Moss\nf 1/1/1 3/3/1 4/1/1\n");
	START_OR_FAIL(f);
	f.window()->clearError();
	OPEN_OR_FAIL(f, "props/lost.obj");
	// one line in plain words, no dialog per texture; the rules' own messages under it, for the tooltip and the log
	const QString firstLine = f.window()->errorText().section('\n', 0, 0);
	EXPECT_EQ(QString("lost.obj open: 2 errors. 2 textures of 2 materials are not found."), firstLine);
	EXPECT_TRUE(f.window()->errorText().section('\n', 1).contains("Texture 1 of 'Bark': 'bark_lost.png' is not found")) << f.window()->errorText().toStdString();
	EXPECT_TRUE(f.window()->errorText().section('\n', 1).contains("[rule")) << f.window()->errorText().toStdString();
	const TMaterialId bark = f.material("Bark");
	ASSERT_TRUE(f.controller()->selectMaterial(bark));
	// the mark on the map button, the reason in the panel, the placeholder in the view
	EXPECT_TRUE(f.rollouts()->mapButton(0)->hasError());
	EXPECT_TRUE(f.window()->materialPanel()->messageText().contains("bark_lost.png")) << f.window()->materialPanel()->messageText().toStdString();
	EXPECT_FALSE(f.window()->materialPanel()->messageText().contains("[rule")) << f.window()->materialPanel()->messageText().toStdString();
	// the panel says it in a line of its own, with the mark of an error, and has the whole of it behind the line
	const CNoteList *message = f.window()->materialPanel()->noteList();
	ASSERT_FALSE(message->lines().isEmpty());
	EXPECT_EQ(ProblemError, message->lineLevel(0));
	EXPECT_EQ(QString("Texture 1: 'bark_lost.png' is not found"), message->lines()[0]);
	EXPECT_TRUE(message->lineToolTip(0).contains("[rule")) << message->lineToolTip(0).toStdString();
	EXPECT_TRUE(message->hasDetails());
	const QVector<QPair<uint32, uint>> places = f.controller()->scene()->placesOf(bark);
	ASSERT_FALSE(places.isEmpty());
	NL3D::UInstance handle = f.window()->viewport()->core().instance(places.first().first);
	NL3D::CMeshBaseInstance *instance = dynamic_cast<NL3D::CMeshBaseInstance *>(handle.getObjectPtr());
	ASSERT_TRUE(instance);
	EXPECT_TRUE(dynamic_cast<CPlaceholderTexture *>(instance->Materials[places.first().second].getTexture(0)));
	EXPECT_EQ(ProblemError, f.window()->materialPanel()->noticeLevel());
	// the slot switched off: nothing reads its texture, and that it is not found needs no attention
	f.target()->requestEdit(CParamKey(P_bEnableSlot_1), CParamValue::fromBool(false), SInteraction::single());
	f.settle(200);
	EXPECT_EQ(ProblemInformation, f.window()->materialPanel()->noticeLevel()) << f.window()->materialPanel()->messageText().toStdString();
	EXPECT_TRUE(f.window()->materialPanel()->messageText().contains("bark_lost.png")) << f.window()->materialPanel()->messageText().toStdString();
	f.window()->undoAction()->trigger();
}

TEST(CUTMtledRobustness, aSidecarThatCannotBeWritten)
{
	CEditorFixture f;
	const QString model = f.Project.writeObjModel("props/crate.obj");
	const QString sidecar = model + ".nel.gltf";
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	f.target()->requestEdit(CParamKey(P_bTwoSided), CParamValue::fromBool(true), SInteraction::single());
	f.window()->saveAction()->trigger();
	ASSERT_TRUE(QFileInfo::exists(sidecar));
	// read-only now: the save says so and keeps the edits
	ASSERT_TRUE(QFile::setPermissions(sidecar, QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther));
	f.target()->requestEdit(CParamKey(P_bTwoSided), CParamValue::fromBool(false), SInteraction::single());
	f.window()->clearError();
	f.window()->saveAction()->trigger();
	EXPECT_TRUE(f.active()->isDirty());
	// above the view, whatever is selected, until a save goes through; the status bar does not say it twice
	CFileNoticeBar *notices = f.window()->fileNotices();
	ASSERT_TRUE(notices->hasNotice("saveNotice"));
	CFileNoticeRow *row = notices->row("saveNotice");
	EXPECT_EQ(ProblemError, row->notice().Level);
	EXPECT_TRUE(row->text()->text().startsWith("crate.obj was not saved: ")) << row->text()->text().toStdString();
	EXPECT_TRUE(row->text()->text().contains("read-only")) << row->text()->text().toStdString();
	EXPECT_FALSE(row->text()->text().contains(QDir::toNativeSeparators(f.Project.graphics()))) << row->text()->text().toStdString();
	EXPECT_TRUE(row->text()->toolTip().contains("crate.obj was not saved: ")) << row->text()->toolTip().toStdString();
	EXPECT_TRUE(f.window()->errorText().isEmpty()) << f.window()->errorText().toStdString();
	EXPECT_EQ(notices->height(), f.window()->viewportArea()->y());
	EXPECT_TRUE(f.window()->statusBar()->currentMessage().isEmpty()) << "still says of the save before: " << f.window()->statusBar()->currentMessage().toStdString();
	EXPECT_TRUE(f.window()->isWindowModified());
	// dismissed, it is said again by the next save that fails
	clickAt(row->button("dismissSaveButton"));
	EXPECT_FALSE(notices->hasNotice("saveNotice"));
	EXPECT_TRUE(f.active()->isDirty());
	f.window()->saveAction()->trigger();
	ASSERT_TRUE(notices->hasNotice("saveNotice"));
	// Save Again while nothing changed: it stays; writable again: the save goes through, and the notice goes
	clickAt(notices->row("saveNotice")->button("saveAgainButton"));
	EXPECT_TRUE(notices->hasNotice("saveNotice"));
	ASSERT_TRUE(QFile::setPermissions(sidecar, QFile::ReadOwner | QFile::WriteOwner));
	clickAt(notices->row("saveNotice")->button("saveAgainButton"));
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_FALSE(notices->hasNotice("saveNotice"));
	// an edit undone leaves nothing unsaved, and nothing to say
	ASSERT_TRUE(QFile::setPermissions(sidecar, QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther));
	f.target()->requestEdit(CParamKey(P_bTwoSided), CParamValue::fromBool(true), SInteraction::single());
	f.window()->saveAction()->trigger();
	EXPECT_TRUE(notices->hasNotice("saveNotice"));
	f.window()->undoAction()->trigger();
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_FALSE(notices->hasNotice("saveNotice"));
	ASSERT_TRUE(QFile::setPermissions(sidecar, QFile::ReadOwner | QFile::WriteOwner));
}

TEST(CUTMtledRobustness, aSidecarThatIsNotJson)
{
	CEditorFixture f;
	const QString model = f.Project.writeObjModel("props/crate.obj");
	writeFile(model + ".nel.gltf", "{ \"materials\": [ this is not json");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	// the reason and what is wrong, with every material and once in the window
	EXPECT_TRUE(f.window()->materialPanel()->messageText().contains("does not write over it")) << f.window()->materialPanel()->messageText().toStdString();
	EXPECT_TRUE(f.window()->materialPanel()->messageText().contains("is not valid JSON")) << f.window()->materialPanel()->messageText().toStdString();
	EXPECT_TRUE(f.window()->errorText().contains("is not valid JSON")) << f.window()->errorText().toStdString();
	QString reason;
	EXPECT_FALSE(f.active()->canSave(reason));
	EXPECT_FALSE(reason.isEmpty());
	EXPECT_FALSE(f.window()->saveAction()->isEnabled());
	// nothing is written over the damaged file
	EXPECT_EQ(QFileInfo(model + ".nel.gltf").size(), (qint64)QByteArray("{ \"materials\": [ this is not json").size());
}

TEST(CUTMtledRobustness, filesOpenedOneAfterTheOtherWhileTheyLoad)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/a_crate.obj");
	f.Project.writeObjModel("props/b_crate.obj");
	f.Project.writeObjModel("props/c_crate.obj");
	QDir().mkpath(f.Project.file("props"));
	ASSERT_TRUE(QFile::copy(QString(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max", f.Project.file("props/d_street.max")));
	START_OR_FAIL(f);
	// one after the other without waiting: each replaces the scene that loads, the last one is shown
	const char *names[] = { "a_crate.obj", "d_street.max", "b_crate.obj", "c_crate.obj", "d_street.max", "a_crate.obj", "c_crate.obj" };
	for (const char *name : names)
	{
		QString error;
		ASSERT_TRUE(f.window()->openFile(f.Project.file(QString("props/") + name), error)) << error.toStdString();
		EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneLoading);
		QApplication::processEvents();
	}
	const QString last = f.Project.file("props/c_crate.obj");
	ASSERT_TRUE(waitUntil([&f, &last]() { return f.active() && f.active()->path() == last; }, 60000));
	f.settle(500);
	EXPECT_EQ(f.active()->path(), last);
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneOpen);
	// the loads replaced are gone, none shows up later
	ASSERT_TRUE(waitUntil([&f]() { return f.app()->documents()->closingCount() == 0; }, 60000));
	f.settle(200);
	EXPECT_EQ(f.active()->path(), last);
	EXPECT_EQ(f.app()->documents()->documents().size(), 1u);
	EXPECT_FALSE(f.window()->windowTitle().contains("street"));
}

TEST(CUTMtledRobustness, theWindowClosedWhileAModelLoads)
{
	// a probe child running, and a .max scene loading in its thread: both end with the editor
	for (int round = 0; round < 2; ++round)
	{
		SCOPED_TRACE(round);
		std::unique_ptr<CEditorFixture> f(new CEditorFixture());
		f->Project.writeObjModel("props/crate.obj");
		QDir().mkpath(f->Project.file("props"));
		ASSERT_TRUE(QFile::copy(QString(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max", f->Project.file("props/street.max")));
		if (round == 1)
			f->app()->documents()->setProbing(false);
		START_OR_FAIL(*f);
		QString error;
		ASSERT_TRUE(f->window()->openFile(f->Project.file(round == 0 ? "props/crate.obj" : "props/street.max"), error)) << error.toStdString();
		QApplication::processEvents();
		f->window()->close();
		f.reset();
		QApplication::processEvents();
	}
}

#ifdef NL_MTLED_WITH_MAX
namespace {

/// A load that stops in the shared build of the .max backend until the test lets it go on (a hook,
/// not a timing)
std::mutex s_SlowMutex;
std::condition_variable s_SlowCondition;
int s_SlowEntered = 0;
bool s_SlowRelease = false;

void slowLoadHook()
{
	std::unique_lock<std::mutex> lock(s_SlowMutex);
	++s_SlowEntered;
	s_SlowCondition.notify_all();
	s_SlowCondition.wait(lock, [] { return s_SlowRelease; });
}

void releaseSlowLoads()
{
	{
		std::lock_guard<std::mutex> lock(s_SlowMutex);
		s_SlowRelease = true;
	}
	s_SlowCondition.notify_all();
}

bool slowLoadsEntered(int count)
{
	std::lock_guard<std::mutex> lock(s_SlowMutex);
	return s_SlowEntered >= count;
}

} // namespace

TEST(CUTMtledRobustness, theWindowClosedDuringASlowLoadAndASlowRevert)
{
	// round 0: the window closes while an open loads in its thread; round 1: while a revert does, after
	// the window showed its progress as for an open. The close waits for the load, which the test lets go
	// on once the close began
	for (int round = 0; round < 2; ++round)
	{
		SCOPED_TRACE(round);
		std::unique_ptr<CEditorFixture> f(new CEditorFixture());
		const QString street = f->Project.file("props/street.max");
		QDir().mkpath(f->Project.file("props"));
		ASSERT_TRUE(QFile::copy(QString(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max", street));
		START_OR_FAIL(*f);
		s_SlowEntered = 0;
		s_SlowRelease = false;
		QString error;
		if (round == 1)
		{
			OPEN_OR_FAIL(*f, "props/street.max");
			NLMTLDOC::CMaxBackend::setLoadHookForTests(&slowLoadHook);
			ASSERT_EQ(f->controller()->revertActive(CSessionController::UnsavedAsk, error), CSessionController::RevertLoading) << error.toStdString();
		}
		else
		{
			NLMTLDOC::CMaxBackend::setLoadHookForTests(&slowLoadHook);
			ASSERT_TRUE(f->window()->openFile(street, error)) << error.toStdString();
		}
		ASSERT_TRUE(waitUntil([]() { return slowLoadsEntered(1); }, 60000));
		NLMTLDOC::CMaxBackend::setLoadHookForTests(nullptr);
		// the window turns, and shows the load as an open
		int ticks = 0;
		QTimer timer;
		QObject::connect(&timer, &QTimer::timeout, [&ticks]() { ++ticks; });
		timer.start(5);
		EXPECT_TRUE(waitUntil([&ticks]() { return ticks >= 5; }, 30000));
		timer.stop();
		// an open loads the scene; a revert keeps the scene shown, read-only, until the new load replaces it
		EXPECT_EQ(f->controller()->sceneState(), round == 1 ? CSessionController::SceneOpen : CSessionController::SceneLoading);
		EXPECT_TRUE(f->app()->session()->isLoading(street));
		if (round == 1)
		{
			EXPECT_FALSE(f->window()->revertAction()->isEnabled());
			ASSERT_TRUE(f->target() == nullptr || !f->target()->readOnlyReason().isEmpty());
		}
		std::atomic<bool> closing(false);
		std::thread releaser([&closing]() {
			while (!closing)
				std::this_thread::yield();
			releaseSlowLoads();
		});
		closing = true;
		f->window()->close();
		f.reset();
		releaser.join();
		QApplication::processEvents();
	}
}

TEST(CUTMtledRobustness, aRevertLoadsInTheBackgroundAsAnOpen)
{
	CEditorFixture f;
	const QString street = f.Project.file("props/street.max");
	QDir().mkpath(f.Project.file("props"));
	ASSERT_TRUE(QFile::copy(QString(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max", street));
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/street.max");
	IEditorDocument *shown = f.active();
	QStringList stages;
	QObject::connect(f.app()->session(), &IDocumentSession::loadProgress, [&stages](const QString &, const QString &what) { stages << what; });
	s_SlowEntered = 0;
	s_SlowRelease = false;
	NLMTLDOC::CMaxBackend::setLoadHookForTests(&slowLoadHook);
	QString error;
	ASSERT_TRUE(shown->revert(error)) << error.toStdString();
	ASSERT_TRUE(waitUntil([]() { return slowLoadsEntered(1); }, 60000));
	NLMTLDOC::CMaxBackend::setLoadHookForTests(nullptr);
	EXPECT_FALSE(stages.isEmpty());
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneOpen) << "the scene stays shown while it loads again";
	EXPECT_TRUE(f.app()->session()->isLoading(street));
	EXPECT_EQ(f.active(), shown) << "the last load stays shown";
	releaseSlowLoads();
	f.settle();
	EXPECT_EQ(f.active(), shown);
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneOpen);
	EXPECT_TRUE(f.document()->isLoaded());
	// a file that does not load any more: the scene fails as an open does, and opening it again loads it
	QFile file(street);
	ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
	file.write("not a scene");
	file.close();
	ASSERT_TRUE(shown->revert(error)) << error.toStdString();
	ASSERT_TRUE(waitUntil([&f]() { return f.controller()->sceneState() == CSessionController::SceneFailed; }, 60000));
	EXPECT_EQ(f.controller()->scenePath(), street);
	EXPECT_EQ(f.active(), nullptr);
	EXPECT_EQ(f.app()->session()->document(street), nullptr);
	EXPECT_TRUE(f.window()->errorText().contains("street.max")) << f.window()->errorText().toStdString();
	ASSERT_TRUE(QFile::remove(street));
	ASSERT_TRUE(QFile::copy(QString(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max", street));
	OPEN_OR_FAIL(f, "props/street.max");
	EXPECT_TRUE(f.document()->isLoaded());
}
#endif

TEST(CUTMtledRobustness, aSceneLoadsWhileTheWindowStaysAlive)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(NLMTLCORPUS::Character, error)) << error.toStdString();
	START_OR_FAIL(f);
	// the scene is read and built in a thread of its own: the event loop runs meanwhile, and the
	// window says what is done
	f.app()->documents()->setProbing(false);
	int ticks = 0;
	bool sawLoading = false;
	QString stage;
	QObject::connect(f.app()->session(), &IDocumentSession::loadProgress, [&stage](const QString &, const QString &what) { stage = what; });
	QTimer timer;
	timer.setInterval(5);
	QObject::connect(&timer, &QTimer::timeout, [&]() {
		NLMTLDOC::CDocument *doc = f.app()->documents()->document(f.Project.file(NLMTLCORPUS::Character));
		if (doc && doc->loadState() == NLMTLDOC::LoadLoading)
		{
			sawLoading = true;
			++ticks;
		}
	});
	timer.start();
	ASSERT_TRUE(f.open(NLMTLCORPUS::Character, error)) << error.toStdString();
	timer.stop();
	EXPECT_TRUE(sawLoading);
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneOpen);
	EXPECT_GT(ticks, 3) << "the window's events ran while the scene loaded";
	EXPECT_TRUE(stage.contains("building")) << stage.toStdString();
	EXPECT_TRUE(f.document()->isLoaded());
}
