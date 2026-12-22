/**
 * \file ut_mtled_ctrl.it.cpp
 * \brief The method groups app, project, doc, material and view of the control endpoint, its events,
 * what it refuses while its content is untrusted and its lease, on the editor running in the test process with a real session:
 * generated models, the repository's street.max, and with NEL_GRAPHICS_DIR files of the graphics
 * checkout. Every step goes through the endpoint, from a client on a thread of its own.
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
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QLabel>
#include <QPlainTextEdit>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>
#include <QThread>
#include <QToolButton>

#include "doc/path_text.h"
#include "ctrl/ctrl_method.h"
#include "ctrl_test_support.h"
#include "doc/document.h"
#include "doc/node_props.h"
#include "doc/export_tools.h"
#include "doc/user_folders.h"
#include "integration_support.h"
#include "ui/lighting_controller.h"
#include "shared_widgets/command_log.h"
#include "ui/main_window.h"
#include "ui/scene_file_commands.h"
#include "ui/scene_panel.h"
#include "ui/session_controller.h"
#include "viewport/viewport_widget.h"
#include "viewport/zone_light_preview.h"

#ifdef NL_MTLED_WITH_MAX
#include "doc/backend_max.h"

#include "../../../pipeline_max/max_document.h"
#include "../../../pipeline_max/scene.h"
#include "../../../pipeline_max/builtin/nel_objects.h"
#include "../../../pipeline_max/builtin/param_block_2.h"
#include "../../../pipeline_max_export_common/max_scene.h"
#endif

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/json.h>
#include <nel/misc/time_nl.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <set>
#include <thread>

using NLMISC::CJsonValue;

namespace {

/// A call that must succeed; its result
CJsonValue ok(CCtrlTestClient &client, const std::string &method, const CJsonValue &args = CJsonValue(), int timeoutMs = 60000)
{
	const SCtrlAnswer answer = client.call(method, args, timeoutMs);
	EXPECT_TRUE(answer.Ok) << method << " " << args.toString() << ": " << answer.Error;
	return answer.Result;
}

/// A call that must fail; its error
std::string refused(CCtrlTestClient &client, const std::string &method, const CJsonValue &args = CJsonValue())
{
	const SCtrlAnswer answer = client.call(method, args);
	EXPECT_FALSE(answer.Ok) << method << " " << args.toString() << " was not refused: " << answer.Result.toString();
	return answer.Error;
}

/// The material of a name in material.tree
uint64 materialId(const CJsonValue &tree, const std::string &name)
{
	const CJsonValue &materials = tree.get("materials");
	for (uint i = 0; i < materials.size(); ++i)
	{
		if (materials.at(i).get("name").getString() == name)
			return (uint64)materials.at(i).get("id").getInt(0);
	}
	return 0;
}

const CJsonValue &paramOf(const CJsonValue &get, const std::string &name)
{
	const CJsonValue &params = get.get("params");
	for (uint i = 0; i < params.size(); ++i)
	{
		if (params.at(i).get("name").getString() == name)
			return params.at(i);
	}
	return CJsonValue::null();
}

/// The events of kinds since an index, waiting up to waitMs for a first one
CJsonValue events(CCtrlTestClient &client, const std::vector<std::string> &kinds, uint64 from, int waitMs)
{
	CJsonValue args = CJsonValue::object();
	CJsonValue list = CJsonValue::array();
	for (const std::string &kind : kinds)
		list.push(CJsonValue(kind));
	args.set("kinds", list);
	args.set("from_idx", from);
	args.set("wait_ms", (sint32)waitMs);
	return ok(client, "ctrl.events", args, waitMs + 10000).get("events");
}

uint64 nextEvent(CCtrlTestClient &client)
{
	return (uint64)ok(client, "ctrl.events", json("{\"last\": 1}")).get("next_idx").getInt(1);
}

bool hasEvent(const CJsonValue &list, const std::string &kind, const std::string &contains = std::string())
{
	for (uint i = 0; i < list.size(); ++i)
	{
		if (list.at(i).get("kind").getString() == kind && (contains.empty() || list.at(i).get("data").toString().find(contains) != std::string::npos))
			return true;
	}
	return false;
}

#ifdef NL_MTLED_WITH_MAX
/// A load that stops in the .max backend, in its thread, until the test lets it go on: what the endpoint says
/// while a load runs is looked at without racing the load (a hook, not a timing)
std::mutex s_HeldMutex;
std::condition_variable s_HeldCondition;
int s_HeldEntered = 0;
bool s_HeldRelease = false;

void heldLoadHook()
{
	std::unique_lock<std::mutex> lock(s_HeldMutex);
	++s_HeldEntered;
	s_HeldCondition.notify_all();
	s_HeldCondition.wait(lock, [] { return s_HeldRelease; });
}

void holdLoads()
{
	std::lock_guard<std::mutex> lock(s_HeldMutex);
	s_HeldEntered = 0;
	s_HeldRelease = false;
}

bool waitHeld(int msecs)
{
	std::unique_lock<std::mutex> lock(s_HeldMutex);
	return s_HeldCondition.wait_for(lock, std::chrono::milliseconds(msecs), [] { return s_HeldEntered > 0; });
}

void releaseLoads()
{
	{
		std::lock_guard<std::mutex> lock(s_HeldMutex);
		s_HeldRelease = true;
	}
	s_HeldCondition.notify_all();
}
#endif

QImage screenshot(CCtrlTestClient &client, const CJsonValue &args = CJsonValue())
{
	const SCtrlAnswer answer = client.call("view.screenshot", args);
	EXPECT_TRUE(answer.Ok) << answer.Error;
	if (!answer.Ok || answer.Data.empty())
		return QImage();
	EXPECT_EQ(answer.Data[0].first, "image/png");
	return decodeImage(answer.Data[0].second);
}

} // namespace

// ---------------------------------------------------------------------------------------------

TEST(MtledCtrl, AppProjectAndDocuments)
{
	CCtrlFixture f;
	f.Editor.Project.writeObjModel("models/crate.obj");
	f.Editor.Project.writeGltfModel("models/quads.gltf");
	f.Editor.Project.writeTexture("textures/stone.png", QColor(90, 90, 90), QColor(140, 140, 140));
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		EXPECT_EQ(client.hello().get("kind").getString(), "nl_material_editor");
		EXPECT_TRUE(client.hello().get("trusted").getBool());

		const CJsonValue info = ok(client, "app.info");
		EXPECT_EQ(info.get("program").getString(), "nl_material_editor");
		EXPECT_TRUE(info.get("trusted").getBool());
		EXPECT_TRUE(info.get("offscreen").getBool());
		CJsonValue state = ok(client, "app.state");
		EXPECT_TRUE(state.get("scene").isNull()) << state.toString();
		EXPECT_FALSE(state.get("busy").getBool());
		// the fixture states the project (--root): it holds every file of the run
		EXPECT_FALSE(state.get("project_follows_opened_file").getBool());
		EXPECT_TRUE(state.get("project").get("stated").getBool());
		EXPECT_FALSE(state.get("project").get("graphics").getString().empty());
		EXPECT_TRUE(ok(client, "app.settings").get("store").getString().find("settings.ini") != std::string::npos);

		EXPECT_EQ(ok(client, "project.info").get("problem").getString(), "");
		const CJsonValue list = ok(client, "project.list", json("{\"folder\": \"models\"}"));
		ASSERT_EQ(list.get("models").size(), 2u) << list.toString();
		EXPECT_EQ(list.get("models").at(0).get("state").getString(), "closed");
		const CJsonValue found = ok(client, "project.search", json("{\"pattern\": \"crate\"}"));
		ASSERT_EQ(found.get("models").size(), 1u) << found.toString();
		EXPECT_EQ(found.get("models").at(0).get("path").getString(), "models/crate.obj");
		EXPECT_TRUE(found.get("complete").getBool());
		EXPECT_EQ(ok(client, "project.search", json("{\"pattern\": \"*.gltf\"}")).get("models").size(), 1u);
		EXPECT_TRUE(refused(client, "project.list", json("{\"folder\": \"../..\"}")).find("outside the graphics folder") != std::string::npos);

		const uint64 from = nextEvent(client);
		const CJsonValue opened = ok(client, "doc.open", json("{\"path\": \"models/crate.obj\", \"timeout_ms\": 60000}"), 70000);
		EXPECT_TRUE(opened.get("loaded").getBool());
		EXPECT_TRUE(opened.get("active").getBool());
		// Wood and Stone; the default material the importer adds, which no face uses, is not listed
		EXPECT_EQ(opened.get("materials").getInt(0), 2);
		const CJsonValue seen = events(client, std::vector<std::string> { "load_started", "document_opened", "document_activated" }, from, 0);
		EXPECT_TRUE(hasEvent(seen, "document_opened", "crate.obj")) << seen.toString();
		EXPECT_TRUE(hasEvent(seen, "document_activated", "crate.obj")) << seen.toString();

		state = ok(client, "app.state");
		EXPECT_EQ(state.get("active").getString(), "models/crate.obj");
		EXPECT_EQ(state.get("scene").get("path").getString(), "models/crate.obj");
		EXPECT_EQ(state.get("scene").get("state").getString(), "open");
		EXPECT_EQ(state.get("scene").get("load_state").getString(), "loaded");
		// the methods of several open models went with them
		EXPECT_TRUE(refused(client, "doc.list").find("no method 'doc.list'") != std::string::npos);
		EXPECT_TRUE(refused(client, "doc.activate", json("{\"path\": \"models/crate.obj\"}")).find("no method 'doc.activate'") != std::string::npos);
		const CJsonValue capabilities = ok(client, "doc.capabilities");
		EXPECT_TRUE(capabilities.get("can_save").getBool()) << capabilities.toString();
		EXPECT_FALSE(capabilities.get("capabilities").get("rename").get("available").getBool());
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(-1), 0);
		EXPECT_TRUE(refused(client, "doc.undo").find("nothing to undo") != std::string::npos);
		EXPECT_TRUE(refused(client, "doc.open", json("{\"path\": \"models/none.obj\"}")).find("is not a file") != std::string::npos);
		EXPECT_TRUE(refused(client, "doc.open", json("{\"path\": \"textures/stone.png\"}")).find("not a model file") != std::string::npos);

		// another file replaces the scene; the one asked for again answers at once; then the crate again
		const CJsonValue other = ok(client, "doc.open", json("{\"path\": \"models/quads.gltf\"}"), 70000);
		EXPECT_TRUE(other.get("active").getBool());
		EXPECT_EQ(ok(client, "app.state").get("active").getString(), "models/quads.gltf");
		EXPECT_EQ(ok(client, "doc.open", json("{\"path\": \"models/quads.gltf\"}")).get("waited_ms").getInt(-1) < 1000, true);
		EXPECT_TRUE(refused(client, "doc.close", json("{\"path\": \"models/crate.obj\"}")).find("is not the open scene") != std::string::npos);
		ok(client, "doc.open", json("{\"path\": \"models/crate.obj\"}"), 70000);
		EXPECT_EQ(ok(client, "app.state").get("active").getString(), "models/crate.obj");

		// an edit, saved into the scratch project
		const CJsonValue tree = ok(client, "material.tree");
		const uint64 wood = materialId(tree, "Wood");
		ASSERT_NE(wood, 0u) << tree.toString();
		CJsonValue args = CJsonValue::object().set("material", wood).set("values", json("{\"cDiffuse\": [1, 0, 0]}"));
		const uint64 dirtyFrom = nextEvent(client);
		ok(client, "material.set", args);
		EXPECT_TRUE(hasEvent(events(client, std::vector<std::string> { "dirty_changed" }, dirtyFrom, 5000), "dirty_changed", "true"));
		EXPECT_TRUE(ok(client, "app.state").get("scene").get("dirty").getBool());
		// another file while the scene has unsaved edits: refused with the reason, never a dialog; the scene stays
		const SCtrlAnswer kept = client.call("doc.open", json("{\"path\": \"models/quads.gltf\"}"));
		EXPECT_FALSE(kept.Ok);
		EXPECT_TRUE(kept.Error.find("has unsaved edits") != std::string::npos) << kept.Error;
		EXPECT_EQ(ok(client, "app.state").get("active").getString(), "models/crate.obj");
		EXPECT_TRUE(refused(client, "doc.close").find("has unsaved edits") != std::string::npos);
		// the model's NeL metadata sidecar, as the document names it
		const std::string sidecarName = ok(client, "doc.capabilities").get("sidecar").getString();
		ASSERT_FALSE(sidecarName.empty());
		const QString sidecar = f.Editor.Project.file(QString::fromStdString(sidecarName));
		EXPECT_FALSE(QFileInfo::exists(sidecar));
		const CJsonValue saved = ok(client, "doc.save");
		EXPECT_TRUE(saved.get("written").getBool()) << saved.toString();
		EXPECT_FALSE(saved.get("dirty").getBool());
		EXPECT_EQ(saved.get("sidecar").getString(), sidecarName);
		EXPECT_EQ(saved.get("files").at(0).getString(), sidecarName) << saved.toString();
		EXPECT_TRUE(QFileInfo::exists(sidecar));
		EXPECT_EQ(ok(client, "doc.undo_stack").get("clean_index").getInt(-1), 1);

		// the file changed on disk: the window's question, answered through the endpoint
		EXPECT_FALSE(ok(client, "doc.check_disk").get("changed_on_disk").getBool());
		QThread::msleep(1100);
		{
			QFile file(sidecar);
			ASSERT_TRUE(file.open(QIODevice::Append));
			file.write("\n");
		}
		EXPECT_EQ(ok(client, "app.state").get("notices").size(), 0u);
		EXPECT_TRUE(ok(client, "doc.check_disk").get("changed_on_disk").getBool());
		// the notice above the view: in the state, and with its text and its buttons in the tree of the widgets
		const CJsonValue notices = ok(client, "app.state").get("notices");
		ASSERT_EQ(notices.size(), 1u) << notices.toString();
		EXPECT_EQ(notices.at(0).get("name").getString(), "diskNotice");
		EXPECT_EQ(notices.at(0).get("level").getString(), "warning");
		EXPECT_EQ(notices.at(0).get("text").getString(), "crate.obj changed on disk; it has no edits here.");
		ASSERT_EQ(notices.at(0).get("actions").size(), 2u) << notices.toString();
		EXPECT_EQ(notices.at(0).get("actions").at(0).get("name").getString(), "reloadButton");
		EXPECT_TRUE(notices.at(0).get("actions").at(0).get("enabled").getBool());
		EXPECT_FALSE(notices.at(0).get("actions").at(1).get("enabled").getBool());
		const std::string barTree = ok(client, "ui.tree", json("{\"root\": \"fileNotices\"}")).toString();
		for (const char *part : { "diskNoticeText", "crate.obj changed on disk", "reloadButton", "overwriteButton", "Load the file again from disk" })
			EXPECT_NE(barTree.find(part), std::string::npos) << part << ": " << barTree;
		EXPECT_TRUE(refused(client, "ui.click", json("{\"name\": \"overwriteButton\"}")).find("disabled") != std::string::npos);
		const CJsonValue reloaded = ok(client, "doc.resolve_disk_change", json("{\"action\": \"reload\"}"));
		EXPECT_FALSE(reloaded.get("dropped_edits").getBool());
		EXPECT_EQ(ok(client, "app.state").get("notices").size(), 0u);
		// pressed as a user presses it
		QThread::msleep(1100);
		{
			QFile file(sidecar);
			ASSERT_TRUE(file.open(QIODevice::Append));
			file.write("\n");
		}
		EXPECT_TRUE(ok(client, "doc.check_disk").get("changed_on_disk").getBool());
		ok(client, "ui.click", json("{\"name\": \"reloadButton\"}"));
		for (int i = 0; i < 100 && (ok(client, "app.state").get("busy").getBool() || ok(client, "app.state").get("notices").size() != 0); ++i)
			QThread::msleep(100);
		EXPECT_EQ(ok(client, "app.state").get("notices").size(), 0u);
		EXPECT_FALSE(ok(client, "doc.check_disk").get("changed_on_disk").getBool());
		EXPECT_TRUE(refused(client, "doc.resolve_disk_change", json("{\"action\": \"overwrite\"}")).find("did not change on disk") != std::string::npos);

		// an edit over a file that changed since: the save refuses, the overwrite writes it
		const uint64 woodAgain = materialId(ok(client, "material.tree"), "Wood");
		ok(client, "material.set", CJsonValue::object().set("material", woodAgain).set("values", json("{\"bTwoSided\": true}")));
		QThread::msleep(1100);
		{
			QFile file(sidecar);
			ASSERT_TRUE(file.open(QIODevice::Append));
			file.write("\n");
		}
		const SCtrlAnswer conflict = client.call("doc.save");
		EXPECT_FALSE(conflict.Ok);
		EXPECT_TRUE(conflict.Error.find("doc.resolve_disk_change") != std::string::npos) << conflict.Error;
		EXPECT_TRUE(conflict.Result.get("changed_on_disk").getBool()) << conflict.Result.toString();
		const CJsonValue overwritten = ok(client, "doc.resolve_disk_change", json("{\"action\": \"overwrite\"}"));
		EXPECT_FALSE(overwritten.get("dirty").getBool()) << overwritten.toString();
		EXPECT_FALSE(ok(client, "doc.check_disk").get("changed_on_disk").getBool());

		// an edited scene whose file changed on disk: reload refuses without discard (the edits stay, no question is
		// asked), drops them with it
		ok(client, "material.set", CJsonValue::object().set("material", materialId(ok(client, "material.tree"), "Wood")).set("values", json("{\"bTwoSided\": false}")));
		QThread::msleep(1100);
		{
			QFile file(sidecar);
			ASSERT_TRUE(file.open(QIODevice::Append));
			file.write("\n");
		}
		EXPECT_TRUE(ok(client, "doc.check_disk").get("changed_on_disk").getBool());
		const std::string reloadKept = refused(client, "doc.resolve_disk_change", json("{\"action\": \"reload\"}"));
		EXPECT_TRUE(reloadKept.find("unsaved edits") != std::string::npos && reloadKept.find("discard") != std::string::npos) << reloadKept;
		EXPECT_TRUE(ok(client, "app.state").get("scene").get("dirty").getBool());
		const CJsonValue reloadDropped = ok(client, "doc.resolve_disk_change", json("{\"action\": \"reload\", \"discard\": true}"));
		EXPECT_TRUE(reloadDropped.get("dropped_edits").getBool()) << reloadDropped.toString();
		EXPECT_FALSE(ok(client, "app.state").get("scene").get("dirty").getBool());
		EXPECT_FALSE(ok(client, "doc.check_disk").get("changed_on_disk").getBool());
		// an edited scene reverted: the same (the file holds two-sided since the overwrite)
		ok(client, "material.set", CJsonValue::object().set("material", materialId(ok(client, "material.tree"), "Wood")).set("values", json("{\"bTwoSided\": false}")));
		ASSERT_TRUE(ok(client, "app.state").get("scene").get("dirty").getBool());
		const std::string revertKept = refused(client, "doc.revert");
		EXPECT_TRUE(revertKept.find("unsaved edits") != std::string::npos && revertKept.find("discard") != std::string::npos) << revertKept;
		EXPECT_TRUE(ok(client, "app.state").get("scene").get("dirty").getBool());
		const CJsonValue revertDropped = ok(client, "doc.revert", json("{\"discard\": true}"));
		EXPECT_TRUE(revertDropped.get("dropped_edits").getBool()) << revertDropped.toString();
		EXPECT_FALSE(ok(client, "app.state").get("scene").get("dirty").getBool());
		// a scene without edits is loaded again without discard
		EXPECT_FALSE(ok(client, "doc.revert").get("dropped_edits").getBool());
		EXPECT_TRUE(ok(client, "doc.close", json("{\"path\": \"models/crate.obj\"}")).has("closed"));
		EXPECT_EQ(ok(client, "app.state").get("active").toString(), "null");
	});
}

TEST(MtledCtrl, TheProjectFollowsTheOpenedFile)
{
	// untrusted content: --ctrl-trusted needs the project on the command line
	CCtrlFixture f(false);
	f.Editor.Project.writeObjModel("models/crate.obj");
	const QString other = f.Editor.Project.scratch().filePath("other");
	QDir().mkpath(other + "/.nel");
	QDir().mkpath(other + "/graphics/models");
	ASSERT_TRUE(QFile::copy(f.Editor.Project.file("models/crate.obj"), other + "/graphics/models/crate.obj"));
	ASSERT_TRUE(QFile::copy(f.Editor.Project.file("models/crate.mtl"), other + "/graphics/models/crate.mtl"));
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		CJsonValue state = ok(client, "app.state");
		EXPECT_TRUE(state.get("project").isNull()) << state.toString();
		EXPECT_TRUE(state.get("project_follows_opened_file").getBool());
		EXPECT_TRUE(ok(client, "project.info").get("root").isNull());
		// a relative path needs a project in use
		EXPECT_FALSE(refused(client, "doc.open", json("{\"path\": \"models/crate.obj\"}")).empty());

		const uint64 from = nextEvent(client);
		const std::string first = QDir::toNativeSeparators(f.Editor.Project.file("models/crate.obj")).toStdString();
		ok(client, "doc.open", CJsonValue::object().set("path", first), 70000);
		CJsonValue info = ok(client, "project.info");
		EXPECT_EQ(CProject::normalisePath(QString::fromStdString(info.get("root").getString())), CProject::normalisePath(f.Editor.Project.root())) << info.toString();
		EXPECT_EQ(info.get("found_from").getString().find("crate.obj") != std::string::npos, true) << info.toString();
		EXPECT_FALSE(info.get("stated").getBool());
		EXPECT_TRUE(hasEvent(events(client, std::vector<std::string> { "project_changed" }, from, 5000), "project_changed"));
		// the paths of the answers are relative to the project in use
		EXPECT_EQ(ok(client, "app.state").get("active").getString(), "models/crate.obj");

		// the file of another project: the project changes with it
		const uint64 again = nextEvent(client);
		ok(client, "doc.open", CJsonValue::object().set("path", QDir::toNativeSeparators(other + "/graphics/models/crate.obj").toStdString()), 70000);
		info = ok(client, "project.info");
		EXPECT_EQ(CProject::normalisePath(QString::fromStdString(info.get("root").getString())), CProject::normalisePath(other)) << info.toString();
		EXPECT_TRUE(hasEvent(events(client, std::vector<std::string> { "project_changed" }, again, 5000), "project_changed", "other"));
		EXPECT_EQ(ok(client, "app.state").get("active").getString(), "models/crate.obj");
	});
}

TEST(MtledCtrl, MaterialEdits)
{
	CCtrlFixture f;
	f.Editor.Project.writeObjModel("models/crate.obj");
	f.Editor.Project.writeTexture("textures/stone.png", QColor(90, 90, 90), QColor(140, 140, 140));
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/crate.obj\"}"), 70000);
		const CJsonValue tree = ok(client, "material.tree");
		const uint64 wood = materialId(tree, "Wood");
		const uint64 stone = materialId(tree, "Stone");
		ASSERT_NE(wood, 0u);
		ASSERT_NE(stone, 0u);

		// the selection, as a click on the slot of the grid
		EXPECT_TRUE(refused(client, "material.get").find("no material is selected") != std::string::npos);
		EXPECT_EQ((uint64)ok(client, "material.select", json("{\"name\": \"Stone\"}")).get("selected").getInt(0), stone);
		const CJsonValue get = ok(client, "material.get");
		EXPECT_EQ(get.get("name").getString(), "Stone");
		const CJsonValue &diffuse = paramOf(get, "cDiffuse");
		ASSERT_TRUE(diffuse.isObject()) << get.toString().substr(0, 400);
		EXPECT_TRUE(diffuse.get("enabled").getBool()) << diffuse.toString();
		EXPECT_EQ(diffuse.get("type").getString(), "color");
		EXPECT_EQ(get.get("slots").size(), 8u);
		const CJsonValue compact = ok(client, "material.get", json("{\"keys\": [\"pOpacity\", \"tTexture_1.uOffset\"], \"details\": false}"));
		ASSERT_EQ(compact.get("params").size(), 2u);
		EXPECT_FALSE(compact.get("params").at(0).has("label"));

		// several values, one undo step; a refusal keeps nothing of the call
		ok(client, "material.set", json("{\"values\": {\"cDiffuse\": [0, 1, 0], \"bTwoSided\": true, \"pOpacity\": 0.5}}"));
		CJsonValue stack = ok(client, "doc.undo_stack");
		EXPECT_EQ(stack.get("count").getInt(0), 1) << stack.toString();
		const CJsonValue after = ok(client, "material.get", json("{\"keys\": [\"cDiffuse\", \"bTwoSided\", \"pOpacity\"], \"details\": false}"));
		EXPECT_EQ(after.get("params").at(0).get("value").toString(), "[0,1,0]");
		EXPECT_TRUE(after.get("params").at(1).get("value").getBool());
		EXPECT_NEAR(after.get("params").at(2).get("value").getNumber(), 0.5, 1e-6);
		EXPECT_TRUE(refused(client, "material.set", json("{\"values\": {\"cNothing\": 1}}")).find("no parameter 'cNothing'") != std::string::npos);
		EXPECT_TRUE(refused(client, "material.set", json("{\"values\": {\"bTwoSided\": 3}}")).find("true or false") != std::string::npos);
		EXPECT_TRUE(refused(client, "material.set", json("{\"values\": {\"cDiffuse\": [1, 1]}}")).find("[red, green, blue]") != std::string::npos);
		EXPECT_TRUE(refused(client, "material.set", json("{\"values\": {\"tTexture_1\": 1}}")).find("material.texture") != std::string::npos);
		EXPECT_TRUE(refused(client, "material.set", json("{\"values\": {\"bLightMap\": true}}")).size() > 0);
		EXPECT_TRUE(refused(client, "material.set", json("{\"values\": {\"cDiffuse\": [1, 1, 1]}, \"colour\": 1}")).find("no argument 'colour'") != std::string::npos);
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(0), 1);

		// what the edit built
		CJsonValue built = ok(client, "material.built");
		EXPECT_EQ(built.get("diffuse").at(1).getInt(0), 255) << built.toString();
		EXPECT_TRUE(built.get("double_sided").getBool());

		// the shader type and the presets, as their controls
		const CJsonValue shader = ok(client, "material.shader", json("{\"shader\": 3}"));
		EXPECT_FALSE(shader.get("shader").getString().empty());
		ok(client, "material.shader", json("{\"shader\": 1}"));
		EXPECT_TRUE(refused(client, "material.shader", json("{\"shader\": 42}")).size() > 0);
		ok(client, "material.set", json("{\"values\": {\"bAlphaBlend\": true}}"));
		const CJsonValue preset = ok(client, "material.preset", json("{\"kind\": \"alpha\", \"preset\": \"additive\"}"));
		EXPECT_TRUE(preset.has("values")) << preset.toString();
		EXPECT_TRUE(refused(client, "material.preset", json("{\"kind\": \"alpha\", \"preset\": \"glow\"}")).find("blend, additive") != std::string::npos);
		ok(client, "material.preset", json("{\"kind\": \"stage\", \"preset\": \"single_texture\"}"));

		// a texture of the graphics folder in slot 1, then none
		const CJsonValue texture = ok(client, "material.texture", json("{\"slot\": 1, \"action\": \"set_file\", \"file\": \"textures/stone.png\"}"));
		EXPECT_EQ(texture.get("file").get("resolved").getString(), "textures/stone.png") << texture.toString();
		EXPECT_TRUE(refused(client, "material.texture", json("{\"slot\": 1, \"action\": \"set_file\", \"file\": \"C:/Windows/win.ini\"}")).find("outside the graphics folder")
		    != std::string::npos);
		EXPECT_EQ(ok(client, "material.texture", json("{\"slot\": 1, \"action\": \"clear\"}")).get("kind").getString(), "none");
		ok(client, "material.texture", json("{\"slot\": 2, \"action\": \"set_file\", \"file\": \"textures/stone.png\"}"));
		const CJsonValue multi = ok(client, "material.texture", json("{\"slot\": 2, \"action\": \"set_kind\", \"kind\": \"multi_bitmap\"}"));
		EXPECT_EQ(multi.get("kind").getString(), "multi_bitmap");
		ok(client, "material.texture", json("{\"slot\": 2, \"action\": \"set_multi_file\", \"index\": 3, \"file\": \"models/wood.png\"}"));
		EXPECT_TRUE(refused(client, "material.texture", json("{\"slot\": 1, \"action\": \"set_multi_file\", \"index\": 1, \"file\": \"models/wood.png\"}"))
		                .find("not a Multi Bitmap")
		    != std::string::npos);

		// a generic model binds its materials by name
		EXPECT_TRUE(refused(client, "material.rename", json("{\"new_name\": \"Rock\"}")).find("not renamed") != std::string::npos);
		EXPECT_EQ(ok(client, "material.tracks").get("tracks").size(), 0u);
		const std::string notConverted = refused(client, "material.convert");
		EXPECT_TRUE(notConverted.size() > 0);
		// ... and its check answers the same reason, without an error
		const CJsonValue convertCheck = ok(client, "material.convert", json("{\"check\": true}"));
		EXPECT_FALSE(convertCheck.get("allowed").getBool(true)) << convertCheck.toString();
		EXPECT_FALSE(convertCheck.get("reason").getString().empty()) << convertCheck.toString();
		EXPECT_TRUE(notConverted.find(convertCheck.get("reason").getString()) != std::string::npos) << notConverted;

		// undo it all through Edit > Undo: the model is clean again
		stack = ok(client, "doc.undo_stack");
		const sint64 steps = stack.get("index").getInt(0);
		EXPECT_GE(steps, 8);
		const CJsonValue undone = ok(client, "doc.undo", CJsonValue::object().set("steps", (sint32)steps));
		EXPECT_FALSE(undone.get("dirty").getBool()) << undone.toString();
		EXPECT_EQ(ok(client, "material.get", json("{\"keys\": [\"bTwoSided\"], \"details\": false}")).get("params").at(0).get("value").getBool(), false);
		EXPECT_EQ(ok(client, "doc.redo").get("steps").getInt(0), 1);
		EXPECT_TRUE(ok(client, "app.state").get("dirty").size() == 1);
		EXPECT_TRUE(refused(client, "app.quit").find("unsaved edits") != std::string::npos);
		ok(client, "doc.undo");
	});
}

TEST(MtledCtrl, View)
{
	CCtrlFixture f;
	f.Editor.Project.writeObjModel("models/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/crate.obj\"}"), 70000);
		const CJsonValue camera = ok(client, "view.camera");
		const int width = (int)camera.get("view_width").getInt(0);
		const int height = (int)camera.get("view_height").getInt(0);
		ASSERT_GT(width, 64);
		const QImage first = screenshot(client);
		ASSERT_FALSE(first.isNull());
		EXPECT_EQ(first.width(), width);
		EXPECT_EQ(first.height(), height);
		const QImage sized = screenshot(client, json("{\"width\": 320, \"height\": 200}"));
		EXPECT_EQ(sized.width(), 320);
		EXPECT_EQ(sized.height(), 200);
		const QImage small = screenshot(client, json("{\"max_size\": 100}"));
		EXPECT_LE(qMax(small.width(), small.height()), 100);
		EXPECT_TRUE(refused(client, "view.screenshot", json("{\"width\": 320}")).find("both width and height") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.screenshot", json("{\"width\": 100000, \"height\": 100}")).find("16 to 4096") != std::string::npos);

		// the crate is in the middle of the framed view
		ok(client, "view.frame");
		const CJsonValue picked = ok(client, "view.pick", CJsonValue::object().set("x", width / 2).set("y", height / 2));
		EXPECT_NE(picked.get("material").getInt(0), 0) << picked.toString();
		const CJsonValue clicked = ok(client, "view.click", CJsonValue::object().set("x", width / 2).set("y", height / 2));
		EXPECT_EQ(clicked.get("selected").getInt(0), picked.get("material").getInt(0));
		EXPECT_EQ(ok(client, "view.pick", json("{\"x\": 1, \"y\": 1}")).get("material").getInt(-1), 0);
		EXPECT_TRUE(refused(client, "view.pick", json("{\"x\": 9000, \"y\": 1}")).find("outside the view") != std::string::npos);

		// the navigation moves the camera through the view's own input
		const QImage framed = screenshot(client);
		const std::string before = ok(client, "view.camera").get("position").toString();
		EXPECT_NE(ok(client, "view.orbit", json("{\"dx\": 80, \"dy\": 20}")).get("position").toString(), before);
		EXPECT_NE(ok(client, "view.zoom", json("{\"steps\": 2}")).get("target_distance").toString(), "");
		ok(client, "view.pan", json("{\"dx\": 30}"));
		ok(client, "view.dolly", json("{\"dy\": 10}"));
		ok(client, "view.history", json("{\"step\": \"previous\"}"));
		const CJsonValue placed = ok(client, "view.set_camera", json("{\"position\": [3, -3, 2], \"target\": [0, 0, 0.5]}"));
		EXPECT_NEAR(placed.get("position").at(0).getNumber(), 3.0, 1e-3);
		EXPECT_NEAR(placed.get("target").at(2).getNumber(), 0.5, 1e-3);
		EXPECT_TRUE(refused(client, "view.set_camera", json("{\"position\": [1, 1, 1], \"target\": [1, 1, 1]}")).find("the same point") != std::string::npos);
		EXPECT_GT(differingPixels(framed, screenshot(client)), 100);

		// an edit shows in the frame
		ok(client, "view.frame");
		ok(client, "material.select", json("{\"name\": \"Wood\"}"));
		const QImage plain = screenshot(client);
		ok(client, "material.set", json("{\"values\": {\"cDiffuse\": [0, 0, 1]}}"));
		const QImage blue = screenshot(client);
		EXPECT_GT(differingPixels(plain, blue), 50);
		ok(client, "doc.undo");
		EXPECT_LT(differingPixels(plain, screenshot(client)), 20);

		// background and lights, as View > Background Colour and the Lighting panel
		const uint64 backgroundFrom = nextEvent(client);
		const CJsonValue lit = ok(client, "view.lighting", json("{\"background\": [200, 30, 30], \"sets\": {\"view\": false}}"));
		EXPECT_EQ(lit.get("background").toString(), "[200,30,30]");
		EXPECT_TRUE(hasEvent(events(client, std::vector<std::string> { "view_options_changed" }, backgroundFrom, 5000), "view_options_changed", "\"background\":[200,30,30]"))
		    << "the event carries the background";
		EXPECT_EQ(lit.get("lighting").get("sets").get("view").getString(), "off");
		const QImage red = screenshot(client);
		EXPECT_EQ(QColor(red.pixel(1, 1)).red(), 200);
		ok(client, "view.lighting", json("{\"sets\": {\"view\": true}}"));
		EXPECT_EQ(ok(client, "view.texture_set", json("{\"index\": 3}")).get("texture_set").getInt(0), 3);
		EXPECT_TRUE(refused(client, "view.animation", json("{\"play\": true}")).find("no animation") != std::string::npos);
		EXPECT_FALSE(ok(client, "view.highlight", json("{\"enabled\": false}")).get("highlight").getBool());
		EXPECT_TRUE(refused(client, "view.highlight", json("{\"flash\": 1}")).find("highlight is off") != std::string::npos);
		EXPECT_FALSE(ok(client, "view.state").get("animation").get("available").getBool());
	});
}

/// The light of an id in the lighting of view.state
const CJsonValue &lightOf(const CJsonValue &lighting, const std::string &id)
{
	const CJsonValue &lights = lighting.get("lights");
	for (uint i = 0; i < lights.size(); ++i)
	{
		if (lights.at(i).get("id").getString() == id)
			return lights.at(i);
	}
	return CJsonValue::null();
}

TEST(MtledCtrl, Lighting)
{
	CCtrlFixture f;
	f.Editor.Project.writeObjModel("models/crate.obj");
	f.Editor.Project.writeLitGltfModel("models/lamps.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "view.lighting", json("{\"reset\": true}"));
		ok(client, "doc.open", json("{\"path\": \"models/crate.obj\"}"), 70000);
		ok(client, "view.frame");
		// the whole lighting: the six built-in lights, none in the crate
		CJsonValue lighting = ok(client, "view.state").get("lighting");
		EXPECT_EQ(lighting.get("preset").getString(), "neutral") << lighting.toString();
		EXPECT_EQ(lighting.get("lights").size(), 6u);
		// the key and the fill on, the camera light off
		EXPECT_EQ(lighting.get("sets").get("view").getString(), "partial");
		EXPECT_EQ(lighting.get("sets").get("file").getString(), "empty");
		EXPECT_EQ(lighting.get("file_message").getString(), "This file has no lights.");
		EXPECT_EQ(lighting.get("sun").getString(), "view.key");
		EXPECT_EQ(lighting.get("lights_per_model").getInt(0), 3);
		EXPECT_EQ(lightOf(lighting, "view.fill").get("role").getString(), "point");
		EXPECT_EQ(lightOf(lighting, "scene.sun").get("role").getString(), "off");
		EXPECT_FALSE(lightOf(lighting, "view.key").get("influences_lightmaps").getBool());
		EXPECT_TRUE(lightOf(lighting, "view.camera").get("influences_lightmaps").getBool());
		EXPECT_TRUE(lightOf(lighting, "view.camera").get("at_camera").getBool());
		// the light the Lighting panel marks as the one that reaches lightmapped surfaces, and the rule
		const CJsonValue lightmaps = lighting.get("lightmaps");
		EXPECT_EQ(lightmaps.get("light").getString(), "view.camera") << lightmaps.toString();
		EXPECT_TRUE(lightmaps.get("rule").getString().find("lightmap") != std::string::npos) << lightmaps.toString();
		// a point light: nothing keeps it from them
		EXPECT_TRUE(lightmaps.get("note").isNull()) << lightmaps.toString();

		// the lighting of a picture, set up in one call
		const QImage neutral = screenshot(client);
		const char *setup = "{\"preset\": \"day\", \"ambient\": [20, 20, 30], \"lights_per_model\": 4, \"lights\": [{\"id\": \"scene.sun\", \"azimuth\": 200, "
		                    "\"elevation\": 30, \"diffuse\": [255, 200, 150]}, {\"id\": \"view.fill\", \"enabled\": true, \"azimuth\": -80}]}";
		CJsonValue lit = ok(client, "view.lighting", json(setup));
		lighting = lit.get("lighting");
		EXPECT_EQ(lighting.get("preset").getString(), "custom");
		EXPECT_EQ(lighting.get("sun").getString(), "scene.sun");
		EXPECT_EQ(lighting.get("ambient").toString(), "[20,20,30]");
		EXPECT_EQ(lighting.get("lights_per_model").getInt(0), 4);
		EXPECT_EQ(lightOf(lighting, "scene.sun").get("diffuse").toString(), "[255,200,150]");
		EXPECT_EQ(lightOf(lighting, "scene.sun").get("azimuth").getNumber(), 200.0);
		EXPECT_EQ(lightOf(lighting, "view.fill").get("azimuth").getNumber(), -80.0);
		EXPECT_TRUE(lightOf(lighting, "view.fill").get("enabled").getBool());
		const QImage pictured = screenshot(client);
		EXPECT_GT(differingPixels(neutral, pictured), 100);
		lighting = ok(client, "view.state").get("lighting");
		EXPECT_TRUE(lighting.get("engine").get("frame_drawn").getBool()) << lighting.toString();
		EXPECT_GE(lighting.get("engine").get("models").getInt(0), 1);
		EXPECT_EQ(lightOf(lighting, "view.fill").get("models_lit").getInt(-1), lighting.get("engine").get("models").getInt(0));
		// Reset Lighting, then the same call: the same picture
		lighting = ok(client, "view.lighting", json("{\"reset\": true}")).get("lighting");
		EXPECT_EQ(lighting.get("preset").getString(), "neutral");
		EXPECT_LT(differingPixels(neutral, screenshot(client)), 10);
		ok(client, "view.lighting", json(setup));
		EXPECT_LT(differingPixels(pictured, screenshot(client)), 10);

		// a refused call applies nothing of itself
		const std::string before = ok(client, "view.state").get("lighting").get("lights").toString();
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"preset\": \"flat\", \"lights\": [{\"id\": \"view.rim\"}]}")).find("no light 'view.rim'")
		    != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"lights\": [{\"id\": \"scene.sun\", \"distance\": 2}]}")).find("directional") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"lights\": [{\"id\": \"view.key\", \"diffuse\": [1, 2]}]}")).find("[r, g, b]") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"lights\": [{\"id\": \"view.key\", \"elevation\": 91}]}")).find("-90 to 90") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"lights\": [{\"id\": \"view.key\", \"glow\": 1}]}")).find("a light takes id") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"lights\": [{\"enabled\": true}]}")).find("the id of a light") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"sets\": {\"sky\": true}}")).find("view, scene and file") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"preset\": \"noon\"}")).find("neutral") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"lights_per_model\": 7}")).find("1 to 6") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"lightmap_settings\": \"slow\"}")).find("project") != std::string::npos);
		EXPECT_EQ(ok(client, "view.state").get("lighting").get("lights").toString(), before);
		// the settings of the lightmaps, as the Lighting panel chooses them, in the state
		EXPECT_EQ(ok(client, "view.state").get("lighting").get("lightmaps").get("settings").getString(), "project");
		EXPECT_EQ(ok(client, "view.lighting", json("{\"lightmap_settings\": \"fast\"}")).get("lighting").get("lightmaps").get("settings").getString(), "fast");
		// View > Lighting > Lightmap Settings shows the setting the endpoint chose (the entry in force asked to be on is left as it is), and
		// chooses it as the endpoint does
		EXPECT_TRUE(ok(client, "ui.action", json("{\"action\": \"View/Lighting/Lightmap Settings/Fast\", \"checked\": true}")).get("checked").getBool());
		EXPECT_FALSE(ok(client, "ui.action", json("{\"action\": \"View/Lighting/Lightmap Settings/As the project builds them\", \"checked\": false}"))
		                 .get("checked")
		                 .getBool(true));
		EXPECT_EQ(ok(client, "view.state").get("lighting").get("lightmaps").get("settings").getString(), "fast");
		EXPECT_EQ(ok(client, "view.lighting", json("{\"lightmap_settings\": \"project\"}")).get("lighting").get("lightmaps").get("settings").getString(), "project");
		EXPECT_FALSE(ok(client, "ui.action", json("{\"action\": \"View/Lighting/Lightmap Settings/Fast\", \"checked\": false}")).get("checked").getBool(true));
		EXPECT_EQ(ok(client, "view.state").get("lighting").get("lightmaps").get("settings").getString(), "project");
		ok(client, "ui.action", json("{\"action\": \"View/Lighting/Lightmap Settings/Fast\"}"));
		EXPECT_EQ(ok(client, "view.state").get("lighting").get("lightmaps").get("settings").getString(), "fast");
		ok(client, "ui.action", json("{\"action\": \"View/Lighting/Lightmap Settings/As the project builds them\"}"));
		EXPECT_EQ(ok(client, "view.state").get("lighting").get("lightmaps").get("settings").getString(), "project");
		// no calculation (the switch is off): no options of one
		EXPECT_FALSE(ok(client, "view.state").get("lighting").get("lightmaps").has("options"));
		// null is an argument not given
		ok(client, "view.lighting", json("{\"preset\": null, \"lights_per_model\": null, \"ambient\": null, \"background\": null, \"lights\": [{\"id\": \"view.key\", \"diffuse\": null}]}"));
		EXPECT_EQ(ok(client, "view.state").get("lighting").get("lights").toString(), before);
		EXPECT_EQ(ok(client, "view.state").get("lighting").get("lights_per_model").getInt(0), 4);

		// the lights of a glTF, switched by their ids
		ok(client, "doc.open", json("{\"path\": \"models/lamps.gltf\"}"), 70000);
		lighting = ok(client, "view.state").get("lighting");
		EXPECT_EQ(lighting.get("sets").get("file").getString(), "on") << lighting.toString();
		ASSERT_EQ(lighting.get("lights").size(), 8u);
		std::string red;
		for (uint i = 0; i < lighting.get("lights").size(); ++i)
			if (lighting.get("lights").at(i).get("name").getString() == "RedLamp")
				red = lighting.get("lights").at(i).get("id").getString();
		ASSERT_FALSE(red.empty());
		const CJsonValue &lamp = lightOf(lighting, red);
		EXPECT_EQ(lamp.get("set").getString(), "file");
		EXPECT_EQ(lamp.get("role").getString(), "point");
		EXPECT_NEAR(lamp.get("position").at(0).getNumber(), -0.6, 1e-4);
		EXPECT_NEAR(lamp.get("attenuation").at(1).getNumber(), 1.0, 1e-3);
		EXPECT_TRUE(lamp.get("static").getBool());
		CJsonValue change = CJsonValue::object();
		change.set("sets", json("{\"view\": false, \"scene\": false}"));
		CJsonValue lamps = CJsonValue::array();
		lamps.push(CJsonValue::object().set("id", red).set("enabled", false));
		change.set("lights", lamps);
		lighting = ok(client, "view.lighting", change).get("lighting");
		EXPECT_EQ(lighting.get("sets").get("file").getString(), "partial");
		EXPECT_EQ(lighting.get("sets").get("view").getString(), "off");
		CJsonValue moved = CJsonValue::object();
		CJsonValue movedLamps = CJsonValue::array();
		movedLamps.push(CJsonValue::object().set("id", red).set("azimuth", 10));
		moved.set("lights", movedLamps);
		EXPECT_TRUE(refused(client, "view.lighting", moved).find("its place is the file's") != std::string::npos);

		// the settings keep the built-in lights only
		const CJsonValue kept = ok(client, "app.settings").get("view").get("lighting");
		EXPECT_EQ(kept.get("lights").size(), 6u) << kept.toString();
		EXPECT_EQ(kept.get("lights_per_model").getInt(0), 4);
		EXPECT_EQ(kept.get("lightmap_settings").getString(), "project") << kept.toString();
	});
}

// The settings of the lightmaps through the endpoint: lightmap_settings of view.lighting; in view.state the options of the calculation
// and where they come from (the process.py of the project that exports the folder of the file, or the fast ones), and the settings in the
// event that ends a calculation
TEST(MtledCtrl, TheLightmapSettingsOfTheProjectOrTheFastOnes)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	const std::string file = "stuff/generique/decors/constructions/gen_bt_atelier.max";
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(QString::fromStdString(file), error)) << error.toStdString();
	f.Editor.Project.writeWorkspaceProject("integration/lightmaps", "ShapeSourceDirectories = [ \"stuff/generique/decors/constructions\" ]\n");
	f.Editor.Project.writeWorkspaceProcess("integration/lightmaps", "ShapeExportOptLightingLimit = 1\nShapeExportOptOversampling = 2\n");
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file).set("timeout_ms", 150000), 160000);
		uint64 from = nextEvent(client);
		ok(client, "view.lighting", json("{\"lightmaps\": true}"));
		CJsonValue finished = events(client, std::vector<std::string> { "lightmaps_finished" }, from, 300000);
		EXPECT_TRUE(hasEvent(finished, "lightmaps_finished", "\"settings\":\"project\"")) << finished.toString();
		EXPECT_TRUE(hasEvent(finished, "lightmaps_finished", "\"from_project\":true")) << finished.toString();
		CJsonValue lightmaps = ok(client, "view.state").get("lighting").get("lightmaps");
		EXPECT_EQ(lightmaps.get("state").getString(), "done") << lightmaps.toString();
		EXPECT_EQ(lightmaps.get("settings").getString(), "project");
		CJsonValue options = lightmaps.get("options");
		EXPECT_EQ(options.get("settings").getString(), "project") << options.toString();
		EXPECT_TRUE(options.get("from_project").getBool()) << options.toString();
		EXPECT_EQ(options.get("project").getString(), "integration/lightmaps");
		EXPECT_TRUE(options.get("export_lighting").getBool());
		EXPECT_TRUE(options.get("shadows").getBool());
		EXPECT_EQ(options.get("lumel_size").getNumber(), 0.25);
		EXPECT_EQ(options.get("oversampling").getInt(0), 2);
		EXPECT_EQ(options.get("lighting_limit").getInt(-1), 1);
		EXPECT_FALSE(options.has("not_from_project"));
		// the fast settings: the receivers calculated again with the lightmapper's defaults
		from = nextEvent(client);
		ok(client, "view.lighting", json("{\"lightmap_settings\": \"fast\"}"));
		finished = events(client, std::vector<std::string> { "lightmaps_finished" }, from, 300000);
		EXPECT_TRUE(hasEvent(finished, "lightmaps_finished", "\"settings\":\"fast\"")) << finished.toString();
		EXPECT_TRUE(hasEvent(finished, "lightmaps_finished", "\"from_project\":false")) << finished.toString();
		lightmaps = ok(client, "view.state").get("lighting").get("lightmaps");
		EXPECT_EQ(lightmaps.get("state").getString(), "done") << lightmaps.toString();
		options = lightmaps.get("options");
		EXPECT_EQ(options.get("settings").getString(), "fast") << options.toString();
		EXPECT_FALSE(options.get("from_project").getBool());
		EXPECT_EQ(options.get("oversampling").getInt(0), 1);
		EXPECT_EQ(options.get("lighting_limit").getInt(-1), 0);
		EXPECT_TRUE(lightmaps.get("text").getString().find("Lightmaps (fast): ") == 0) << lightmaps.toString();
		ok(client, "view.lighting", json("{\"lightmaps\": false, \"lightmap_settings\": \"project\"}"));
	});
}

TEST(MtledCtrl, LoadInProgress)
{
	CCtrlFixture f;
	const QString street = QString::fromUtf8(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";
	ASSERT_TRUE(QFileInfo(street).isFile()) << street.toStdString();
	QDir().mkpath(f.Editor.Project.file("max"));
	ASSERT_TRUE(QFile::copy(street, f.Editor.Project.file("max/street.max")));
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
#ifdef NL_MTLED_WITH_MAX
	// the load stops in its thread (after the probe child) until the test has looked at it
	holdLoads();
	NLMTLDOC::CMaxBackend::setLoadHookForTests(&heldLoadHook);
#endif
	f.run([&](CCtrlTestClient &client) {
		const uint64 from = nextEvent(client);
		// no time to wait: the load goes on after the answer
		const std::string late = refused(client, "doc.open", json("{\"path\": \"max/street.max\", \"timeout_ms\": 0}"));
		EXPECT_TRUE(late.find("did not finish loading within 0 ms") != std::string::npos) << late;
#ifdef NL_MTLED_WITH_MAX
		// while it loads, the other methods answer, and what needs the model says it loads
		EXPECT_TRUE(waitHeld(90000)) << "the load did not reach the .max backend";
		NLMTLDOC::CMaxBackend::setLoadHookForTests(nullptr);
		const CJsonValue state = ok(client, "app.state");
		EXPECT_TRUE(state.get("busy").getBool()) << state.toString();
		EXPECT_EQ(state.get("scene").get("state").getString(), "loading") << state.toString();
		const std::string tree = client.call("material.tree", json("{\"path\": \"max/street.max\"}")).Error;
		EXPECT_TRUE(tree.find("still loading") != std::string::npos) << tree;
		EXPECT_EQ(ok(client, "ctrl.state").get("state").getString(), "loading");
		releaseLoads();
#endif
		const CJsonValue waited = ok(client, "ctrl.wait_state", json("{\"state\": \"ready\", \"timeout_ms\": 90000}"), 100000);
		EXPECT_TRUE(waited.get("matched").getBool()) << waited.toString();
		const CJsonValue opened = events(client, std::vector<std::string> { "document_opened", "document_failed" }, from, 60000);
		EXPECT_TRUE(hasEvent(opened, "document_opened", "street.max")) << opened.toString();
		EXPECT_TRUE(ok(client, "material.tree", json("{\"path\": \"max/street.max\"}")).get("materials").isArray());
		EXPECT_EQ(ok(client, "app.state").get("scene").get("load_state").getString(), "loaded");
		// open already: at once
		EXPECT_TRUE(ok(client, "doc.open", json("{\"path\": \"max/street.max\", \"timeout_ms\": 0}")).get("loaded").getBool());
		EXPECT_FALSE(ok(client, "doc.capabilities").get("kind").getString().empty());
		EXPECT_FALSE(ok(client, "doc.capabilities").get("capabilities").get("choose_storage").get("available").getBool());

		// a revert loads in the background as an open: with no time to wait, the answer says that the load goes on
		const sint64 materials = ok(client, "app.state").get("scene").get("materials").getInt(-1);
		const uint64 revertFrom = nextEvent(client);
#ifdef NL_MTLED_WITH_MAX
		// held as the open was: the answer cannot race the load
		holdLoads();
		NLMTLDOC::CMaxBackend::setLoadHookForTests(&heldLoadHook);
#endif
		const std::string revertLate = refused(client, "doc.revert", json("{\"path\": \"max/street.max\", \"timeout_ms\": 0}"));
		EXPECT_TRUE(revertLate.find("did not finish loading again within 0 ms") != std::string::npos) << revertLate;
#ifdef NL_MTLED_WITH_MAX
		EXPECT_TRUE(waitHeld(90000)) << "the load did not reach the .max backend";
		NLMTLDOC::CMaxBackend::setLoadHookForTests(nullptr);
		// the scene stays shown, read-only, while it loads again
		const CJsonValue reloading = ok(client, "app.state");
		EXPECT_TRUE(reloading.get("busy").getBool()) << reloading.toString();
		EXPECT_EQ(reloading.get("scene").get("state").getString(), "open") << reloading.toString();
		releaseLoads();
#endif
		const CJsonValue reloaded = events(client, std::vector<std::string> { "document_reloaded", "document_failed" }, revertFrom, 60000);
		EXPECT_TRUE(hasEvent(reloaded, "document_reloaded", "street.max")) << reloaded.toString();
		ok(client, "ctrl.wait_state", json("{\"state\": \"ready\", \"timeout_ms\": 90000}"), 100000);
		const CJsonValue reverted = ok(client, "doc.revert", json("{\"path\": \"max/street.max\", \"timeout_ms\": 90000}"), 100000);
		EXPECT_FALSE(reverted.get("dropped_edits").getBool());
		EXPECT_EQ(reverted.get("materials").getInt(-2), materials) << reverted.toString();
		EXPECT_EQ(ok(client, "app.state").get("scene").get("load_state").getString(), "loaded");
	});
#ifdef NL_MTLED_WITH_MAX
	// a failed check above leaves no load held
	NLMTLDOC::CMaxBackend::setLoadHookForTests(nullptr);
	releaseLoads();
#endif
}

TEST(MtledCtrl, TheNelDataOfAGltfAndTheMesh)
{
	CCtrlFixture f;
	f.Editor.Project.writeGltfModel("models/quads.gltf");
	f.Editor.Project.writeObjModel("models/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/quads.gltf\"}"), 70000);
		ok(client, "material.select", json("{\"name\": \"Red\"}"));
		const CJsonValue capabilities = ok(client, "doc.capabilities");
		EXPECT_TRUE(capabilities.get("capabilities").get("choose_storage").get("available").getBool()) << capabilities.toString();
		const CJsonValue storage = capabilities.get("storage");
		ASSERT_TRUE(storage.get("shown").getBool()) << storage.toString();
		EXPECT_TRUE(storage.get("can_switch").getBool()) << storage.toString();
		const std::string sidecar = capabilities.get("sidecar").getString();
		ASSERT_FALSE(sidecar.empty());

		// the selector of the Material panel: one undo step, the place the next save writes to
		const bool wasInFile = storage.get("place").getString() == "file";
		const std::string place = wasInFile ? "sidecar" : "file";
		const bool rememberedBefore = f.Editor.settings().nelDataInFile();
		const CJsonValue chosen = ok(client, "doc.storage", CJsonValue::object().set("place", place));
		EXPECT_EQ(chosen.get("storage").get("place").getString(), place) << chosen.toString();
		EXPECT_EQ(f.Editor.settings().nelDataInFile(), rememberedBefore) << "the endpoint changes the model, not the user's default";
		EXPECT_EQ(ok(client, "doc.capabilities").get("storage").get("place").getString(), place);
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(-1), 1);
		ok(client, "material.set", json("{\"values\": {\"bTwoSided\": false}}"));
		const CJsonValue saved = ok(client, "doc.save");
		EXPECT_TRUE(saved.get("written").getBool()) << saved.toString();
		EXPECT_EQ(saved.get("storage").getString(), place) << saved.toString();
		EXPECT_TRUE(saved.get("notes").isArray()) << saved.toString();
		bool wroteThePlace = false;
		for (uint i = 0; i < saved.get("files").size(); ++i)
			wroteThePlace = wroteThePlace || saved.get("files").at(i).getString() == (wasInFile ? sidecar : std::string("models/quads.gltf"));
		EXPECT_TRUE(wroteThePlace) << saved.toString();

		// what is part of the mesh of a model file: refused, with what to do instead
		const CJsonValue mesh = ok(client, "material.get", json("{\"keys\": [\"bColorVertex\", \"iLightMapChannel\", \"tTexture_1.mapChannel\"], \"details\": false}"));
		ASSERT_EQ(mesh.get("params").size(), 3u) << mesh.toString();
		for (uint i = 0; i < 3; ++i)
		{
			const CJsonValue &p = mesh.get("params").at(i);
			EXPECT_FALSE(p.get("enabled").getBool()) << p.toString();
			EXPECT_TRUE(p.get("reason").getString().find("part of the mesh") != std::string::npos) << p.toString();
			EXPECT_TRUE(p.get("reason").getString().find("export again") != std::string::npos) << p.toString();
		}
		EXPECT_TRUE(refused(client, "material.set", json("{\"values\": {\"bColorVertex\": true}}")).find("part of the mesh") != std::string::npos);
		// what is not: taken
		const CJsonValue colour = ok(client, "material.get", json("{\"keys\": [\"cDiffuse\"], \"details\": false}"));
		EXPECT_TRUE(colour.get("params").at(0).get("enabled").getBool()) << colour.toString();

		// a model that is not a glTF keeps its NeL data in its sidecar
		ok(client, "doc.open", json("{\"path\": \"models/crate.obj\"}"), 70000);
		EXPECT_FALSE(ok(client, "doc.capabilities").get("storage").get("can_switch").getBool());
		EXPECT_TRUE(refused(client, "doc.storage", json("{\"place\": \"file\"}")).find("Only a glTF model") != std::string::npos);
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(-1), 0);
	});
}

/// Save As glTF, the place of the NeL data with a save, and Export Scene through the endpoint: the plan, the export in the
/// background with its events and its result, the copy that the editor continues on, the refusals.
TEST(MtledCtrl, SaveAsTheNelDataAndTheExport)
{
	CCtrlFixture f;
	f.Editor.Project.writeGltfModel("models/quads.gltf");
	const QString out = f.Editor.Project.scratch().filePath("export_out");
	QDir().mkpath(out);
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	bool tool = false;
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/quads.gltf\"}"), 70000);
		// what an export would run, for any caller
		const CJsonValue plan = ok(client, "doc.export_plan");
		ASSERT_EQ(plan.get("steps").size(), 1u) << plan.toString();
		EXPECT_EQ(plan.get("steps").at(0).get("tool").getString(), "mesh_export");
		EXPECT_EQ(plan.get("kind").getString(), "assimp");
		// (a model has none of the mistakes that keep kinds of a .max file from being exported)
		EXPECT_TRUE(plan.has("problems") && plan.get("problems").size() == 0u) << plan.toString();
		EXPECT_TRUE(refused(client, "doc.export_plan", json("{\"lightmaps\": true}")).find("no lightmap setup") != std::string::npos);
		EXPECT_TRUE(refused(client, "doc.export", json("{\"folder\": \"relative/out\"}")).find("absolute") != std::string::npos);
		tool = plan.get("steps").at(0).get("installed").getBool();
		// with trusted content the endpoint gives where the tool is
		EXPECT_TRUE(plan.get("steps").at(0).has("tool_path")) << plan.toString();
		const uint64 from = nextEvent(client);
		if (tool)
		{
			// the export, waited for; its events
			CJsonValue args = CJsonValue::object();
			args.set("folder", QDir::toNativeSeparators(out).toStdString());
			args.set("timeout_ms", (sint32)120000);
			const CJsonValue state = ok(client, "doc.export", args, 130000);
			EXPECT_FALSE(state.get("running").getBool()) << state.toString();
			EXPECT_EQ(state.get("kind").getString(), "export");
			ASSERT_EQ(state.get("results").size(), 1u) << state.toString();
			EXPECT_EQ(state.get("results").at(0).get("status").getString(), "written") << state.toString();
			EXPECT_TRUE(state.get("files").size() > 0) << state.toString();
			EXPECT_TRUE(state.get("text").getString().find("exported into") != std::string::npos);
			const CJsonValue list = events(client, { "export_started", "export_progress", "export_finished" }, from, 5000);
			EXPECT_TRUE(hasEvent(list, "export_started")) << list.toString();
			EXPECT_TRUE(hasEvent(list, "export_finished")) << list.toString();
			EXPECT_EQ(ok(client, "app.state").get("export").get("kind").getString(), "export");
			EXPECT_EQ(ok(client, "doc.export_state").get("files").size(), state.get("files").size());
			EXPECT_TRUE(refused(client, "doc.export_cancel").find("no export") != std::string::npos);
		}
		// the place of the NeL data, with a save
		ok(client, "material.select", json("{\"name\": \"Red\"}"));
		ok(client, "material.set", json("{\"values\": {\"bTwoSided\": false}}"));
		EXPECT_TRUE(refused(client, "doc.export", json("{\"folder\": \"C:/nowhere\"}")).find("unsaved edits") != std::string::npos);
		const bool rememberedBefore = f.Editor.settings().nelDataInFile();
		const CJsonValue saved = ok(client, "doc.save_nel_data", json("{\"place\": \"file\"}"));
		EXPECT_EQ(saved.get("place").getString(), "file");
		EXPECT_FALSE(saved.get("dirty").getBool()) << saved.toString();
		EXPECT_EQ(f.Editor.settings().nelDataInFile(), rememberedBefore) << "the endpoint changes the model, not the user's default";
		EXPECT_EQ(ok(client, "doc.capabilities").get("storage").get("place").getString(), "file");
		EXPECT_TRUE(refused(client, "doc.save_nel_data", json("{\"place\": \"file\"}")).find("already") != std::string::npos);
		// Save As glTF: the copy opens in place of the scene, with a history of its own
		ok(client, "material.set", json("{\"values\": {\"bTwoSided\": true}}"));
		const CJsonValue copied = ok(client, "doc.save_as", json("{\"path\": \"models/copy.gltf\"}"), 130000);
		EXPECT_TRUE(copied.get("opened").getBool()) << copied.toString();
		EXPECT_EQ(ok(client, "app.state").get("scene").get("path").getString(), "models/copy.gltf");
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(-1), 0);
		EXPECT_FALSE(ok(client, "app.state").get("scene").get("dirty").getBool());
		// the refusals: an existing file without overwrite, the open file
		EXPECT_TRUE(refused(client, "doc.save_as", json("{\"path\": \"models/quads.gltf\"}")).find("confirm replacing it") != std::string::npos);
		EXPECT_TRUE(refused(client, "doc.save_as", json("{\"path\": \"models/copy.gltf\", \"overwrite\": true}")).find("the open file") != std::string::npos);
		EXPECT_TRUE(refused(client, "doc.save_as", json("{\"path\": \"models/copy.obj\"}")).find("not a .gltf") != std::string::npos);
	});
	EXPECT_TRUE(QFileInfo::exists(f.Editor.Project.file("models/copy.gltf")));
	if (!tool)
		GTEST_SKIP() << "the export through the endpoint was not run: mesh_export is not beside the test (WITH_ASSIMP builds it)";
}

/// An endpoint with untrusted content follows an export of the user: the folder relative to the graphics folder or null, the tools by
/// name, the commands and the result without places on disk outside the graphics folder.
TEST(MtledCtrl, AnEndpointWithUntrustedContentGivesTheExportWithoutPlacesOutsideTheProject)
{
	CCtrlFixture f(false);
	f.Editor.Project.writeGltfModel("models/quads.gltf");
	// a folder outside the graphics folder, and the folder of the tools
	const QString out = f.Editor.Project.scratch().filePath("export_untrusted");
	QDir().mkpath(out);
	const std::string places[] = { QDir::cleanPath(out).toStdString(), QDir::toNativeSeparators(QDir::cleanPath(out)).toStdString(),
		QDir::cleanPath(NLMTLDOC::exportToolFolder()).toStdString(), QDir::toNativeSeparators(QDir::cleanPath(NLMTLDOC::exportToolFolder())).toStdString() };
	const auto expectNoPlace = [&places](const CJsonValue &answer) {
		const std::string text = answer.toString();
		for (const std::string &p : places)
		{
			// the JSON text escapes the backslashes of a path
			std::string escaped;
			for (char c : p)
				escaped += c == '\\' ? std::string("\\\\") : std::string(1, c);
			EXPECT_EQ(std::string::npos, text.find(escaped)) << p << " in " << text;
		}
	};
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/quads.gltf\"}"), 70000);
		const CJsonValue plan = ok(client, "doc.export_plan");
		ASSERT_EQ(plan.get("steps").size(), 1u) << plan.toString();
		EXPECT_EQ(plan.get("steps").at(0).get("tool").getString(), "mesh_export");
		EXPECT_TRUE(plan.get("steps").at(0).has("installed")) << plan.toString();
		EXPECT_FALSE(plan.get("steps").at(0).has("tool_path")) << plan.toString();
		expectNoPlace(plan);
	});
	// the user exports from the window
	if (!QFileInfo(NLMTLDOC::exportToolPath("mesh_export")).isFile())
		GTEST_SKIP() << "mesh_export is not beside the test (WITH_ASSIMP builds it)";
	CSceneFileCommands *commands = f.Editor.window()->fileCommands();
	ASSERT_TRUE(commands->startExport(out, false, false, error)) << error.toStdString();
	ASSERT_TRUE(waitUntil([commands]() { return !commands->running(); }, 120000));
	ASSERT_EQ(0, commands->job()->result().failedCount()) << commands->resultText().toStdString();
	f.run([&](CCtrlTestClient &client) {
		const CJsonValue state = ok(client, "doc.export_state");
		EXPECT_EQ(state.get("kind").getString(), "export");
		EXPECT_TRUE(state.has("folder") && state.get("folder").isNull()) << state.toString();
		ASSERT_EQ(state.get("results").size(), 1u) << state.toString();
		EXPECT_EQ(state.get("results").at(0).get("command").getString().find("mesh_export "), 0u) << state.toString();
		EXPECT_TRUE(state.get("text").getString().find("exported into '<the export folder>'") != std::string::npos) << state.toString();
		EXPECT_TRUE(state.get("files").size() > 0) << state.toString();
		expectNoPlace(state);
		// the status line says the export's result as the window does, its folder named
		const CJsonValue app = ok(client, "app.state");
		EXPECT_NE(std::string::npos, app.get("status").getString().find("exported into '<the export folder>'")) << app.toString();
		expectNoPlace(app);
		const CJsonValue started = events(client, { "export_started" }, 0, 2000);
		ASSERT_TRUE(hasEvent(started, "export_started")) << started.toString();
		expectNoPlace(started);
		const CJsonValue status = events(client, { "status", "error_shown" }, 0, 2000);
		EXPECT_TRUE(hasEvent(status, "status", "exported into")) << status.toString();
		expectNoPlace(status);
	});
}

namespace {

/// The places of disk an answer must not give, in the forms the JSON text of an answer writes them: forward and native
/// separators, the backslashes escaped; lower case, compared with the answer in lower case (the letter case of paths
/// differs on Windows)
std::vector<std::string> placeForms(const QStringList &places)
{
	std::vector<std::string> forms;
	for (const QString &place : places)
	{
		if (place.isEmpty())
			continue;
		const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(place));
		for (const QString &p : { clean, QDir::toNativeSeparators(clean) })
		{
			std::string escaped;
			for (char c : p.toLower().toStdString())
				escaped += c == '\\' ? std::string("\\\\") : std::string(1, c);
			forms.push_back(escaped);
		}
	}
	return forms;
}

void expectNoPlace(const std::vector<std::string> &forms, const CJsonValue &answer, const char *what)
{
	std::string text = answer.toString();
	std::transform(text.begin(), text.end(), text.begin(), [](char c) { return (char)tolower((unsigned char)c); });
	for (const std::string &p : forms)
		EXPECT_EQ(std::string::npos, text.find(p)) << what << ": " << p << " in " << answer.toString().substr(0, 4000);
}

} // namespace

/// The rule of the texts of the window while the content is untrusted, on texts as the window writes them.
TEST(MtledCtrlText, PathsOutsideTheGraphicsFolderAreTakenOutAndNamed)
{
	const QString graphics = "C:/work/My Project/graphics";
	const std::vector<NLMTLCTRL::SNamedPlace> places = { { "D:/exports/village", "<the export folder>" }, { "C:/Program Files/NeL", "<the folder of the editor>" },
		{ "C:/Users/Jan Boon/AppData/Local/NeL", "<the per-user folder of the editor>" }, { "C:/Users/Jan Boon/AppData/Local/Temp", "<the temporary folder>" },
		{ "C:/Users/Jan Boon", "<the home folder>" }, { "C:/work/My Project", "<the project>" } };
	const auto clean = [&](const char *text) { return NLMTLCTRL::withoutOutsidePaths(QString::fromUtf8(text), graphics, places).toStdString(); };
	// in the graphics folder: as it is, either separator, either letter case on Windows
	EXPECT_EQ("Saved 'C:\\work\\My Project\\graphics\\props\\door.max'.", clean("Saved 'C:\\work\\My Project\\graphics\\props\\door.max'."));
	EXPECT_EQ("C:/work/My Project/graphics/props/door.max is open", clean("C:/work/My Project/graphics/props/door.max is open"));
	// the named places, with the rest of the path below them; quoted or bare, with spaces in their names
	EXPECT_EQ("door.max exported into '<the export folder>' in 3.2 s: 41 files written.", clean("door.max exported into 'D:\\exports\\village' in 3.2 s: 41 files written."));
	EXPECT_EQ("'<the export folder>\\shape\\door.shape' is read-only", clean("'D:\\exports\\village\\shape\\door.shape' is read-only"));
	EXPECT_EQ("The landscape lighting cannot start <the folder of the editor>\\nl_material_editor.exe: no such file",
	    clean("The landscape lighting cannot start C:\\Program Files\\NeL\\nl_material_editor.exe: no such file"));
	EXPECT_EQ("the cache folder '<the per-user folder of the editor>/cache/zone_light/12-1' cannot be written",
	    clean("the cache folder 'C:/Users/Jan Boon/AppData/Local/NeL/cache/zone_light/12-1' cannot be written"));
	EXPECT_EQ("staged in <the temporary folder>\\nl_1", clean("staged in C:\\Users\\Jan Boon\\AppData\\Local\\Temp\\nl_1"));
	EXPECT_EQ("<the home folder>\\Desktop\\notes.txt", clean("C:\\Users\\Jan Boon\\Desktop\\notes.txt"));
	EXPECT_EQ("read from <the project>\\workspace\\common\\process.py", clean("read from C:\\work\\My Project\\workspace\\common\\process.py"));
	// any other place: taken out whole, also unquoted with spaces in its folders, a share, a root, another drive
	EXPECT_EQ("'<a path outside the graphics folder>' is not found", clean("'E:\\other project\\graphics\\crate.png' is not found"));
	EXPECT_EQ("<a path outside the graphics folder> is missing", clean("C:\\Program Files (x86)\\Windows Kits\\10\\bin\\rc.exe is missing"));
	EXPECT_EQ("on <a path outside the graphics folder>, then", clean("on \\\\server\\share\\textures, then"));
	EXPECT_EQ("in <a path outside the graphics folder>.", clean("in /home/jan/ryzom/textures."));
	// a folder whose name starts with a place's name, and a way back up out of a place, are other places
	EXPECT_EQ("<a path outside the graphics folder>", clean("D:\\exports\\village2\\x.shape"));
	EXPECT_EQ("'<a path outside the graphics folder>'", clean("'C:\\work\\My Project\\graphics\\..\\..\\secret.txt'"));
	EXPECT_EQ("'<the project>\\graphics2\\x.max'", clean("'C:\\work\\My Project\\graphics2\\x.max'"));
#ifdef Q_OS_WIN
	EXPECT_EQ("c:\\WORK\\my project\\GRAPHICS\\a.max", clean("c:\\WORK\\my project\\GRAPHICS\\a.max"));
	EXPECT_EQ("'<the export folder>'", clean("'d:\\EXPORTS\\Village'"));
#endif
	// no path: as it is
	for (const char *text : { "see https://wiki.ryzom.dev/a/b", "shape/door.shape and/or 1/2", "Ctrl+Shift+A: Assign", "a ratio of 3 / 4", "" })
		EXPECT_EQ(std::string(text), clean(text));
}

/// The reviewer's cases of the guess (R2 delta, L1 and L2), file: URLs, device paths, rich text, and the paths the editor noted
/// (pathInText), which are replaced by their exact spelling whatever they hold
TEST(MtledCtrlText, ThePathsOfAMessageAreTakenOutWhateverTheyHoldAndMarkupStays)
{
	const QString graphics = "C:/work/My Project/graphics";
	const std::vector<NLMTLCTRL::SNamedPlace> places = { { "C:/work/My Project", "<the project>" } };
	const auto clean = [&](const QString &text, const std::vector<QString> &noted = std::vector<QString>()) {
		NLMTLDOC::CNotedPaths registry;
		for (const QString &n : noted)
			registry.notePath(n);
		return NLMTLCTRL::withoutOutsidePaths(text, graphics, places, &registry).toStdString();
	};
	const std::string outside = "<a path outside the graphics folder>";
	// an apostrophe, a comma and a semicolon inside the names of an unquoted path
	EXPECT_EQ(outside, clean("C:\\temp\\outside place\\Jan's projects\\secret door.max"));
	EXPECT_EQ(outside, clean("C:\\temp\\outside place\\Client A, Inc\\maps\\secret client.max"));
	EXPECT_EQ(outside + " is open", clean("D:\\a; b\\maps\\x.max is open"));
	// the comma and the apostrophe of the sentence still end it
	EXPECT_EQ(outside + ", and " + outside, clean("C:\\one\\a.max, and C:\\two\\b.max"));
	// a quoted path ends at its closing quote, not at an apostrophe inside it
	EXPECT_EQ("'" + outside + "' is not found", clean("'E:\\Jan's files\\secret\\crate.png' is not found"));
	// device paths and a path from the root of the current drive
	EXPECT_EQ(outside + " is locked", clean("\\\\?\\C:\\Users\\Jan\\secret.max is locked"));
	EXPECT_EQ(outside, clean("\\\\.\\C:\\Users\\Jan\\secret.max"));
	EXPECT_EQ(outside, clean("\\\\?\\UNC\\server\\share\\secret.max"));
	EXPECT_EQ("\\\\?\\C:\\work\\My Project\\graphics\\a.max", clean("\\\\?\\C:\\work\\My Project\\graphics\\a.max"));
	EXPECT_EQ("in " + outside, clean("in \\Users\\Jan\\secret.max"));
	// file: URLs, their percent encoding decoded
	EXPECT_EQ("<a href=\"" + outside + "\">secret door.max</a>",
	    clean("<a href=\"file:///C:/temp/outside%20place/Jan's%20projects/secret%20door.max\">secret door.max</a>"));
	EXPECT_EQ("open " + outside, clean("open file:///D:/secret/x.max"));
	EXPECT_EQ("open file:///C:/work/My%20Project/graphics/a.max", clean("open file:///C:/work/My%20Project/graphics/a.max"));
	// rich text: the tags stay, the text between them and the values of their attributes are read
	EXPECT_EQ("<a href=\"recent:0\">secret door.max</a>&nbsp;&nbsp;<span style=\"color:#808080\">" + outside + "</span>",
	    clean("<a href=\"recent:0\">secret door.max</a>&nbsp;&nbsp;<span style=\"color:#808080\">C:\\temp\\outside place\\Jan's projects\\maps</span>"));
	// the guess cannot tell a last folder name without a separator from the sentence: the window notes the forms it shows, with
	// the path each stands for
	NLMTLDOC::CNotedPaths forms;
	forms.noteForm(QString::fromUtf8("C:\\temp\\\xE2\x80\xA6\\Jan's projects"), "C:\\temp\\outside place\\Jan's projects");
	EXPECT_EQ("<span>" + outside + "</span>",
	    NLMTLCTRL::withoutOutsidePaths(QString::fromUtf8("<span>C:\\temp\\\xE2\x80\xA6\\Jan's projects</span>"), graphics, places, &forms).toStdString());
	EXPECT_EQ("<b>bold</b> and <i>a/b</i>", clean("<b>bold</b> and <i>a/b</i>"));
	// a noted path is replaced by its exact spelling, whatever it holds, and its place still named
	const std::vector<QString> noted = { "C:\\odd; name, here\\it's\\x 'y'.max", "C:\\work\\My Project\\notes\\a, b.txt" };
	EXPECT_EQ("saved " + outside + "; done", clean("saved C:\\odd; name, here\\it's\\x 'y'.max; done", noted));
	EXPECT_EQ("<the project>\\notes\\a, b.txt", clean("C:\\work\\My Project\\notes\\a, b.txt", noted));
	EXPECT_EQ("[" + outside + "]", clean("[C:\\odd; name, here\\it's\\x 'y'.max]", noted));
}

/// What the window notes and how the rule finds it (R2 delta, N2): only absolute paths longer than their root and forms with the
/// path they stand for (never a bare name); found where a path may start and a name ends, never inside a longer name; reaching
/// on through the rest of a path below them; the text split into its whole paths by the noted ones and the guess together and
/// each whole path judged once
TEST(MtledCtrlText, NotedPathsAreFoundAtTheirBoundsAndEachWholePathIsJudgedOnce)
{
	const QString graphics = "C:/work/My Project/graphics";
	const std::vector<NLMTLCTRL::SNamedPlace> places = { { "C:/work/My Project", "<the project>", true }, { "D:/exports/village", "<the export folder>" } };
	const std::string outside = "<a path outside the graphics folder>";
	NLMTLDOC::CNotedPaths noted;
	const auto clean = [&](const QString &text) { return NLMTLCTRL::withoutOutsidePaths(text, graphics, places, &noted).toStdString(); };
	// not noted: a root, a share alone, a relative path, a bare name (the start page's form of a file at the graphics root)
	noted.notePath("D:\\");
	noted.notePath("\\\\server\\share\\");
	noted.notePath("relative\\folder");
	noted.noteForm("door.gltf", "C:\\work\\My Project\\graphics\\door.gltf");
	noted.noteForm("D:\\", "D:\\");
	EXPECT_EQ(0, noted.pathCount());
	EXPECT_EQ(0, noted.formCount());
	// a recent file at the root of a drive notes the file, not the drive: a line naming another folder of the drive gives
	// nothing of it (the review: "<a path outside the graphics folder>other project\textures\a.png")
	noted.notePath("D:\\test.max");
	noted.notePath(QDir::toNativeSeparators(QFileInfo("D:/test.max").absolutePath()));
	EXPECT_EQ(1, noted.pathCount());
	EXPECT_EQ("ERROR: cannot open " + outside, clean("ERROR: cannot open D:\\other project\\textures\\a.png"));
	EXPECT_EQ("ERROR: cannot open " + outside, clean("ERROR: cannot open D:\\test.max"));
	// the title of a file at the root of the graphics folder (reproduced by the review): its name as it is, the project named
	noted.notePath("C:\\work\\My Project");
	EXPECT_EQ("door.gltf[*] - NeL Material Editor - <the project>", clean("door.gltf[*] - NeL Material Editor - C:\\work\\My Project"));
	// a path below a noted folder is one path, judged whole: in the graphics folder as it is (the folder tooltips of Select
	// Texture, a tool's line), elsewhere in the project named with the rest below it
	EXPECT_EQ("C:\\work\\My Project\\graphics\\textures\\trees", clean("C:\\work\\My Project\\graphics\\textures\\trees"));
	EXPECT_EQ("'C:\\work\\My Project\\graphics\\textures\\trees' holds 3 textures", clean("'C:\\work\\My Project\\graphics\\textures\\trees' holds 3 textures"));
	EXPECT_EQ("<the project>\\workspace\\common\\process.py", clean("C:\\work\\My Project\\workspace\\common\\process.py"));
#ifdef Q_OS_WIN
	EXPECT_EQ("c:/work/my project/GRAPHICS/b.max", clean("c:/work/my project/GRAPHICS/b.max"));
#endif
	// a noted folder is not the start of a folder of a longer name: that one is judged whole
	noted.notePath("D:\\proj");
	noted.notePath("D:\\exports\\village");
	EXPECT_EQ(outside, clean("D:\\project2\\x.png"));
	EXPECT_EQ(outside + " is open", clean("D:\\proj old\\x.png is open"));
	EXPECT_EQ(outside, clean("D:\\proj(2)\\x.png"));
	EXPECT_EQ(outside, clean("D:\\exports\\village2\\x.shape"));
	EXPECT_EQ("<the export folder>\\shape\\x.shape", clean("D:\\exports\\village\\shape\\x.shape"));
	EXPECT_EQ(outside, clean("C:\\work\\My Project2\\graphics\\x.max"));
	// relative forms: one of a file in the project stays as it is; one of a file elsewhere (from the current folder) names its
	// folders, and is taken out
	noted.noteForm("textures\\door.png", "C:\\work\\My Project\\graphics\\textures\\door.png");
	noted.noteForm("workspace\\common\\process.py", "C:\\work\\My Project\\workspace\\common\\process.py");
	noted.noteForm("secret client\\maps\\door.max", "E:\\clients\\secret client\\maps\\door.max");
	EXPECT_EQ(3, noted.formCount());
	EXPECT_EQ("Opened textures\\door.png.", clean("Opened textures\\door.png."));
	EXPECT_EQ("read workspace\\common\\process.py", clean("read workspace\\common\\process.py"));
	EXPECT_EQ("Opened " + outside + ".", clean("Opened secret client\\maps\\door.max."));
	EXPECT_EQ("Opened " + outside, clean("Opened secret client\\maps\\door.max\\..\\x"));
	// inside a longer name a form is not found ("mysecret client" is no form the window showed)
	EXPECT_EQ("mysecret client\\maps\\door.max", clean("mysecret client\\maps\\door.max"));
	// an elided form: as it is for a path of the graphics folder, taken out for a path outside
	noted.noteForm(QString::fromUtf8("C:\\work\\\xE2\x80\xA6\\textures"), "C:\\work\\My Project\\graphics\\textures");
	noted.noteForm(QString::fromUtf8("E:\\clients\\\xE2\x80\xA6\\maps"), "E:\\clients\\secret client\\maps");
	EXPECT_EQ(QString::fromUtf8("<span>C:\\work\\\xE2\x80\xA6\\textures</span>").toStdString(), clean(QString::fromUtf8("<span>C:\\work\\\xE2\x80\xA6\\textures</span>")));
	EXPECT_EQ("<span>" + outside + "</span>", clean(QString::fromUtf8("<span>E:\\clients\\\xE2\x80\xA6\\maps</span>")));
	// the same path noted and written twice, and a path the window did not note beside them: each whole path once
	noted.notePath("C:\\odd, name\\it's\\x.max");
	EXPECT_EQ(outside + " and " + outside + ", then C:\\work\\My Project\\graphics\\a.max",
	    clean("C:\\odd, name\\it's\\x.max and C:\\odd, name\\it's\\x.max, then C:\\work\\My Project\\graphics\\a.max"));
	// a form noted again stands for the path of its last noting; forgotten, nothing is found
	noted.noteForm("textures\\door.png", "E:\\clients\\textures\\door.png");
	EXPECT_EQ("Opened " + outside + ".", clean("Opened textures\\door.png."));
	noted.forget();
	EXPECT_EQ(0, noted.pathCount() + noted.formCount());
	EXPECT_EQ("Opened textures\\door.png.", clean("Opened textures\\door.png."));
}

/// The noted paths and forms are bounded each on their own, the least recently noted going first; any thread
TEST(MtledCtrlText, TheNotedPathsKeepTheMostRecentlyNotedAndTakeAnyThread)
{
	NLMTLDOC::CNotedPaths noted(3, 2);
	NLMTLDOC::SNotedMatch match;
	noted.notePath("C:\\a\\one");
	noted.notePath("C:\\a\\two");
	noted.notePath("C:\\a\\three");
	noted.notePath("C:\\a\\one");
	noted.notePath("C:\\a\\four");
	EXPECT_EQ(3, noted.pathCount());
	EXPECT_TRUE(noted.match("C:\\a\\one", 0, match));
	EXPECT_FALSE(noted.match("C:\\a\\two", 0, match));
	EXPECT_TRUE(noted.match("C:\\a\\four is", 0, match));
	EXPECT_EQ(9, match.Length);
	EXPECT_FALSE(match.Form);
	noted.noteForm("x\\y", "C:\\a\\x\\y");
	noted.noteForm("x\\z", "C:\\a\\x\\z");
	noted.noteForm("x\\w", "C:\\a\\x\\w");
	EXPECT_EQ(2, noted.formCount());
	EXPECT_EQ(3, noted.pathCount());
	EXPECT_FALSE(noted.match("x\\y", 0, match));
	ASSERT_TRUE(noted.match("x\\w", 0, match));
	EXPECT_TRUE(match.Form);
	EXPECT_TRUE(match.Relative);
	EXPECT_EQ("C:\\a\\x\\w", match.Path.toStdString());
	// a path noted at every redraw keeps its place and the bound
	for (int i = 0; i < 5000; ++i)
		noted.notePath("C:\\a\\one");
	EXPECT_EQ(3, noted.pathCount());
	EXPECT_TRUE(noted.match("C:\\a\\four", 0, match));
	// threads noting while another finds
	NLMTLDOC::CNotedPaths shared;
	std::vector<std::thread> threads;
	for (int t = 0; t < 4; ++t)
	{
		threads.push_back(std::thread([&shared, t]() {
			for (int i = 0; i < 5000; ++i)
				shared.notePath(QString("C:\\thread_%1\\file_%2.max").arg(t).arg(i));
		}));
	}
	int found = 0;
	for (int i = 0; i < 5000; ++i)
		found += shared.match(QString("C:\\thread_0\\file_%1.max").arg(i), 0, match) ? 1 : 0;
	for (std::thread &thread : threads)
		thread.join();
	EXPECT_EQ(NLMTLDOC::MaxNotedPaths, shared.pathCount());
	EXPECT_GE(found, 0);
}

/// The cost of the rule with a full registry, on a typical text and on a large one (R2 delta, N2: every call copied and sorted
/// every noted path and compared each at every place of the text; measured before at 0.5 ms and 12 s on this machine)
TEST(MtledCtrlText, TheRuleStaysCheapWithAFullRegistry)
{
	const QString graphics = "C:/bench/project/graphics";
	const std::vector<NLMTLCTRL::SNamedPlace> places = { { "C:/bench/project", "<the project>", true }, { "C:/Users/Jan/AppData/Local/Temp", "<the temporary folder>" } };
	NLMTLDOC::CNotedPaths noted;
	for (int i = 0; i < NLMTLDOC::MaxNotedPaths; ++i)
		noted.notePath(QString("C:/bench/project/graphics/textures/folder_%1/texture_%2.dds").arg(i / 64).arg(i));
	for (int i = 0; i < NLMTLDOC::MaxNotedForms; ++i)
		noted.noteForm(QString::fromUtf8("C:\\bench\\project\\\xE2\x80\xA6\\folder_%1").arg(i), QString("C:/bench/project/graphics/textures/folder_%1").arg(i));
	ASSERT_EQ(NLMTLDOC::MaxNotedPaths, noted.pathCount());
	ASSERT_EQ(NLMTLDOC::MaxNotedForms, noted.formCount());
	const QString typical = "'C:\\bench\\project\\graphics\\textures\\folder_3\\texture_200.dds' is not found in the texture folders of the build workspace";
	QString large;
	for (int i = 0; i < 2000; ++i)
		large += QString("  shape: C:\\bench\\project\\graphics\\textures\\folder_%1\\texture_%2.dds written, read from D:\\other place\\maps\\m_%2.max\n").arg(i / 64).arg(i);
	QElapsedTimer timer;
	timer.start();
	const int n = 200;
	QString typicalOut;
	for (int i = 0; i < n; ++i)
		typicalOut = NLMTLCTRL::withoutOutsidePaths(typical, graphics, places, &noted);
	const double typicalMs = timer.nsecsElapsed() / 1e6 / n;
	timer.restart();
	const QString largeOut = NLMTLCTRL::withoutOutsidePaths(large, graphics, places, &noted);
	const double largeMs = timer.nsecsElapsed() / 1e6;
	printf("the rule: typical %d characters %.4f ms a call; large %d characters %.1f ms\n", (int)typical.size(), typicalMs, (int)large.size(), largeMs);
	EXPECT_EQ(typical.toStdString(), typicalOut.toStdString());
	EXPECT_EQ(-1, largeOut.indexOf("other place"));
	EXPECT_EQ(2000, largeOut.count("<a path outside the graphics folder>"));
	EXPECT_EQ(2000, largeOut.count("C:\\bench\\project\\graphics\\textures\\folder_"));
	// bounds far above what a machine of the build takes, far below what the earlier registry took
	EXPECT_LT(typicalMs, 5.0);
	EXPECT_LT(largeMs, 2000.0);
}

/// Every text of the window an endpoint with untrusted content gives comes without the places of disk outside the graphics
/// folder (README.md, Trusted content): the status line and its error, the title, the words of a dialog, the texts and tooltips of the widgets (ui.tree,
/// ui.dialogs), the messages of the scene and of its materials, and the events that carry them; a path in the graphics folder
/// stays.
TEST(MtledCtrl, AnEndpointWithUntrustedContentGivesTheTextsOfTheWindowWithoutPlacesOutsideTheGraphicsFolder)
{
	CCtrlFixture f(false);
	const QString otherProject = QDir::cleanPath(f.Editor.Project.scratch().filePath("other project"));
	const QString otherTexture = otherProject + "/graphics/props/crate.png";
	f.Editor.Project.writeGltfModel("models/quads.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	CMainWindow *window = f.Editor.window();
	// the places: the export folder (outside the project), the folder of the editor and its tools, the per-user folder, the
	// temporary and home folders, the other project
	const QString exportFolder = QDir::cleanPath(f.Editor.Project.scratch().filePath("export of texts"));
	const QString editor = QDir::cleanPath(QCoreApplication::applicationDirPath());
	const QString user = QDir::cleanPath(NLMTLDOC::userFolder());
	const QString temp = QDir::cleanPath(QDir::tempPath());
	const std::vector<std::string> forms = placeForms({ exportFolder, editor, NLMTLDOC::exportToolFolder(), user, temp, QDir::homePath(), otherProject });
	const QString inside = QDir::toNativeSeparators(f.Editor.Project.file("models/quads.gltf"));
	const QString text = QString("Exported into '%1' with %2 (the log: %3; staged in %4); the texture '%5'; the scene %6")
	                         .arg(QDir::toNativeSeparators(exportFolder + "/shape"), QDir::toNativeSeparators(editor + "/shape_lightmapper.exe"),
	                             QDir::toNativeSeparators(user + "/nl_material_editor.log"), temp + "/nl_export_1", otherTexture, inside);
	uint64 before = 0;
	f.run([&](CCtrlTestClient &client) {
		expectNoPlace(forms, ok(client, "doc.open", json("{\"path\": \"models/quads.gltf\"}"), 70000), "doc.open");
		before = nextEvent(client);
	});
	// the user gives a material a texture of another project by its absolute path: the messages of the material say it
	NLMTLDOC::CDocument *doc = f.Editor.document();
	ASSERT_TRUE(doc);
	NLMTLDOC::TNodeId red = NLMTLDOC::NoNode;
	for (NLMTLDOC::TNodeId id : doc->materialList())
	{
		if (doc->node(id)->name() == "Red")
			red = id;
	}
	ASSERT_NE(NLMTLDOC::NoNode, red);
	ASSERT_TRUE(doc->setTexMapFile(red, 0, QDir::toNativeSeparators(otherTexture).toStdString(), &error)) << error.toStdString();
	f.Editor.settle(100);
	f.run([&](CCtrlTestClient &client) {
		expectNoPlace(forms, ok(client, "doc.capabilities"), "doc.capabilities");
		expectNoPlace(forms, ok(client, "doc.undo_stack"), "doc.undo_stack");
		const CJsonValue tree = ok(client, "material.tree");
		expectNoPlace(forms, tree, "material.tree");
		const CJsonValue get = ok(client, "material.get", CJsonValue::object().set("material", materialId(tree, "Red")));
		expectNoPlace(forms, get, "material.get");
		// the texture of the other project is said, named, not given
		EXPECT_NE(std::string::npos, get.get("problems").toString().find("<a path outside the graphics folder>")) << get.get("problems").toString();
		expectNoPlace(forms, events(client, { "undo_changed", "material_changed" }, before, 3000), "the events of the edit");
	});
	// the status line, its error, the title, a label and its tooltip
	uint64 from = 0;
	f.run([&](CCtrlTestClient &client) { from = nextEvent(client); });
	// (the passing one after the error: it stands over what waits, and an error that comes would take it away)
	window->showError(text);
	window->showHint(text, 120000);
	const QString title = window->windowTitle();
	window->setWindowTitle(text);
	QLabel *label = new QLabel(text, window->statusBar());
	label->setObjectName("pathsLabel");
	label->setToolTip(text);
	window->statusBar()->addWidget(label);
	label->show();
	f.Editor.settle(50);
	f.run([&](CCtrlTestClient &client) {
		const CJsonValue state = ok(client, "app.state");
		expectNoPlace(forms, state, "app.state");
		EXPECT_NE(std::string::npos, state.get("status").getString().find("'<a path outside the graphics folder>' with <the folder of the editor>"))
		    << state.get("status").getString();
		// a path in the graphics folder stays
		EXPECT_NE(std::string::npos, state.get("error").getString().find(inside.toStdString())) << state.get("error").getString();
		// the message that waits under it, with its level
		EXPECT_EQ(state.get("message").get("level").getString(), "error") << state.toString();
		EXPECT_EQ(state.get("message").get("text").getString(), state.get("error").getString());
		expectNoPlace(forms, ok(client, "ctrl.state"), "ctrl.state");
		const CJsonValue shown = events(client, { "status", "error_shown" }, from, 5000);
		EXPECT_TRUE(hasEvent(shown, "status")) << shown.toString();
		EXPECT_TRUE(hasEvent(shown, "error_shown")) << shown.toString();
		expectNoPlace(forms, shown, "the events status and error_shown");
		const CJsonValue labelTree = ok(client, "ui.tree", json("{\"root\": \"pathsLabel\", \"depth\": 0}"));
		EXPECT_NE(std::string::npos, labelTree.toString().find("tooltip")) << labelTree.toString();
		expectNoPlace(forms, labelTree, "ui.tree of a label");
		expectNoPlace(forms, ok(client, "ui.tree", json("{\"depth\": 3}")), "ui.tree of the window");
	});
	window->setWindowTitle(title);
	delete label;
	// a dialog of the window: its title and words
	QMessageBox *box = new QMessageBox(QMessageBox::Warning, QString("Export into %1").arg(QDir::toNativeSeparators(exportFolder)), text, QMessageBox::Ok, window);
	box->setWindowModality(Qt::ApplicationModal);
	box->show();
	f.Editor.settle(50);
	f.run([&](CCtrlTestClient &client) {
		const CJsonValue dialogs = ok(client, "ui.dialogs");
		EXPECT_NE(std::string::npos, dialogs.toString().find("Exported into")) << dialogs.toString();
		expectNoPlace(forms, dialogs, "ui.dialogs");
		expectNoPlace(forms, ok(client, "app.state"), "app.state with a dialog");
		expectNoPlace(forms, ok(client, "ctrl.state"), "ctrl.state with a dialog");
		const CJsonValue opened = events(client, { "dialog_opened" }, from, 5000);
		EXPECT_TRUE(hasEvent(opened, "dialog_opened")) << opened.toString();
		expectNoPlace(forms, opened, "the event dialog_opened");
	});
	box->close();
	delete box;
}

#ifdef NL_MTLED_WITH_MAX
/// The texts of the view's calculations: a lighting of the landscape that fails in the per-user cache folder says the
/// folder by its name while the content of the endpoint is untrusted, in view.state and in its event.
TEST(MtledCtrl, AnEndpointWithUntrustedContentGivesTheLandscapeLightingFailureWithoutThePerUserFolder)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f(false);
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	if (!f.Editor.viewReady())
		GTEST_SKIP() << f.Editor.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.Editor.openFile(corpusGraphics() + "/landscape/ligo/jungle/max/zonematerial-jungle-1.max", error)) << error.toStdString();
	// a per-user folder where the cache folder of the lighting cannot be made: the failure names the folder
	const QByteArray userBefore = qgetenv("NL_MTLED_USER_DIR");
	const QString user = QDir::cleanPath(f.Editor.Project.scratch().filePath("unwritable user"));
	QDir().mkpath(user);
	{
		QFile blocker(user + "/cache");
		ASSERT_TRUE(blocker.open(QIODevice::WriteOnly));
		blocker.write("a file where the cache folder would be");
	}
	qputenv("NL_MTLED_USER_DIR", QDir::toNativeSeparators(user).toUtf8());
	CZoneLightPreview *preview = f.Editor.controller()->zoneLighting();
	uint64 from = 0;
	f.run([&](CCtrlTestClient &client) {
		from = nextEvent(client);
		// a scene of zones alone: no lightmap receiver, and the switch is there for its landscape
		const CJsonValue lightmaps = ok(client, "view.state").get("lighting").get("lightmaps");
		EXPECT_TRUE(lightmaps.get("available").getBool()) << lightmaps.toString();
		EXPECT_FALSE(lightmaps.has("unavailable")) << lightmaps.toString();
		// the zone of a patch node is hidden and shown through the endpoint as its eye in the Scene panel does it
		const CJsonValue zones = ok(client, "view.state").get("landscape").get("zones");
		ASSERT_GT(zones.size(), 0u);
		EXPECT_TRUE(zones.at(0).get("shown").getBool()) << zones.toString();
		CJsonValue patch = CJsonValue::array();
		patch.push(CJsonValue(zones.at(0).get("node").getInt(0)));
		const CJsonValue hidden = ok(client, "view.visibility", CJsonValue::object().set("nodes", patch).set("visible", false));
		ASSERT_EQ(hidden.get("hidden").size(), 1u) << hidden.toString();
		EXPECT_EQ(hidden.get("hidden").at(0).getInt(0), zones.at(0).get("node").getInt(-1));
		EXPECT_FALSE(ok(client, "view.state").get("landscape").get("zones").at(0).get("shown").getBool());
		EXPECT_EQ(ok(client, "view.visibility", CJsonValue::object().set("nodes", patch).set("visible", true)).get("hidden").size(), 0u);
		EXPECT_TRUE(ok(client, "view.state").get("landscape").get("zones").at(0).get("shown").getBool());
	});
	SLighting lighting = f.Editor.window()->lighting()->lighting();
	lighting.Lightmaps = true;
	f.Editor.window()->lighting()->setLighting(lighting);
	const bool failed = waitUntil([preview]() { return preview->status().State == "failed"; }, 30000);
	const QStringList failures = preview->status().Failures;
	const std::vector<std::string> forms = placeForms({ user });
	f.run([&](CCtrlTestClient &client) {
		const CJsonValue state = ok(client, "view.state");
		expectNoPlace(forms, state, "view.state");
		const CJsonValue lit = state.get("landscape").get("lighting");
		EXPECT_NE(std::string::npos, lit.toString().find("<the per-user folder of the editor>")) << lit.toString();
		const CJsonValue finished = events(client, { "landscape_lighting_finished" }, from, 10000);
		EXPECT_TRUE(hasEvent(finished, "landscape_lighting_finished")) << finished.toString();
		expectNoPlace(forms, finished, "the event landscape_lighting_finished");
	});
	qputenv("NL_MTLED_USER_DIR", userBefore);
	ASSERT_TRUE(failed) << preview->status().State.toStdString();
	EXPECT_TRUE(failures.join(" ").contains(user)) << "the failure names the folder in the window: " << failures.join(" ").toStdString();
}
#endif

namespace {

/// A list of one node id, for the arguments of the scene methods
CJsonValue idList(sint64 id)
{
	CJsonValue list = CJsonValue::array();
	list.push(CJsonValue(id));
	return list;
}

} // namespace

/// What an overwrite does to the version on disk now, by what the backup beside a .max file holds: doc.check_disk and
/// app.state say it for a file that changed on disk, and the overwrite's answer says what it did.
TEST(MtledCtrl, TheOverwriteSaysWhatBecomesOfTheVersionOnDisk)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(NLMTLCORPUS::StaticMesh, error)) << error.toStdString();
	const QString original = corpusGraphics() + "/" + NLMTLCORPUS::StaticMesh;
	const QString model = f.Editor.Project.file(NLMTLCORPUS::StaticMesh);
	const QString bak = model + ".bak";
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	const std::string file = NLMTLCORPUS::StaticMesh;
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file).set("timeout_ms", 150000), 160000);
		// an edit of a material that takes one
		const CJsonValue tree = ok(client, "material.tree");
		bool edited = false;
		for (uint i = 0; i < tree.get("materials").size() && !edited; ++i)
		{
			const CJsonValue &m = tree.get("materials").at(i);
			edited = client.call("material.set", CJsonValue::object().set("material", m.get("id").getInt(0)).set("values", json("{\"bTwoSided\": true}"))).Ok
			    || client.call("material.set", CJsonValue::object().set("material", m.get("id").getInt(0)).set("values", json("{\"bTwoSided\": false}"))).Ok;
		}
		ASSERT_TRUE(edited) << tree.toString();
		// another program writes the file
		QThread::msleep(1100);
		{
			QFile file(model);
			ASSERT_TRUE(file.open(QIODevice::Append));
			file.write("x");
		}
		struct SCase
		{
			const char *Backup;
			const char *Said;
			bool WithoutCopy;
		};
		const SCase cases[] = {
			{ nullptr, "is copied to the backup 'chutea.max.bak' before it is replaced", false },
			{ "not a max file", "The backup 'chutea.max.bak' is not a complete file", false },
			{ "complete", "The version on disk now is replaced without a copy: the backup 'chutea.max.bak'", true },
		};
		for (const SCase &c : cases)
		{
			SCOPED_TRACE(c.Said);
			QFile::remove(bak);
			if (c.Backup && QByteArray(c.Backup) == "complete")
				ASSERT_TRUE(QFile::copy(original, bak));
			else if (c.Backup)
			{
				QFile file(bak);
				ASSERT_TRUE(file.open(QIODevice::WriteOnly));
				file.write(c.Backup);
			}
			const CJsonValue checked = ok(client, "doc.check_disk");
			ASSERT_TRUE(checked.get("changed_on_disk").getBool()) << checked.toString();
			EXPECT_NE(checked.get("overwrite_consequence").getString().find(c.Said), std::string::npos) << checked.toString();
			EXPECT_EQ(checked.get("overwrite_without_copy").getBool(), c.WithoutCopy) << checked.toString();
			const CJsonValue scene = ok(client, "app.state").get("scene");
			EXPECT_NE(scene.get("overwrite_consequence").getString().find(c.Said), std::string::npos) << scene.toString();
		}
		// the overwrite says what it did: the version on disk had no copy
		const CJsonValue written = ok(client, "doc.resolve_disk_change", json("{\"action\": \"overwrite\"}"));
		EXPECT_NE(written.get("overwrite_consequence").getString().find("replaced without a copy"), std::string::npos) << written.toString();
		EXPECT_TRUE(written.get("overwrite_without_copy").getBool()) << written.toString();
		// in step now: nothing to say
		const CJsonValue after = ok(client, "doc.check_disk");
		EXPECT_FALSE(after.get("changed_on_disk").getBool());
		EXPECT_FALSE(after.has("overwrite_consequence")) << after.toString();
	});
}

TEST(MtledCtrl, SceneNodesSelectionAndAssignment)
{
	CCtrlFixture f;
	f.Editor.Project.writeGltfModel("models/quads.gltf");
	const QString street = QString::fromUtf8(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";
	ASSERT_TRUE(QFileInfo(street).isFile()) << street.toStdString();
	QDir().mkpath(f.Editor.Project.file("max"));
	ASSERT_TRUE(QFile::copy(street, f.Editor.Project.file("max/street.max")));
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/quads.gltf\"}"), 70000);
		// the tree: two meshes at the top, their primitives and materials
		const CJsonValue scene = ok(client, "scene.nodes");
		EXPECT_EQ(scene.get("top_level").size(), 2u) << scene.toString();
		const CJsonValue *found[2] = { nullptr, nullptr };
		for (uint i = 0; i < scene.get("nodes").size(); ++i)
		{
			const std::string name = scene.get("nodes").at(i).get("name").getString();
			if (name == "Left" || name == "Right")
				found[name == "Left" ? 0 : 1] = &scene.get("nodes").at(i);
		}
		ASSERT_TRUE(found[0] && found[1]) << scene.toString();
		const CJsonValue &left = *found[0];
		EXPECT_EQ(left.get("kind").getString(), "mesh");
		ASSERT_EQ(left.get("primitives").size(), 1u);
		EXPECT_EQ(left.get("primitives").at(0).get("material").get("name").getString(), "Red");
		EXPECT_EQ(left.get("primitives").at(0).get("file_mesh").getInt(-1), 0);
		EXPECT_TRUE(left.get("takes_material").getBool());
		const sint64 leftId = left.get("id").getInt(0);
		const sint64 rightId = found[1]->get("id").getInt(0);
		const CJsonValue filtered = ok(client, "scene.nodes", json("{\"filter\": \"righ\"}"));
		ASSERT_EQ(filtered.get("nodes").size(), 1u) << filtered.toString();
		EXPECT_EQ(filtered.get("nodes").at(0).get("id").getInt(0), rightId);
		const uint total = (uint)scene.get("total").getInt(0);
		const CJsonValue page = ok(client, "scene.nodes", CJsonValue::object().set("offset", total - 1).set("limit", 1));
		ASSERT_EQ(page.get("nodes").size(), 1u) << page.toString();
		EXPECT_EQ(page.get("nodes").at(0).get("id").getInt(0), scene.get("nodes").at(total - 1).get("id").getInt(0));
		EXPECT_EQ(ok(client, "scene.nodes", json("{\"kind\": \"light\"}")).get("nodes").size(), 0u);

		// every material with its uses
		const CJsonValue list = ok(client, "material.list");
		uint64 red = 0, blue = 0;
		for (uint i = 0; i < list.get("materials").size(); ++i)
		{
			const CJsonValue &m = list.get("materials").at(i);
			if (m.get("name").getString() == "Red")
			{
				red = (uint64)m.get("id").getInt(0);
				ASSERT_EQ(m.get("uses").size(), 1u) << m.toString();
				EXPECT_EQ(m.get("uses").at(0).get("kind").getString(), "node");
				EXPECT_EQ(m.get("uses").at(0).get("node").getInt(0), leftId);
				EXPECT_EQ(m.get("use_text").getString(), "on 'Left'");
			}
			if (m.get("name").getString() == "Blue")
				blue = (uint64)m.get("id").getInt(0);
		}
		ASSERT_NE(red, 0u);
		ASSERT_NE(blue, 0u);

		// the selection of nodes: the current material follows, the Material panel shows it
		uint64 from = nextEvent(client);
		const CJsonValue selected = ok(client, "scene.select", CJsonValue::object().set("nodes", idList(rightId)));
		EXPECT_EQ(selected.get("current_material").get("name").getString(), "Blue") << selected.toString();
		EXPECT_TRUE(selected.get("material_panel").getBool());
		const CJsonValue state = ok(client, "view.state");
		ASSERT_EQ(state.get("selection").get("nodes").size(), 1u) << state.toString();
		EXPECT_EQ((uint64)state.get("selection").get("current_material").getInt(0), blue);
		EXPECT_TRUE(hasEvent(events(client, { "node_selection_changed" }, from, 5000), "node_selection_changed"));
		EXPECT_TRUE(refused(client, "scene.select", json("{\"nodes\": [99]}")).find("no node 99") != std::string::npos);

		// assigning: a check, the command, its undo; the save writes the material index of the primitive
		const CJsonValue check = ok(client, "material.assign", CJsonValue::object().set("nodes", idList(leftId)).set("material", blue).set("check", true));
		EXPECT_TRUE(check.get("checks").at(0).get("allowed").getBool()) << check.toString();
		const CJsonValue none = ok(client, "material.assign", CJsonValue::object().set("nodes", idList(leftId)).set("none", true).set("check", true));
		EXPECT_FALSE(none.get("checks").at(0).get("allowed").getBool()) << none.toString();
		from = nextEvent(client);
		const CJsonValue assigned = ok(client, "material.assign", CJsonValue::object().set("nodes", idList(leftId)).set("material", blue));
		EXPECT_TRUE(assigned.get("changed").getBool()) << assigned.toString();
		EXPECT_EQ(assigned.get("undo_text").getString(), "Assign 'Blue' to 'Left'");
		EXPECT_EQ(assigned.get("uses").getString(), "on 2 nodes");
		EXPECT_TRUE(hasEvent(events(client, { "assignment_changed" }, from, 5000), "assignment_changed"));
		EXPECT_TRUE(refused(client, "material.assign", json("{\"nodes\": [1]}")).find("needs material") != std::string::npos);
		const CJsonValue saved = ok(client, "doc.save");
		EXPECT_TRUE(saved.get("written").getBool()) << saved.toString();
		QFile model(f.Editor.Project.file("models/quads.gltf"));
		ASSERT_TRUE(model.open(QIODevice::ReadOnly));
		const QByteArray text = model.readAll();
		EXPECT_TRUE(text.contains("\"indices\":4,\"material\":1}]},{\"primitives\":[{\"attributes\":{\"POSITION\":1,\"NORMAL\":3},\"indices\":4,\"material\":1}")) << text.left(700).toStdString();
		ok(client, "doc.undo");
		EXPECT_EQ(ok(client, "scene.nodes").get("nodes").at(0).get("primitives").at(0).get("material").get("name").getString(), "Red");

		// the view: the node under a point, hidden and shown, the flash of the selection, the grid
		const QImage picture = screenshot(client);
		ASSERT_FALSE(picture.isNull());
		sint64 pickedX = -1, pickedY = -1, picked = 0;
		for (int y = picture.height() / 4; y < picture.height() * 3 / 4 && picked == 0; y += 8)
		{
			for (int x = picture.width() / 8; x < picture.width() * 7 / 8 && picked == 0; x += 8)
			{
				const CJsonValue at = ok(client, "view.pick_node", CJsonValue::object().set("x", (sint32)x).set("y", (sint32)y));
				if (!at.get("node").isNull())
				{
					picked = at.get("node").getInt(0);
					pickedX = x;
					pickedY = y;
					EXPECT_FALSE(at.get("material").isNull()) << at.toString();
				}
			}
		}
		ASSERT_NE(picked, 0) << "a quad is under some point of the view";
		const CJsonValue hidden = ok(client, "view.visibility", CJsonValue::object().set("nodes", idList(picked)).set("visible", false));
		ASSERT_EQ(hidden.get("hidden").size(), 1u) << hidden.toString();
		const CJsonValue under = ok(client, "view.pick_node", CJsonValue::object().set("x", (sint32)pickedX).set("y", (sint32)pickedY));
		EXPECT_TRUE(under.get("node").isNull() || under.get("node").getInt(0) != picked) << under.toString();
		EXPECT_EQ(ok(client, "view.visibility", CJsonValue::object().set("nodes", idList(picked)).set("visible", true)).get("hidden").size(), 0u);
		const CJsonValue reselect = ok(client, "view.pick_node", CJsonValue::object().set("x", (sint32)pickedX).set("y", (sint32)pickedY).set("select", true));
		EXPECT_EQ(reselect.get("node").getInt(0), picked);
		EXPECT_FALSE(reselect.get("current_material").isNull()) << reselect.toString();
		ok(client, "view.highlight", json("{\"enabled\": true}"));
		EXPECT_TRUE(ok(client, "view.highlight_nodes").get("flashing").getBool());
		const CJsonValue grid = ok(client, "view.grid", json("{\"enabled\": true}"));
		EXPECT_TRUE(grid.get("enabled").getBool()) << grid.toString();
		EXPECT_GT(grid.get("step").getNumber(), 0.0);
		EXPECT_TRUE(ok(client, "view.state").get("grid").getBool());
		const QImage withGrid = screenshot(client);
		EXPECT_FALSE(withGrid == picture) << "the grid shows";
		EXPECT_FALSE(ok(client, "view.grid", json("{\"enabled\": false}")).get("enabled").getBool());
		// the display switches and the outline of the selected node (selected above)
		const std::string dirtyBefore = ok(client, "app.state").get("dirty").toString();
		const CJsonValue display = ok(client, "view.display");
		EXPECT_EQ(display.get("surface").getString(), "shaded") << display.toString();
		EXPECT_EQ(display.get("textures").getString(), "textured");
		EXPECT_TRUE(display.get("outline").getBool());
		EXPECT_EQ(display.get("outlined_view_nodes").size(), 1u) << display.toString();
		EXPECT_EQ(display.get("checker_cell_texels").getInt(0), 64) << "the trame's cells";
		EXPECT_EQ(display.get("textures_without_alpha").getInt(-1), 0);
		EXPECT_TRUE(display.get("textures_problem").getString().empty());
		const QImage outlined = screenshot(client);
		EXPECT_EQ(ok(client, "view.state").get("outlined_in_last_frame").getInt(0), 1);
		const CJsonValue changed = ok(client, "view.display", json("{\"surface\": \"wire\", \"textures\": \"checker\", \"outline\": false}"));
		EXPECT_EQ(changed.get("surface").getString(), "wire") << changed.toString();
		EXPECT_EQ(changed.get("textures").getString(), "checker");
		EXPECT_FALSE(changed.get("outline").getBool());
		const CJsonValue viewState = ok(client, "view.state");
		EXPECT_EQ(viewState.get("surface").getString(), "wire") << viewState.toString();
		EXPECT_EQ(viewState.get("textures").getString(), "checker");
		const QImage wired = screenshot(client);
		EXPECT_FALSE(wired == outlined) << "the wireframe shows";
		EXPECT_EQ(ok(client, "view.state").get("outlined_in_last_frame").getInt(0), 0) << "the outline off";
		EXPECT_EQ(ok(client, "view.display").get("textures_shown").getString(), "checker") << "the materials of the view follow at the frame";
		EXPECT_FALSE(refused(client, "view.display", json("{\"surface\": \"solid\"}")).empty());
		EXPECT_EQ(ok(client, "view.state").get("surface").getString(), "wire") << "a refused call changes nothing";
		ok(client, "view.display", json("{\"surface\": \"shaded\", \"textures\": \"textured\", \"outline\": true}"));
		// what of the scene the view shows, the view filter: every shape of this model is an exported one
		EXPECT_EQ(display.get("show").getString(), "exported") << display.toString();
		// (the preset of what the game draws: the exported shapes, the particle systems and the landscape zones)
		ASSERT_EQ(display.get("shown").size(), 3u) << display.toString();
		EXPECT_EQ(display.get("shown").at(0).getString(), "exported");
		EXPECT_EQ(display.get("shown").at(1).getString(), "particles");
		EXPECT_EQ(display.get("shown").at(2).getString(), "zones");
		ASSERT_EQ(display.get("show_categories").size(), (uint)ShowCategoryCount) << display.toString();
		EXPECT_EQ(display.get("show_categories").at(0).get("name").getString(), "exported");
		EXPECT_TRUE(display.get("show_categories").at(0).get("shown").getBool(false));
		EXPECT_GT(display.get("show_categories").at(0).get("nodes").getInt(0), 0) << display.toString();
		EXPECT_TRUE(display.get("everything_unavailable").isNull()) << "the reason of the old switch is gone: no entry is disabled";
		// a category the view shows nothing of for this kind of file says why: a model file holds no PACS primitive, and
		// the lights of this one (no file of the .max converter) are where the lighting reads them
		EXPECT_TRUE(display.get("show_categories").at((uint)ShowPacs).get("not_shown").getString().find("objects of a .max file") != std::string::npos)
		    << display.toString();
		EXPECT_TRUE(display.get("show_categories").at((uint)ShowLights).get("not_shown").isNull()) << display.toString();
		EXPECT_TRUE(display.get("show_categories").at((uint)ShowExported).get("not_shown").isNull()) << display.toString();
		EXPECT_GT(display.get("view_nodes").getInt(0), 0);
		EXPECT_EQ(display.get("view_nodes").getInt(-1), display.get("view_nodes_in_show").getInt(-2));
		EXPECT_EQ(display.get("view_nodes").getInt(-1), display.get("view_nodes_drawn").getInt(-2));
		const CJsonValue everything = ok(client, "view.display", json("{\"show\": \"everything\"}"));
		EXPECT_EQ(everything.get("show").getString(), "everything") << everything.toString();
		EXPECT_EQ(everything.get("view_nodes_in_show").getInt(-1), display.get("view_nodes").getInt(-2));
		EXPECT_EQ(ok(client, "view.state").get("show").getString(), "everything");
		EXPECT_EQ(everything.get("shown").size(), (uint)ShowCategoryCount) << everything.toString();
		// a model file holds only what it exports: the other categories have no node, and their entries stay enabled
		for (uint i = 1; i < everything.get("show_categories").size(); ++i)
		{
			EXPECT_EQ(everything.get("show_categories").at(i).get("nodes").getInt(-1), 0) << everything.get("show_categories").at(i).toString();
			EXPECT_TRUE(everything.get("show_categories").at(i).get("shown").getBool(false));
		}
		for (int i = 0; i < ShowCategoryCount; ++i)
		{
			EXPECT_TRUE(f.Editor.window()->showAction((TShowCategory)i)->isEnabled());
			EXPECT_TRUE(f.Editor.window()->showAction((TShowCategory)i)->isChecked()) << "View > Show follows";
		}
		EXPECT_EQ(f.Editor.window()->showButton()->text(), QString("Show: Everything"));
		EXPECT_FALSE(refused(client, "view.display", json("{\"show\": \"all\"}")).empty());
		// the categories themselves: custom
		const CJsonValue custom = ok(client, "view.display", json("{\"shown\": [\"exported\", \"lights\", \"pacs\"]}"));
		EXPECT_EQ(custom.get("show").getString(), "custom") << custom.toString();
		EXPECT_EQ(custom.get("shown").size(), 3u) << custom.toString();
		EXPECT_EQ(ok(client, "view.state").get("shown").getString(), "exported,lights,pacs");
		EXPECT_TRUE(f.Editor.window()->showAction(ShowLights)->isChecked());
		EXPECT_FALSE(f.Editor.window()->showAction(ShowOther)->isChecked());
		EXPECT_EQ(f.Editor.window()->showButton()->text(), QString("Show: 3 of %1").arg((int)ShowCategoryCount));
		EXPECT_FALSE(refused(client, "view.display", json("{\"shown\": [\"exported\", \"furniture\"]}")).empty()) << "a word that is no category";
		EXPECT_FALSE(refused(client, "view.display", json("{\"show\": \"exported\", \"shown\": [\"lights\"]}")).empty()) << "a preset and a list";
		EXPECT_EQ(ok(client, "view.display").get("show").getString(), "custom") << "a refused call changes nothing";
		EXPECT_EQ(ok(client, "view.display", json("{\"shown\": []}")).get("view_nodes_in_show").getInt(-1), 0) << "an empty view";
		EXPECT_EQ(ok(client, "view.display", json("{\"show\": \"exported\"}")).get("show").getString(), "exported");
		EXPECT_EQ(ok(client, "app.state").get("dirty").toString(), dirtyBefore) << "the switch is no edit";
		// the level of detail: finest by default, the answer says the levels of the scene shown (one: no multi-LOD shape), none of a
		// selection, and the coarse ones; a level the scene has not, and a word that is none, are refused and change nothing
		{
			const CJsonValue lod = ok(client, "view.display");
			EXPECT_EQ(lod.get("lod").getString(), "finest") << lod.toString();
			EXPECT_EQ(lod.get("lod_levels").getInt(-1), 1);
			EXPECT_TRUE(lod.get("lod_of_selection").isNull());
			EXPECT_EQ(lod.get("lod_coarse_levels").size(), 0u);
			EXPECT_EQ(ok(client, "view.state").get("lod").getString(), "finest");
			EXPECT_EQ(ok(client, "view.display", json("{\"lod\": \"distance\"}")).get("lod").getString(), "distance");
			EXPECT_EQ(ok(client, "view.state").get("lod").getString(), "distance");
			EXPECT_TRUE(f.Editor.window()->lodAction(LodByDistance)->isChecked()) << "the menu follows";
			EXPECT_EQ(f.Editor.window()->lodButton()->text(), QString("LOD: By Distance"));
			const std::string tooDeep = refused(client, "view.display", json("{\"lod\": \"2\"}"));
			EXPECT_TRUE(tooDeep.find("lod: the scene shown has no level 2 (its deepest shape has 1 levels)") != std::string::npos) << tooDeep;
			const std::string word = refused(client, "view.display", json("{\"lod\": \"coarse\"}"));
			EXPECT_TRUE(word.find("lod: 'coarse' is not finest, distance or a level number from 2") != std::string::npos) << word;
			EXPECT_EQ(ok(client, "view.state").get("lod").getString(), "distance") << "a refused call changes nothing";
			EXPECT_EQ(ok(client, "view.display", json("{\"lod\": \"finest\"}")).get("lod").getString(), "finest");
		}
		// the left button as in the window: a drag from empty space pans, a drag from the node selects it without panning
		const std::string atStart = ok(client, "view.camera").get("position").toString();
		ok(client, "scene.select", json("{\"nodes\": []}"));
		const CJsonValue panned = ok(client, "view.pan", json("{\"left\": true, \"x\": 2, \"y\": 2, \"dx\": 60, \"dy\": 10}"));
		EXPECT_NE(panned.get("position").toString(), atStart) << panned.toString();
		EXPECT_EQ(ok(client, "app.state").get("selected_nodes").size(), 0u);
		ok(client, "view.history", json("{\"step\": \"previous\"}"));
		const CJsonValue fromNode = ok(client, "view.pan", CJsonValue::object().set("left", true).set("x", (sint32)pickedX).set("y", (sint32)pickedY).set("dx", (sint32)60));
		EXPECT_EQ(fromNode.get("position").toString(), atStart) << "a drag that starts on a node does not pan";
		EXPECT_EQ(ok(client, "app.state").get("selected_nodes").size(), 1u) << "it selects the node";
		EXPECT_FALSE(refused(client, "view.pan", json("{\"left\": true, \"fast\": true, \"dx\": 10}")).empty());
		EXPECT_FALSE(refused(client, "view.pan", json("{\"left\": true, \"x\": 5, \"dx\": 10}")).empty()) << "x without y";
		EXPECT_FALSE(refused(client, "view.pan", json("{\"x\": 5, \"y\": 5, \"dx\": 10}")).empty()) << "a point without left";
		// the selected node framed (F), then the model (Frame All)
		EXPECT_FALSE(ok(client, "view.frame", json("{\"selection\": true}")).get("target").isNull());
		ok(client, "scene.select", json("{\"nodes\": []}"));
		EXPECT_TRUE(refused(client, "view.frame", json("{\"selection\": true}")).find("No node is selected") != std::string::npos);
		ok(client, "view.frame");
		EXPECT_EQ(ok(client, "app.state").get("dirty").toString(), dirtyBefore) << "no display switch is an edit";

		// a .max file of Scene version 0x2004 in place of the glTF, whose undone assignment is dropped (discard): its tree,
		// and assignments refused with the reason
		EXPECT_TRUE(refused(client, "doc.open", json("{\"path\": \"max/street.max\"}")).find("quads.gltf has unsaved edits") != std::string::npos);
		ok(client, "doc.open", json("{\"path\": \"max/street.max\", \"discard\": true}"), 70000);
		EXPECT_EQ(ok(client, "app.state").get("active").getString(), "max/street.max");
		// a .max file with clusters and portals, which the export writes no shape of: Exported leaves them out,
		// Everything shows them, and scene.nodes says what each shape is
		{
			const CJsonValue exported = ok(client, "view.display");
			EXPECT_EQ(exported.get("show").getString(), "exported") << exported.toString();
			// (the street has portals and clusters: each has its own category, and its own word)
			const sint64 portals = exported.get("show_categories").at((uint)ShowPortals).get("nodes").getInt(0);
			const sint64 clusters = exported.get("show_categories").at((uint)ShowClusters).get("nodes").getInt(0);
			EXPECT_GT(portals, 0) << exported.toString();
			EXPECT_GT(clusters, 0) << exported.toString();
			EXPECT_EQ(exported.get("show_categories").at((uint)ShowPortals).get("name").getString(), "portals");
			EXPECT_EQ(exported.get("show_categories").at((uint)ShowClusters).get("name").getString(), "clusters");
			const sint64 all = exported.get("view_nodes").getInt(0);
			EXPECT_GT(all, exported.get("view_nodes_in_show").getInt(0)) << exported.toString();
			EXPECT_EQ(exported.get("view_nodes_in_show").getInt(-1), exported.get("view_nodes_drawn").getInt(-2));
			const CJsonValue everything = ok(client, "view.display", json("{\"show\": \"everything\"}"));
			EXPECT_EQ(everything.get("view_nodes_in_show").getInt(-1), all) << everything.toString();
			sint64 portalShapes = 0, clusterShapes = 0;
			const CJsonValue nodes = ok(client, "scene.nodes");
			for (uint i = 0; i < nodes.get("nodes").size(); ++i)
			{
				const CJsonValue &roles = nodes.get("nodes").at(i).get("shape_roles");
				for (uint r = 0; r < roles.size(); ++r)
				{
					portalShapes += roles.at(r).getString() == "portal" ? 1 : 0;
					clusterShapes += roles.at(r).getString() == "cluster" ? 1 : 0;
					EXPECT_NE(roles.at(r).getString(), "accelerator") << "the one role of both is gone";
				}
			}
			EXPECT_EQ(portals, portalShapes) << "the nodes of the Portals category are those whose shape is a portal";
			EXPECT_EQ(clusters, clusterShapes);
			// the portals alone: the clusters stay out of the view
			const CJsonValue portalsOnly = ok(client, "view.display", json("{\"shown\": [\"exported\", \"portals\"]}"));
			EXPECT_EQ(portalsOnly.get("view_nodes_in_show").getInt(-1), exported.get("view_nodes_in_show").getInt(0) + portals) << portalsOnly.toString();
			ok(client, "view.display", json("{\"show\": \"exported\"}"));
		}
		const CJsonValue streetScene = ok(client, "scene.nodes", json("{\"kind\": \"mesh\"}"));
		ASSERT_GT(streetScene.get("nodes").size(), 0u) << streetScene.toString();
		const sint64 mesh = streetScene.get("nodes").at(0).get("id").getInt(0);
		const CJsonValue streetList = ok(client, "material.list");
		ASSERT_GT(streetList.get("materials").size(), 0u);
		bool held = false;
		for (uint i = 0; i < streetList.get("materials").size(); ++i)
			held = held || streetList.get("materials").at(i).get("use_text").getString().find("sample slots") != std::string::npos;
		EXPECT_TRUE(held) << streetList.toString().substr(0, 600);
		const std::string refusal = refused(client, "material.assign",
		    CJsonValue::object().set("nodes", idList(mesh)).set("material", streetList.get("materials").at(0).get("id").getInt(0)));
		EXPECT_TRUE(refusal.find("0x2004") != std::string::npos) << refusal;
	});
}

// The helper the view draws on a light is picked through the endpoint as a click picks it: view.pick_node and view.pick
// answer the node of the light, select selects it, and a light the view no longer shows is not picked, also before the
// next frame
TEST(MtledCtrl, AHelperIsPickedAsAClickPicksIt)
{
	CCtrlFixture f;
	f.Editor.Project.writeLitGltfModel("models/lamps.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.Editor.viewReady())
		GTEST_SKIP() << f.Editor.window()->viewport()->problem().toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/lamps.gltf\"}"), 70000);
		ok(client, "view.frame");
		const CJsonValue display = ok(client, "view.display", json("{\"shown\": [\"exported\", \"lights\"]}"));
		const CJsonValue lights = display.get("show_categories").at((uint)ShowLights);
		EXPECT_EQ(lights.get("nodes").getInt(0), 2) << display.toString();
		EXPECT_EQ(lights.get("hidden_in_file").getInt(-1), 0) << "a model file hides none of its nodes: " << display.toString();
		// a frame, then the place of the icon of the first lamp in it
		ASSERT_FALSE(screenshot(client).isNull());
		EXPECT_EQ(ok(client, "view.display").get("helpers").get("drawn_in_last_frame").getInt(0), 2);
		const CViewportCore &core = f.Editor.window()->viewport()->core();
		ASSERT_EQ(core.helpers().helpers().size(), 2u);
		const SViewHelper lamp = core.helpers().helpers()[0];
		float px = 0.f, py = 0.f, depth = 0.f;
		ASSERT_TRUE(core.helpers().project(lamp.Position, px, py, depth));
		const CJsonValue point = CJsonValue::object().set("x", (sint32)px).set("y", (sint32)py);
		const CJsonValue at = ok(client, "view.pick_node", point);
		ASSERT_FALSE(at.get("node").isNull()) << "the helper of a light answers no node: " << at.toString();
		const sint64 node = at.get("node").getInt(0);
		EXPECT_EQ((sint64)lamp.ViewNode, at.get("view_node").getInt(0)) << at.toString();
		EXPECT_EQ((sint64)HelperViewNodeBase + node, at.get("view_node").getInt(0));
		EXPECT_TRUE(at.get("helper").getBool(false)) << at.toString();
		EXPECT_TRUE(at.get("name").getString() == "RedLamp" || at.get("name").getString() == "BlueLamp") << at.toString();
		EXPECT_TRUE(at.get("material_index").isNull()) << "a helper has no face: " << at.toString();
		EXPECT_EQ(ok(client, "view.display").get("helpers").get("drawn_in_last_frame").getInt(0), 2) << "a pick loses what the last frame drew";
		const CJsonValue plain = ok(client, "view.pick", point);
		EXPECT_EQ(plain.get("node").getInt(0), node) << plain.toString();
		EXPECT_EQ(plain.get("material").getInt(-1), 0) << plain.toString();
		// select: as a click on the icon
		ok(client, "scene.select", json("{\"nodes\": []}"));
		EXPECT_EQ(ok(client, "app.state").get("selected_nodes").size(), 0u);
		EXPECT_EQ(ok(client, "view.pick_node", CJsonValue::object().set("x", (sint32)px).set("y", (sint32)py).set("select", true)).get("node").getInt(0), node);
		const CJsonValue selected = ok(client, "app.state").get("selected_nodes");
		ASSERT_EQ(selected.size(), 1u) << selected.toString();
		EXPECT_EQ(selected.at(0).getInt(0), node);
		// the lights out of the view: the same point at once, before a frame is drawn
		ok(client, "view.display", json("{\"shown\": [\"exported\"]}"));
		const CJsonValue gone = ok(client, "view.pick_node", point);
		EXPECT_FALSE(gone.get("helper").getBool(false)) << "a light the view no longer shows is picked: " << gone.toString();
		EXPECT_TRUE(gone.get("node").isNull() || gone.get("node").getInt(0) != node) << gone.toString();
	});
}

#ifdef NL_MTLED_WITH_MAX
// The endpoint has for a node the nodes of the view the window has for it. A PACS primitive the export does not write
// is drawn by no helper and has no eye: view.visibility hides nothing for it and never answers it as hidden,
// view.highlight_nodes flashes nothing for it, and scene.nodes says why it is not drawn. A primitive the view draws is
// hidden and shown as its eye hides and shows it. The file is a copy of one with three primitives in which the collision
// mask of the second is no stored value (written with the library), which the PACS primitive export stops on.
TEST(MtledCtrl, APacsPrimitiveThatIsNotDrawnHasNoHelperThroughTheEndpoint)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	const char *threePrimitives = "stuff/tryker/decors/vegetations/tr_s2_mangrove_b.max";
	QString error;
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(threePrimitives, error)) << error.toStdString();
	std::string unreadName;
	{
		PIPELINE::MAX::CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(f.Editor.Project.file(threePrimitives).toStdString(), err)) << err;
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
		unreadName = ucstring(nodes[1]->userName()).toUtf8();
		PIPELINE::MAX::CMaxDocument::SSaveOptions options;
		options.KeepBackup = false;
		ASSERT_TRUE(file.save(err, options)) << err;
	}
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.Editor.viewReady())
		GTEST_SKIP() << f.Editor.window()->viewport()->problem().toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", std::string(threePrimitives)).set("timeout_ms", 150000), 160000);
		const CJsonValue scene = ok(client, "scene.nodes");
		sint64 unread = 0;
		std::vector<sint64> drawn;
		for (uint i = 0; i < scene.get("nodes").size(); ++i)
		{
			const CJsonValue &n = scene.get("nodes").at(i);
			bool pacs = false;
			for (uint e = 0; e < n.get("export").size(); ++e)
				pacs = pacs || n.get("export").at(e).getString() == "pacs";
			if (!pacs)
				continue;
			if (n.get("name").getString() == unreadName)
			{
				unread = n.get("id").getInt(0);
				EXPECT_NE(n.get("not_drawn").getString().find("cannot read the parameters of this primitive"), std::string::npos) << n.toString();
				EXPECT_NE(n.get("export_text").getString().find("a PACS primitive whose parameters the export cannot read"), std::string::npos) << n.toString();
			}
			else
			{
				drawn.push_back(n.get("id").getInt(0));
				EXPECT_TRUE(n.get("not_drawn").isNull()) << n.toString();
				EXPECT_NE(n.get("export_text").getString().find("which the export does not write while it stops on '" + unreadName + "'"), std::string::npos)
				    << n.toString();
			}
		}
		ASSERT_NE(unread, 0) << scene.toString();
		ASSERT_EQ(drawn.size(), 2u) << scene.toString();
		// the view filter counts the two primitives the view draws; the file hides both, so they start hidden
		const CJsonValue display = ok(client, "view.display", json("{\"shown\": [\"exported\", \"pacs\"]}"));
		EXPECT_EQ(display.get("show_categories").at((uint)ShowPacs).get("nodes").getInt(0), 2) << display.toString();
		EXPECT_EQ(display.get("show_categories").at((uint)ShowPacs).get("hidden_in_file").getInt(0), 2) << display.toString();
		ASSERT_FALSE(screenshot(client).isNull());
		EXPECT_EQ(ok(client, "view.display").get("helpers").get("drawn_in_last_frame").getInt(0), 0);
		// the primitive that is not drawn: nothing to hide, so it is never a hidden node
		// (the nodes the file hides whose helpers start hidden are hidden nodes from the load on: the answer has them, the two
		// primitives the view draws among them, and not the primitive that is not drawn)
		const CJsonValue none = ok(client, "view.visibility", CJsonValue::object().set("nodes", idList(unread)).set("visible", false));
		const uint hiddenAtStart = none.get("hidden").size();
		bool drawnHidden = false;
		for (uint i = 0; i < hiddenAtStart; ++i)
		{
			EXPECT_NE(none.get("hidden").at(i).getInt(0), unread) << "a node the window has no eye for is answered as hidden: " << none.toString();
			drawnHidden = drawnHidden || none.get("hidden").at(i).getInt(0) == drawn[0];
		}
		EXPECT_TRUE(drawnHidden) << "a primitive the file hides starts hidden: " << none.toString();
		EXPECT_TRUE(f.Editor.controller()->isNodeShown((quint32)unread));
		EXPECT_TRUE(f.Editor.controller()->activeScene()->viewNodes((quint32)unread, false).isEmpty());
		// a primitive the view draws is shown and hidden as its eye does it
		const QVector<quint32> helper = f.Editor.controller()->activeScene()->viewNodes((quint32)drawn[0], false);
		ASSERT_EQ(helper.size(), 1);
		EXPECT_EQ(helper[0], HelperViewNodeBase + (quint32)drawn[0]);
		EXPECT_FALSE(f.Editor.controller()->isNodeShown((quint32)drawn[0])) << "the eye of the Scene panel";
		const CJsonValue shown = ok(client, "view.visibility", CJsonValue::object().set("nodes", idList(drawn[0])).set("visible", true));
		ASSERT_EQ(shown.get("hidden").size() + 1, hiddenAtStart) << shown.toString();
		for (uint i = 0; i < shown.get("hidden").size(); ++i)
			EXPECT_NE(shown.get("hidden").at(i).getInt(0), drawn[0]) << shown.toString();
		EXPECT_TRUE(f.Editor.controller()->isNodeShown((quint32)drawn[0]));
		ASSERT_FALSE(screenshot(client).isNull());
		EXPECT_EQ(ok(client, "view.display").get("helpers").get("drawn_in_last_frame").getInt(0), 1);
		EXPECT_EQ(ok(client, "view.visibility", CJsonValue::object().set("nodes", idList(drawn[0])).set("visible", false)).get("hidden").size(), hiddenAtStart);
		EXPECT_FALSE(f.Editor.controller()->isNodeShown((quint32)drawn[0]));
	});
}

// The particle systems through the endpoint: scene.nodes says of a particle system the file it names, the file of the particle folders the
// view draws and what the view does not show of it as the game does (the sound of a candle's flame); view.display counts the systems
// the view has and draws, which the category and the eye of the node follow
TEST(MtledCtrl, TheParticleSystemsThroughTheEndpoint)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	const char *table = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	QString error;
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(table, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.Editor.viewReady())
		GTEST_SKIP() << f.Editor.window()->viewport()->problem().toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", std::string(table)).set("timeout_ms", 150000), 160000);
		const CJsonValue scene = ok(client, "scene.nodes", json("{\"kind\": \"particles\"}"));
		ASSERT_EQ(scene.get("nodes").size(), 1u) << scene.toString();
		const CJsonValue &n = scene.get("nodes").at(0);
		const sint64 id = n.get("id").getInt(0);
		const CJsonValue &particles = n.get("particles");
		EXPECT_NE(NLMISC::toLowerAscii(particles.get("names").getString()).find("fy_candle_flame.ps"), std::string::npos) << n.toString();
		EXPECT_NE(NLMISC::toLowerAscii(particles.get("file").getString()).find("fy_candle_flame.ps"), std::string::npos) << n.toString();
		EXPECT_EQ(particles.get("other_files").size(), 0u);
		EXPECT_TRUE(particles.get("problem").isNull()) << n.toString();
		EXPECT_TRUE(particles.get("in_view").getBool()) << n.toString();
		bool sound = false;
		for (uint k = 0; k < particles.get("notes").size(); ++k)
			sound = sound || particles.get("notes").at(k).getString().find("the view plays none of its sound") != std::string::npos;
		EXPECT_TRUE(sound) << n.toString();
		EXPECT_NE(n.get("export_text").getString().find("which an instance group places as an instance of the shape"), std::string::npos) << n.toString();

		const CJsonValue display = ok(client, "view.display");
		EXPECT_EQ(display.get("particle_systems").get("count").getInt(0), 1) << display.toString();
		EXPECT_EQ(display.get("particle_systems").get("drawn").getInt(0), 1) << display.toString();
		ASSERT_EQ(display.get("particle_systems").get("nodes").size(), 1u);
		EXPECT_EQ(display.get("particle_systems").get("nodes").at(0).getInt(0), id);
		EXPECT_EQ(display.get("show_categories").at((uint)ShowParticles).get("nodes").getInt(0), 1) << display.toString();
		EXPECT_EQ(display.get("show_categories").at((uint)ShowParticles).get("unresolved").getInt(0), 0) << display.toString();
		EXPECT_TRUE(display.get("show_categories").at((uint)ShowParticles).get("shown").getBool()) << "shown by default";
		// the category off, then back with the preset of what the game draws; the eye of its node hides it
		EXPECT_EQ(ok(client, "view.display", json("{\"shown\": [\"exported\", \"zones\"]}")).get("particle_systems").get("drawn").getInt(0), 0);
		EXPECT_EQ(ok(client, "view.display", json("{\"show\": \"exported\"}")).get("particle_systems").get("drawn").getInt(0), 1);
		ok(client, "view.visibility", CJsonValue::object().set("nodes", idList(id)).set("visible", false));
		EXPECT_EQ(ok(client, "view.display").get("particle_systems").get("drawn").getInt(0), 0);
		ok(client, "view.visibility", CJsonValue::object().set("nodes", idList(id)).set("visible", true));
		EXPECT_EQ(ok(client, "view.display").get("particle_systems").get("drawn").getInt(0), 1);
	});
}

// The event of the files the view reads that changed on disk tells a file the view shows as it is now from one that changed and does
// not load (the particle system of a candle written broken, then whole), and particles.problem says what the node says
TEST(MtledCtrl, TheFilesChangedTellTheFilesThatDoNotLoad)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	const char *table = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	QString error;
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(table, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.Editor.viewReady())
		GTEST_SKIP() << f.Editor.window()->viewport()->problem().toStdString();
	const QString ps = f.Editor.Project.file("sfx/buildings/fy_candle_flame.ps");
	QFile in(ps);
	ASSERT_TRUE(in.open(QIODevice::ReadOnly));
	const QByteArray good = in.readAll();
	in.close();
	const auto write = [&ps](const QByteArray &bytes) {
		QSaveFile out(ps);
		return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
	};
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", std::string(table)).set("timeout_ms", 150000), 160000);
		const auto changedEvent = [&](uint64 from) {
			const CJsonValue list = events(client, std::vector<std::string> { "files_changed" }, from, 10000);
			for (uint i = 0; i < list.size(); ++i)
				if (list.at(i).get("kind").getString() == "files_changed")
					return list.at(i).get("data");
			return CJsonValue::null();
		};
		uint64 from = nextEvent(client);
		ASSERT_TRUE(write(good.left(good.size() / 3)));
		CJsonValue data = changedEvent(from);
		ASSERT_FALSE(data.isNull()) << "no files_changed";
		EXPECT_NE(data.get("changed").toString().find("fy_candle_flame.ps"), std::string::npos) << data.toString();
		ASSERT_EQ(data.get("not_loaded").size(), 1u) << data.toString();
		EXPECT_NE(data.get("not_loaded").at(0).get("file").getString().find("fy_candle_flame.ps"), std::string::npos) << data.toString();
		EXPECT_EQ(data.get("not_loaded").at(0).get("why").getString().find("does not load"), 0u) << data.toString();
		const CJsonValue scene = ok(client, "scene.nodes", json("{\"kind\": \"particles\"}"));
		ASSERT_EQ(scene.get("nodes").size(), 1u) << scene.toString();
		EXPECT_NE(scene.get("nodes").at(0).get("particles").get("problem").getString().find("the view keeps the particle system it read last"), std::string::npos)
		    << scene.toString();

		from = nextEvent(client);
		ASSERT_TRUE(write(good));
		data = changedEvent(from);
		ASSERT_FALSE(data.isNull()) << "no files_changed";
		EXPECT_NE(data.get("changed").toString().find("fy_candle_flame.ps"), std::string::npos) << data.toString();
		EXPECT_EQ(data.get("not_loaded").size(), 0u) << data.toString();
		EXPECT_TRUE(ok(client, "scene.nodes", json("{\"kind\": \"particles\"}")).get("nodes").at(0).get("particles").get("problem").isNull());
	});
}

// What the window says of a particle system file that changed on disk follows what the view draws, in every way the file can change:
// files_changed (changed, vanished, not_loaded), the error lines and the passing message of the status bar, the node (particles of
// scene.nodes and its Export line) and the Messages tab say the same, and neither the log nor the Messages tab says the file is read as
// a picture (a .ps file is no texture, whether the view draws its system or not). The candle of the table in the particle folder
// sfx/buildings, and for two of the cases a file of its name in a second particle folder: not there at the opening, then written whole
// or broken; there, then written as another system or broken; gone, with no other file of its name, with another that loads, with
// another that does not (and in these two, back while the view reads the other)
TEST(MtledCtrl, WhatTheFilesChangedSayFollowsWhatTheViewDraws)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	struct SCase
	{
		const char *Name;
		/// the candle's file in sfx/buildings and in sfx/later at the opening: "whole", "broken" or nullptr (none)
		const char *First;
		const char *Second;
		/// what happens to the file in sfx/buildings once the scene is open: "whole", "broken", "other" (another system), "remove"
		const char *Change;
		bool Changed;
		bool Vanished;
		/// the file of not_loaded (a folder of the graphics folder), nullptr for none
		const char *NotLoaded;
		/// the folder of the file the node names then
		const char *NodeFile;
		bool InView;
		/// words of particles.problem of the node, nullptr where it has none
		const char *Problem;
		/// words of the error line of the status bar that the change adds (each of them), nullptr for none
		const char *Error;
		const char *ErrorToo;
	};
	const SCase cases[] = {
		{ "appears and loads", nullptr, nullptr, "whole", true, false, nullptr, "sfx/buildings", true, nullptr, nullptr, nullptr },
		{ "appears and does not load", nullptr, nullptr, "broken", true, false, "sfx/buildings", "sfx/buildings", false, "which does not load (", "does not load (",
		    "the view draws none until the file loads" },
		{ "changes and loads", "whole", nullptr, "other", true, false, nullptr, "sfx/buildings", true, nullptr, nullptr, nullptr },
		{ "changes and does not load", "whole", nullptr, "broken", true, false, "sfx/buildings", "sfx/buildings", true, "the view keeps the particle system it read last",
		    "does not load (", "the view keeps the particle system it read last until the file loads" },
		{ "goes", "whole", nullptr, "remove", false, true, nullptr, "sfx/buildings", true, "which is no longer on disk", "is no longer on disk",
		    "the view keeps the particle system it read last until the file is back" },
		{ "goes, another file of its name loads", "whole", "whole", "remove", false, true, nullptr, "sfx/later", true, nullptr, "is no longer on disk",
		    "the file of its name in another particle folder" },
		{ "goes, another file of its name does not load", "whole", "broken", "remove", false, true, "sfx/later", "sfx/later", false, "which does not load (",
		    "the file of its name in another particle folder, does not load (", "so the view draws none" },
	};
	QByteArray other;
	{
		QFile in(corpusGraphics() + "/sfx/buildings/brazierc.ps");
		ASSERT_TRUE(in.open(QIODevice::ReadOnly));
		other = in.readAll();
	}
	const char *table = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(c.Name);
		CCtrlFixture f;
		QString error;
		ASSERT_TRUE(f.Editor.Project.copyCorpusFile(table, error)) << error.toStdString();
		const QString ps = f.Editor.Project.file("sfx/buildings/fy_candle_flame.ps");
		const QString later = f.Editor.Project.file("sfx/later/fy_candle_flame.ps");
		QFile in(ps);
		ASSERT_TRUE(in.open(QIODevice::ReadOnly));
		const QByteArray good = in.readAll();
		in.close();
		const auto bytesOf = [&](const char *kind) { return std::string(kind) == "whole" ? good : (std::string(kind) == "other" ? other : good.left(good.size() / 3)); };
		const auto write = [](const QString &file, const QByteArray &bytes) {
			QDir().mkpath(QFileInfo(file).absolutePath());
			QSaveFile out(file);
			return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
		};
		if (c.First)
			ASSERT_TRUE(write(ps, bytesOf(c.First)));
		else
			ASSERT_TRUE(QFile::remove(ps));
		if (c.Second)
		{
			ASSERT_TRUE(write(later, bytesOf(c.Second)));
			f.Editor.Project.writeWorkspaceProject(CIntegrationProject::ParticleWorkspaceProject,
			    "PsSourceDirectories = [ ]\nPsSourceDirectories += [ \"sfx/buildings\" ]\nPsSourceDirectories += [ \"sfx/later\" ]\n");
		}
		ASSERT_TRUE(f.start(error)) << error.toStdString();
		if (!f.Editor.viewReady())
			GTEST_SKIP() << f.Editor.window()->viewport()->problem().toStdString();
		f.run([&](CCtrlTestClient &client) {
			// (the steps run on a thread of their own)
			SCOPED_TRACE(c.Name);
			ok(client, "doc.open", CJsonValue::object().set("path", std::string(table)).set("timeout_ms", 150000), 160000);
			const auto errorLines = [&]() {
				const CJsonValue state = ok(client, "app.state");
				std::vector<std::string> lines;
				if (!state.get("error").isNull())
					lines.push_back(state.get("error").getString());
				for (uint k = 0; k < state.get("earlier_errors").size(); ++k)
					lines.push_back(state.get("earlier_errors").at(k).getString());
				return lines;
			};
			const std::vector<std::string> before = errorLines();
			uint64 from = nextEvent(client);
			const uint64 logFrom = (uint64)ok(client, "ctrl.log", json("{\"last\": 1}")).get("next_idx").getInt(1);
			if (std::string(c.Change) == "remove")
				ASSERT_TRUE(QFile::remove(ps));
			else
				ASSERT_TRUE(write(ps, bytesOf(c.Change)));
			CJsonValue data;
			{
				const CJsonValue list = events(client, std::vector<std::string> { "files_changed" }, from, 10000);
				for (uint i = 0; i < list.size() && data.isNull(); ++i)
					if (list.at(i).get("kind").getString() == "files_changed")
						data = list.at(i).get("data");
			}
			ASSERT_FALSE(data.isNull()) << "no files_changed";
			const std::string text = NLMISC::toLowerAscii(data.toString());
			EXPECT_EQ(c.Changed, NLMISC::toLowerAscii(data.get("changed").toString()).find("sfx/buildings/fy_candle_flame.ps") != std::string::npos) << text;
			EXPECT_EQ(c.Vanished, NLMISC::toLowerAscii(data.get("vanished").toString()).find("sfx/buildings/fy_candle_flame.ps") != std::string::npos) << text;
			if (c.NotLoaded)
			{
				EXPECT_EQ(data.get("not_loaded").size(), 1u) << text;
				if (data.get("not_loaded").size() == 1u)
				{
					EXPECT_EQ(NLMISC::toLowerAscii(data.get("not_loaded").at(0).get("file").getString()), std::string(c.NotLoaded) + "/fy_candle_flame.ps") << text;
					EXPECT_EQ(data.get("not_loaded").at(0).get("why").getString().find("does not load ("), 0u) << text;
				}
			}
			else
			{
				EXPECT_EQ(data.get("not_loaded").size(), 0u) << text;
			}

			// the node: the file it names, whether the view draws it, why not, its Export line saying the same
			const CJsonValue scene = ok(client, "scene.nodes", json("{\"kind\": \"particles\"}"));
			ASSERT_EQ(scene.get("nodes").size(), 1u) << scene.toString();
			const CJsonValue &node = scene.get("nodes").at(0);
			const CJsonValue &particles = node.get("particles");
			EXPECT_NE(NLMISC::toLowerAscii(QDir::fromNativeSeparators(QString::fromStdString(particles.get("file").getString())).toStdString())
			              .find(std::string(c.NodeFile) + "/fy_candle_flame.ps"),
			    std::string::npos)
			    << node.toString();
			EXPECT_EQ(c.InView, particles.get("in_view").getBool()) << node.toString();
			if (c.Problem)
			{
				ASSERT_FALSE(particles.get("problem").isNull()) << node.toString();
				const std::string problem = particles.get("problem").getString();
				EXPECT_NE(problem.find(c.Problem), std::string::npos) << node.toString();
				EXPECT_NE(node.get("export_text").getString().find(problem), std::string::npos) << "the Export line says what particles.problem says: " << node.toString();
			}
			else
			{
				EXPECT_TRUE(particles.get("problem").isNull()) << node.toString();
			}

			// the Messages tab: a message of the node where it has a problem, none otherwise (the notes of what the view does not
			// show of a system it draws, its sound, are no message of the node)
			const CJsonValue tab = ok(client, "app.messages");
			std::string said;
			for (uint k = 0; k < tab.get("messages").size(); ++k)
			{
				const std::string line = tab.get("messages").at(k).get("text").getString();
				if (line.compare(0, 6, "Node '") == 0 && NLMISC::toLowerAscii(line).find("fy_candle_flame.ps") != std::string::npos)
					said += line + "\n";
			}
			if (c.Problem)
				EXPECT_NE(said.find(c.Problem), std::string::npos) << said;
			else
				EXPECT_TRUE(said.empty()) << said;

			// the status bar: the error line the change added, or the passing message of a file shown as it is now
			std::string added;
			for (const std::string &line : errorLines())
				if (std::find(before.begin(), before.end(), line) == before.end())
					added += line + "\n";
			if (c.Error)
			{
				EXPECT_NE(added.find(c.Error), std::string::npos) << added;
				EXPECT_NE(added.find(c.ErrorToo), std::string::npos) << added;
				EXPECT_EQ(added.find("the view shows it as it is now"), std::string::npos) << added;
			}
			else
			{
				EXPECT_TRUE(added.empty()) << added;
				EXPECT_NE(NLMISC::toLowerAscii(ok(client, "app.state").get("status").getString()).find("fy_candle_flame.ps changed on disk: the view shows it as it is now"),
				    std::string::npos)
				    << ok(client, "app.state").get("status").toString();
			}

			// a .ps file is no texture: no line of the log nor of the Messages tab says it is read as a picture, after the change nor
			// after what the watch takes once the view reads the files of its name (a while for that)
			const auto picturesSince = [&](uint64 index) {
				ok(client, "ctrl.log", CJsonValue::object().set("from_idx", index).set("contains", "is not a picture NeL reads").set("wait_ms", (sint32)2000), 15000);
				const auto readAsPicture = [](const std::string &text) {
					const std::string lower = NLMISC::toLowerAscii(text);
					return lower.find("fy_candle_flame.ps") != std::string::npos && (lower.find("image") != std::string::npos || lower.find("picture") != std::string::npos);
				};
				std::string pictures;
				const CJsonValue logged = ok(client, "ctrl.log", CJsonValue::object().set("from_idx", index).set("max", (sint32)5000)).get("lines");
				for (uint k = 0; k < logged.size(); ++k)
					if (readAsPicture(logged.at(k).get("text").getString()))
						pictures += logged.at(k).get("text").getString() + "\n";
				const CJsonValue messages = ok(client, "app.messages").get("messages");
				for (uint k = 0; k < messages.size(); ++k)
					if (readAsPicture(messages.at(k).get("text").getString()))
						pictures += messages.at(k).get("text").getString() + "\n";
				return pictures;
			};
			EXPECT_EQ(picturesSince(logFrom), std::string());
			// (a file gone while the view reads another file of its name, back: still a particle system to the model)
			if (std::string(c.Change) == "remove" && c.Second)
			{
				const uint64 backFrom = nextEvent(client);
				const uint64 backLog = (uint64)ok(client, "ctrl.log", json("{\"last\": 1}")).get("next_idx").getInt(1);
				ASSERT_TRUE(write(ps, good));
				EXPECT_TRUE(hasEvent(events(client, std::vector<std::string> { "files_changed" }, backFrom, 10000), "files_changed")) << "the file back is not taken";
				EXPECT_EQ(picturesSince(backLog), std::string()) << "back";
			}
		});
	}
}
#endif

TEST(MtledCtrl, WhatAnEndpointWithUntrustedContentRefuses)
{
	// what an endpoint without --ctrl-trusted refuses, and that it still looks and edits in memory
	std::set<std::string> privileged;
	{
		CCtrlFixture f(false);
		const QString crate = f.Editor.Project.writeObjModel("models/crate.obj");
		f.Editor.Project.writeObjModel("models/barrel.obj");
		// the user's recent files: one of the project, one elsewhere
		const QString elsewhere = QDir::toNativeSeparators(f.Editor.Project.scratch().filePath("elsewhere/far.obj"));
		f.Editor.settings().addRecentFile(elsewhere);
		f.Editor.settings().addRecentFile(QDir::toNativeSeparators(crate));
		const QStringList recentBefore = f.Editor.settings().recentFiles();
		QSettings *store = f.Editor.settings().store();
		store->beginGroup("rollouts");
		const QStringList rolloutKeys = store->allKeys();
		store->endGroup();
		QString error;
		ASSERT_TRUE(f.start(error)) << error.toStdString();
		f.run([&](CCtrlTestClient &client) {
			EXPECT_FALSE(client.hello().get("trusted").getBool());
			const CJsonValue methods = ok(client, "ctrl.methods");
			EXPECT_FALSE(methods.get("trusted").getBool());
			for (uint i = 0; i < methods.get("methods").size(); ++i)
			{
				const CJsonValue &m = methods.get("methods").at(i);
				if (m.get("privileged").getBool())
				{
					privileged.insert(m.get("name").getString());
					EXPECT_FALSE(m.get("available").getBool()) << m.get("name").getString();
				}
			}
			for (const char *name : { "doc.save", "doc.revert", "doc.resolve_disk_change", "app.quit_discarding", "ui.click", "ui.type", "ui.spinner_drag",
			         "ui.choose", "ui.key", "ui.action", "ui.menu", "ui.texture_dialog_do", "ui.color_dialog_do", "ctrl.run_command", "doc.save_as",
			         "doc.save_nel_data", "doc.export", "doc.export_cancel" })
				EXPECT_TRUE(privileged.count(name)) << name << " is not privileged";
			for (const std::string &name : privileged)
			{
				const std::string error = refused(client, name, CJsonValue::object());
				EXPECT_TRUE(error.find("runs only in a process started with --ctrl-trusted") != std::string::npos) << name << ": " << error;
			}
			// looking, and editing in memory, need no trusted content
			ok(client, "doc.open", json("{\"path\": \"models/barrel.obj\"}"), 70000);
			ok(client, "doc.open", json("{\"path\": \"models/crate.obj\"}"), 70000);
			// what lies outside the project is given only while the content is trusted: the executable, the log, the store of the
			// settings, the recent files and folders elsewhere
			const CJsonValue info = ok(client, "app.info");
			EXPECT_FALSE(info.has("executable")) << info.toString();
			EXPECT_FALSE(info.has("log")) << info.toString();
			const CJsonValue settings = ok(client, "app.settings");
			EXPECT_FALSE(settings.has("store")) << settings.toString();
			ASSERT_EQ(settings.get("recent_files").size(), 1u) << settings.toString();
			EXPECT_EQ(settings.get("recent_files").at(0).getString(), "models/crate.obj");
			ok(client, "material.select", json("{\"name\": \"Wood\"}"));
			ok(client, "material.set", json("{\"values\": {\"bTwoSided\": true}}"));
			// beyond the project, while the content is untrusted, nothing of the disk is given: one answer for a file that is not
			// there, one that is no model and a model in no project; no network or device path
			const QString outside = f.Editor.Project.scratch().filePath("outside");
			QDir().mkpath(outside);
			for (const char *name : { "notes.txt", "model.obj" })
			{
				QFile file(outside + "/" + name);
				ASSERT_TRUE(file.open(QIODevice::WriteOnly));
				file.write("o Barrel\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
			}
			const auto answerFor = [&](const QString &path) {
				std::string error = refused(client, "doc.open", CJsonValue::object().set("path", path.toUtf8().constData()));
				const std::string given = path.toUtf8().constData();
				const std::string::size_type at = error.find(given);
				if (at != std::string::npos)
					error.replace(at, given.size(), "<path>");
				return error;
			};
			const std::string missing = answerFor(outside + "/gone.gltf");
			EXPECT_TRUE(missing.find("no model file of a project") != std::string::npos) << missing;
			EXPECT_EQ(answerFor(outside + "/notes.txt"), missing);
			EXPECT_EQ(answerFor(outside + "/model.obj"), missing);
			EXPECT_TRUE(answerFor("\\\\server\\share\\model.gltf").find("network or device path") != std::string::npos);
			EXPECT_TRUE(answerFor("//server/share/model.gltf").find("network or device path") != std::string::npos);
			EXPECT_FALSE(screenshot(client).isNull());
			EXPECT_TRUE(ok(client, "ui.tree", json("{\"depth\": 1}")).has("tree"));
			EXPECT_FALSE(ok(client, "ui.rollout", json("{\"title\": \"NeL Textures\", \"open\": false}")).get("open").getBool());
			EXPECT_TRUE(ok(client, "ui.rollout", json("{\"title\": \"NeL Textures\", \"open\": true}")).get("open").getBool());
			ok(client, "doc.undo");
		});
		// the openings while the content is untrusted are not the user's recent files, and a rollout ui.rollout opened or closed is not
		// kept for the next start
		EXPECT_EQ(f.Editor.settings().recentFiles(), recentBefore);
		store->beginGroup("rollouts");
		EXPECT_EQ(store->allKeys(), rolloutKeys);
		store->endGroup();
	}
	ASSERT_FALSE(privileged.empty());
	// the same methods are not refused for the content when it is trusted (they may want other arguments)
	CCtrlFixture f(true);
	f.Editor.Project.writeObjModel("models/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		EXPECT_TRUE(ok(client, "ctrl.methods").get("trusted").getBool());
		for (const std::string &name : privileged)
		{
			if (name == "app.quit_discarding" || name == "ctrl.run_command")
				continue;
			const SCtrlAnswer answer = client.call(name, CJsonValue::object());
			EXPECT_TRUE(answer.Error.find("--ctrl-trusted") == std::string::npos) << name << ": " << answer.Error;
		}
		const SCtrlAnswer command = client.call("ctrl.run_command", json("{\"command\": \"help\"}"));
		EXPECT_TRUE(command.Error.find("--ctrl-trusted") == std::string::npos) << command.Error;
	});
}

TEST(MtledCtrl, LeaseAndArguments)
{
	CCtrlFixture f;
	f.Editor.Project.writeObjModel("models/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	const std::string name = f.name();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/crate.obj\"}"), 70000);
		EXPECT_TRUE(ok(client, "ctrl.lease", json("{\"action\": \"status\"}")).get("yours").getBool());
		CCtrlTestClient other;
		std::string connectError;
		ASSERT_TRUE(other.connect(name, connectError)) << connectError;
		// another connection reads, and does not drive
		EXPECT_FALSE(screenshot(other).isNull());
		EXPECT_GE(ok(other, "material.tree").get("materials").size(), 2u);
		const std::string held = refused(other, "material.select", json("{\"name\": \"Wood\"}"));
		EXPECT_TRUE(held.find("the lease is held by") != std::string::npos) << held;
		ok(client, "ctrl.lease", json("{\"action\": \"release\"}"));
		ok(other, "material.select", json("{\"name\": \"Wood\"}"));
		other.close();
		// the lease goes with the connection that held it, once the endpoint saw it close
		bool mine = false;
		for (int i = 0; i < 200 && !mine; ++i)
		{
			mine = client.call("ctrl.lease", json("{\"action\": \"take\"}")).Ok;
			if (!mine)
				QThread::msleep(10);
		}
		EXPECT_TRUE(mine);

		// arguments are checked against the schema before a method runs
		EXPECT_TRUE(refused(client, "doc.undo", json("{\"steps\": 0}")).find("1 to 1000") != std::string::npos);
		EXPECT_TRUE(refused(client, "doc.undo", json("{\"steps\": 1.5}")).find("whole number") != std::string::npos);
		EXPECT_TRUE(refused(client, "doc.undo", json("{\"steps\": \"2\"}")).find("whole number") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.zoom", json("{\"steps\": 1e300}")).find("-50 to 50") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.zoom").find("needs the argument 'steps'") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"background\": [1, 2]}")).find("3 to 3 items") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.lighting", json("{\"background\": [1, 2, 300]}")).find("0 to 255") != std::string::npos);
		EXPECT_TRUE(refused(client, "material.preset", json("{\"kind\": \"glow\", \"preset\": \"x\"}")).find("one of alpha, stage") != std::string::npos);
		EXPECT_TRUE(refused(client, "no.such").find("no method 'no.such'") != std::string::npos);
		EXPECT_TRUE(refused(client, "project.search", CJsonValue::object().set("pattern", std::string(300, 'a'))).find("at most 256 characters") != std::string::npos);
	});
}

TEST(MtledCtrl, GraphicsCheckout)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(NLMTLCORPUS::Building, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	const std::string building = NLMTLCORPUS::Building;
	f.run([&](CCtrlTestClient &client) {
		const CJsonValue opened = ok(client, "doc.open", CJsonValue::object().set("path", building).set("timeout_ms", 150000), 160000);
		EXPECT_EQ(opened.get("kind").getString(), "max");
		const CJsonValue tree = ok(client, "material.tree");
		uint64 multi = 0;
		uint64 sub = 0;
		for (uint i = 0; i < tree.get("materials").size(); ++i)
		{
			const CJsonValue &m = tree.get("materials").at(i);
			if (m.get("kind").getString() == "Multi/Sub-Object" && multi == 0)
			{
				multi = (uint64)m.get("id").getInt(0);
				for (uint k = 0; k < m.get("slots").size() && sub == 0; ++k)
					sub = (uint64)m.get("slots").at(k).get("material").getInt(0);
			}
		}
		ASSERT_NE(multi, 0u) << tree.toString().substr(0, 600);
		ASSERT_NE(sub, 0u);
		ok(client, "material.select", CJsonValue::object().set("material", sub));
		const CJsonValue get = ok(client, "material.get", CJsonValue::object().set("material", sub));
		EXPECT_EQ(get.get("kind").getString(), "nel");
		const CJsonValue slot = get.get("slots").at(0);
		EXPECT_FALSE(slot.get("file").get("authored").getString().empty()) << slot.toString();
		EXPECT_TRUE(refused(client, "material.get", CJsonValue::object().set("material", multi)).find("Multi/Sub-Object") != std::string::npos);
		const QImage frame = screenshot(client);
		EXPECT_GT(foregroundPixels(frame, QColor(frame.pixel(0, 0))), 200);
		const CJsonValue built = ok(client, "material.built", CJsonValue::object().set("material", sub));
		EXPECT_GT(built.get("stages").size(), 0u) << built.toString();
		EXPECT_TRUE(ok(client, "doc.capabilities").has("capabilities"));
	});
}

// A Standard material of a .max file, edited in place: it has no script version and none of the presets of a NeL
// Material, its Specular Level and Glossiness have the ranges the modelling program has for them, a value above 100 percent is
// taken, and a setting of a NeL Material is refused as that
TEST(MtledCtrl, AStandardMaterialEditedInPlace)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	const QString file = "stuff/fyros/decors/constructions/fy_cn_smokehouse.max";
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file.toStdString()).set("timeout_ms", 150000), 160000);
		// the materials of the top level that are no Multi/Sub-Object, and the sub-materials of those that are
		const CJsonValue list = ok(client, "material.tree");
		std::vector<sint64> ids;
		for (uint i = 0; i < list.get("materials").size(); ++i)
		{
			const CJsonValue &m = list.get("materials").at(i);
			if (m.get("kind").getString() != "Multi/Sub-Object")
				ids.push_back(m.get("id").getInt(0));
			for (uint k = 0; k < m.get("slots").size(); ++k)
				if (m.get("slots").at(k).get("material").getInt(0) != 0)
					ids.push_back(m.get("slots").at(k).get("material").getInt(0));
		}
		bool standard = false;
		for (size_t i = 0; i < ids.size() && !standard; ++i)
		{
			const sint64 id = ids[i];
			const CJsonValue got = ok(client, "material.get", CJsonValue::object().set("material", id).set("keys", json("[\"pSpecularLevel\", \"pGlossiness\"]")));
			if (!got.get("standard_in_place").getBool() || !got.get("read_only_reason").isNull() || !got.get("params").at(0).get("enabled").getBool())
				continue;
			standard = true;
			EXPECT_EQ(got.get("kind").getString(), "other") << got.toString();
			EXPECT_TRUE(got.get("script_version").isNull()) << got.toString();
			EXPECT_FALSE(got.get("stage_presets").getBool()) << got.toString();
			EXPECT_FALSE(got.get("alpha_presets").getBool()) << got.toString();
			ASSERT_EQ(got.get("params").size(), 2u) << got.toString();
			EXPECT_NEAR(got.get("params").at(0).get("range").get("max").getNumber(), 9.99, 0.0001) << got.toString();
			EXPECT_NEAR(got.get("params").at(1).get("range").get("max").getNumber(), 1.0, 0.0001) << got.toString();
			ok(client, "material.set", CJsonValue::object().set("material", id).set("values", json("{\"pSpecularLevel\": 1.93}")));
			const CJsonValue set = ok(client, "material.get", CJsonValue::object().set("material", id).set("keys", json("[\"pSpecularLevel\"]")));
			EXPECT_NEAR(set.get("params").at(0).get("value").getNumber(), 1.93, 0.0001) << set.toString();
			const std::string outside = refused(client, "material.set", CJsonValue::object().set("material", id).set("values", json("{\"pSpecularLevel\": 12.0}")));
			EXPECT_TRUE(outside.find("outside 0 to 9.99") != std::string::npos) << outside;
			ok(client, "doc.undo");
			const std::string notStandard = refused(client, "material.set", CJsonValue::object().set("material", id).set("values", json("{\"bAlphaTest\": true}")));
			EXPECT_TRUE(notStandard.find("a setting of a NeL Material") != std::string::npos) << notStandard;
			// its maps: the switch of the Opacity map is a value with a key of its own, listed with what the slot holds
			const CJsonValue all = ok(client, "material.get", CJsonValue::object().set("material", id));
			ASSERT_FALSE(all.get("opacity_map").isNull()) << all.toString().substr(0, 400);
			bool listed = false;
			for (uint p = 0; p < all.get("params").size(); ++p)
				listed = listed || all.get("params").at(p).get("name").getString() == "standard.opacityMapEnabled";
			EXPECT_TRUE(listed) << "material.get does not list the switch of the Opacity map";
			// the switches of its maps are listed as the Maps of its page show them, where the document holds two of them
			// in texture slots 1 and 2
			const char *const switches[3][3] = { { "bEnableSlot_1", "Diffuse map", "cbStdDiffuseMap" }, { "bEnableSlot_2", "Specular map", "cbStdSpecularMap" },
				{ "standard.opacityMapEnabled", "Opacity map", "cbStdOpacityMap" } };
			for (const auto &expected : switches)
			{
				bool found = false;
				for (uint p = 0; p < all.get("params").size(); ++p)
				{
					const CJsonValue &param = all.get("params").at(p);
					if (param.get("name").getString() != expected[0])
						continue;
					found = true;
					EXPECT_EQ(expected[1], param.get("label").getString()) << param.toString();
					EXPECT_EQ("Maps", param.get("rollout").getString()) << param.toString();
					EXPECT_EQ(expected[2], param.get("control").getString()) << param.toString();
				}
				EXPECT_TRUE(found) << expected[0];
			}
			// the panel shows the page of the material: the Maps are among its rollouts, and their controls have their ids
			ok(client, "material.select", CJsonValue::object().set("material", id));
			const CJsonValue panel = ok(client, "ui.panel_controls");
			bool mapsListed = false;
			for (uint r = 0; r < panel.get("rollouts").size(); ++r)
				mapsListed = mapsListed || (panel.get("rollouts").at(r).get("title").getString() == "Maps" && panel.get("rollouts").at(r).get("shown").getBool());
			EXPECT_TRUE(mapsListed) << panel.get("rollouts").toString();
			const char *const controls[2][2] = { { "bEnableSlot_1", "cbStdDiffuseMap" }, { "tTexture_1", "mbStdDiffuseMap" } };
			for (const auto &expected : controls)
			{
				bool found = false;
				for (uint c = 0; c < panel.get("controls").size(); ++c)
				{
					const CJsonValue &control = panel.get("controls").at(c);
					if (control.get("param").getString() != expected[0])
						continue;
					found = true;
					EXPECT_EQ(expected[1], control.get("control").getString()) << control.toString();
					EXPECT_EQ("Maps", control.get("rollout").getString()) << control.toString();
				}
				EXPECT_TRUE(found) << expected[0];
			}
			ok(client, "ui.grab", json("{\"control\": \"cbStdOpacityMap\"}"));
			if (!all.get("opacity_map").get("present").getBool())
			{
				const std::string noMap = refused(client, "material.set",
				    CJsonValue::object().set("material", id).set("values", json("{\"standard.opacityMapEnabled\": true}")));
				EXPECT_TRUE(noMap.find("holds no map") != std::string::npos) << noMap;
			}
		}
		EXPECT_TRUE(standard) << "the building has no Standard material that is edited in place: " << list.toString().substr(0, 600);
	});
}

/// The sample of a material shows a placed map as the objects of the file show it: the picture changes with the
/// tiling, and it is the same picture whether the placement is in the texture coordinates of the meshes or, with
/// Export texture matrix, the texture matrix of the material
TEST(MtledCtrl, TheSampleShowsThePlacementOfAMap)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	const QString file = "stuff/tryker/decors/constructions/tr_barge.max";
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file.toStdString()).set("timeout_ms", 150000), 160000);
		const CJsonValue list = ok(client, "material.tree");
		sint64 id = 0;
		for (uint i = 0; i < list.get("materials").size() && id == 0; ++i)
		{
			const CJsonValue &m = list.get("materials").at(i);
			for (uint k = 0; k < m.get("slots").size() && id == 0; ++k)
			{
				const sint64 sub = m.get("slots").at(k).get("material").getInt(0);
				if (sub == 0)
					continue;
				const CJsonValue got = ok(client, "material.get",
				    CJsonValue::object().set("material", sub).set("details", false).set("keys", json("[\"tTexture_1.vTiling\", \"bExportTextureMatrix\"]")));
				// (the material of the deck: its map is tiled three times along V and turned by a quarter)
				if (got.get("name").getString() == "Material #28" && got.get("params").at(0).get("enabled").getBool()
				    && got.get("params").at(1).get("enabled").getBool())
				{
					EXPECT_NEAR(got.get("params").at(0).get("value").getNumber(), 3.0, 1e-6);
					EXPECT_FALSE(got.get("params").at(1).get("value").getBool());
					id = sub;
				}
			}
		}
		ASSERT_NE(id, 0) << list.toString().substr(0, 600);
		const auto sample = [&client, id]() {
			const SCtrlAnswer answer = client.call("ui.sample", CJsonValue::object().set("material", id).set("size", 96));
			EXPECT_TRUE(answer.Ok) << answer.Error;
			return answer.Ok && !answer.Data.empty() ? decodeImage(answer.Data[0].second) : QImage();
		};
		const QImage asTheFileHasIt = sample();
		ASSERT_EQ(asTheFileHasIt.width(), 96);
		// the texture matrix exported: the placement moves from the meshes into the material, the look stays
		ok(client, "material.set", CJsonValue::object().set("material", id).set("values", json("{\"bExportTextureMatrix\": true}")));
		const QImage inTheMatrix = sample();
		EXPECT_LT(differingPixels(asTheFileHasIt, inTheMatrix, 24), 40);
		ok(client, "doc.undo");
		EXPECT_LT(differingPixels(asTheFileHasIt, sample(), 24), 10);
		// another tiling is another picture
		ok(client, "material.set", CJsonValue::object().set("material", id).set("values", json("{\"tTexture_1.vTiling\": 1.0}")));
		EXPECT_GT(differingPixels(asTheFileHasIt, sample(), 24), 300);
	});
}

/// A map whose placement sets something the export leaves out, here an Environ mapping on other axes: the parameters
/// of the placement say what the export makes of it (placement_note), the rows of the panel say the same in their
/// tooltip, and the crop says nothing
TEST(MtledCtrl, WhatTheExportLeavesOutOfAPlacementIsSaid)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	const QString file = "stuff/fyros/agents/actors/female/fy_hof_armor01.max";
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file.toStdString()).set("timeout_ms", 150000), 160000);
		// the view builds the materials its nodes show before the Messages tab is filled: their notes of the build are in it
		{
			const CJsonValue tab = ok(client, "app.messages", json("{\"max\": 5000}"));
			bool noted = false;
			for (uint i = 0; i < tab.get("messages").size(); ++i)
			{
				const CJsonValue &m = tab.get("messages").at(i);
				noted = noted
				    || (m.get("level").getString() == "note" && m.get("material").getInt(0) != 0
				        && m.get("text").getString().find("its placement stores UVW axes WU, Environ mapping (screen), which is not exported") != std::string::npos);
			}
			EXPECT_TRUE(noted) << tab.toString().substr(0, 3000);
		}
		const CJsonValue list = ok(client, "material.tree");
		std::vector<sint64> ids;
		for (uint i = 0; i < list.get("materials").size(); ++i)
		{
			const CJsonValue &m = list.get("materials").at(i);
			if (m.get("kind").getString() != "Multi/Sub-Object")
				ids.push_back(m.get("id").getInt(0));
			for (uint k = 0; k < m.get("slots").size(); ++k)
				if (m.get("slots").at(k).get("material").getInt(0) != 0)
					ids.push_back(m.get("slots").at(k).get("material").getInt(0));
		}
		uint said = 0, silent = 0;
		for (size_t i = 0; i < ids.size(); ++i)
		{
			const CJsonValue got = ok(client, "material.get",
			    CJsonValue::object().set("material", ids[i]).set("keys", json("[\"tTexture_1.wAngle\", \"tTexture_1.mapChannel\", \"tTexture_1.cropU\"]")));
			ASSERT_EQ(got.get("params").size(), 3u) << got.toString();
			EXPECT_TRUE(got.get("params").at(2).get("placement_note").isNull()) << got.toString();
			if (got.get("params").at(0).get("placement_note").isNull())
			{
				++silent;
				continue;
			}
			const std::string note = got.get("params").at(0).get("placement_note").getString();
			if (note.find("Environ mapping") == std::string::npos)
				continue;
			EXPECT_EQ(note, "The file sets UVW axes WU, Environ mapping (screen) for this map, which is not exported: the texture is exported on its map channel "
			                "with its offset, tiling and angles alone, as the 3ds Max plugin exports it.");
			EXPECT_EQ(note, got.get("params").at(1).get("placement_note").getString());
			if (said++ > 0)
				continue;
			// the same in the tooltip of the row of the panel
			ok(client, "material.select", CJsonValue::object().set("material", ids[i]));
			const CJsonValue panel = ok(client, "ui.panel_controls");
			bool row = false;
			for (uint c = 0; c < panel.get("controls").size(); ++c)
			{
				const CJsonValue &control = panel.get("controls").at(c);
				if (control.get("param").getString() != "tTexture_1.wAngle")
					continue;
				row = true;
				EXPECT_TRUE(control.get("tooltip").getString().find(note) != std::string::npos) << control.toString();
			}
			EXPECT_TRUE(row) << "the panel lists no control of the W angle of texture 1";
		}
		EXPECT_GT(said, 0u) << list.toString().substr(0, 600);
		EXPECT_GT(silent, 0u);
	});
}

TEST(MtledCtrl, PanoplyColors)
{
	const QString corpus = corpusGraphics();
	if (corpus.isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	const QString panoplySource = QFileInfo(corpus).absolutePath() + "/leveldesign/workspace/common/characters_maps_hr";
	if (!QFileInfo(panoplySource + "/directories.py").isFile())
		GTEST_SKIP() << "the test root has no panoply settings";
	CCtrlFixture f;
	QString error;
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(NLMTLCORPUS::Character, error)) << error.toStdString();
	// the panoply settings of the test root's workspace, and the masks of the character's textures
	const QString panoplyTarget = f.Editor.Project.root() + "/leveldesign/workspace/common/characters_maps_hr";
	QDir().mkpath(panoplyTarget);
	ASSERT_TRUE(QFile::copy(QFileInfo(corpus).absolutePath() + "/leveldesign/workspace/projects.py", f.Editor.Project.root() + "/leveldesign/workspace/projects.py"));
	for (const QString &file : QDir(panoplySource).entryList(QStringList() << "*.py" << "*.cfg", QDir::Files))
		QFile::copy(panoplySource + "/" + file, panoplyTarget + "/" + file);
	for (const QString &relative : f.Editor.Project.copiedFiles())
	{
		const QFileInfo info(relative);
		for (const char *mask : { "skin", "user" })
		{
			const QString maskRelative = info.path() + "/mask/" + info.completeBaseName() + "_" + mask + "." + info.suffix().toLower();
			if (!QFileInfo(corpus + "/" + maskRelative).isFile())
				continue;
			QDir().mkpath(QFileInfo(f.Editor.Project.file(maskRelative)).absolutePath());
			QFile::copy(corpus + "/" + maskRelative, f.Editor.Project.file(maskRelative));
		}
	}
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	const std::string character = NLMTLCORPUS::Character;
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", character).set("timeout_ms", 150000), 160000);
		// what the scene offers, in view.state
		CJsonValue panoply = ok(client, "view.state").get("panoply");
		ASSERT_TRUE(panoply.get("available").getBool()) << panoply.toString();
		EXPECT_FALSE(panoply.get("enabled").getBool());
		EXPECT_EQ(panoply.get("variant").getString(), "Off");
		ASSERT_EQ(panoply.get("slots").size(), 2u) << panoply.toString();
		EXPECT_EQ(panoply.get("slots").at(1).get("mask").getString(), "user");
		EXPECT_EQ(panoply.get("slots").at(1).get("title").getString(), "User color");
		EXPECT_EQ(panoply.get("slots").at(1).get("colors").size(), 8u);
		const QImage off = screenshot(client);

		// a color: the answer at once, the calculation in the background, then the event
		const uint64 from = nextEvent(client);
		panoply = ok(client, "view.panoply", json("{\"colors\": {\"user\": \"U5\"}}"));
		EXPECT_TRUE(panoply.get("enabled").getBool());
		EXPECT_EQ(panoply.get("variant").getString(), "FY U5");
		EXPECT_TRUE(hasEvent(events(client, { "panoply_finished" }, from, 60000), "panoply_finished", "FY U5"));
		EXPECT_TRUE(hasEvent(events(client, { "panoply_changed" }, from, 1000), "panoply_changed", "FY U5"));
		panoply = ok(client, "view.state").get("panoply");
		int shown = 0;
		for (uint i = 0; i < panoply.get("textures").size(); ++i)
		{
			const CJsonValue &texture = panoply.get("textures").at(i);
			if (texture.get("masks").size() == 0)
				continue;
			EXPECT_EQ(texture.get("state").getString(), "shown") << texture.toString();
			EXPECT_EQ(texture.get("panoply").getString(), "common/characters_maps_hr/directories.py:55");
			const std::string variant = texture.get("variant_file").getString();
			EXPECT_TRUE(variant.size() > 7 && variant.substr(variant.size() - 7) == "_U5.tga") << variant;
			++shown;
		}
		EXPECT_GT(shown, 0);
		EXPECT_GT(differingPixels(off, screenshot(client), 24), 100);

		// the arguments are checked before anything changes
		EXPECT_TRUE(refused(client, "view.panoply", json("{\"colors\": {\"user\": \"U9\"}}")).find("must be one of U1, U2") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.panoply", json("{\"colors\": {\"user\": 5}}")).find("must be one of") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.panoply", json("{\"colors\": {\"wings\": \"W1\"}}")).find("do not have") != std::string::npos);
		EXPECT_TRUE(refused(client, "view.panoply", json("{\"enabled\": \"yes\"}")).find("enabled") != std::string::npos);
		EXPECT_EQ(ok(client, "view.state").get("panoply").get("variant").getString(), "FY U5");

		// off: the textures as they are
		EXPECT_EQ(ok(client, "view.panoply", json("{\"enabled\": false}")).get("variant").getString(), "Off");
		EXPECT_LT(differingPixels(off, screenshot(client), 8), 50);
	});
}

TEST(MtledCtrl, AnimationKeys)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(NLMTLCORPUS::Waterfall, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	const std::string waterfall = NLMTLCORPUS::Waterfall;
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", waterfall).set("timeout_ms", 150000), 160000);
		// the material with an animated texture matrix
		const CJsonValue tree = ok(client, "material.tree");
		uint64 animated = 0;
		CJsonValue track;
		for (uint i = 0; i < tree.get("materials").size() && animated == 0; ++i)
		{
			const CJsonValue &m = tree.get("materials").at(i);
			if (m.get("kind").getString() == "Multi/Sub-Object")
				continue;
			const SCtrlAnswer tracks = client.call("material.tracks", CJsonValue::object().set("material", m.get("id")));
			if (tracks.Ok && tracks.Result.get("tracks").size() > 0)
			{
				animated = (uint64)m.get("id").getInt(0);
				track = tracks.Result.get("tracks").at(0);
			}
		}
		ASSERT_NE(animated, 0u) << "no material of the waterfall has animation keys: " << tree.toString().substr(0, 400);
		ASSERT_GT(track.get("keys").size(), 0u) << track.toString();

		// the view plays the default animations
		EXPECT_TRUE(ok(client, "view.state").get("animation").get("available").getBool());
		EXPECT_TRUE(ok(client, "view.animation", json("{\"play\": true}")).get("animation").get("playing").getBool());
		EXPECT_TRUE(refused(client, "view.animation", json("{\"time\": 0.5}")).find("stop it first") != std::string::npos);
		ok(client, "view.animation", json("{\"play\": false}"));
		EXPECT_DOUBLE_EQ(ok(client, "view.animation", json("{\"time\": 0.5}")).get("animation").get("time").getNumber(), 0.5);

		// what moves with the real time: the flares, the fades of the shadows and the particle systems while nothing plays, what
		// moves by itself while the animation plays, the water as View > While Playing > Water says; the settings keep the check
		CJsonValue animation = ok(client, "view.state").get("animation");
		EXPECT_TRUE(animation.get("water").getBool());
		EXPECT_EQ(animation.get("moving").toString(), "[\"flares\",\"shadow_fades\",\"particles\"]");
		const uint64 from = nextEvent(client);
		animation = ok(client, "view.animation", json("{\"play\": true}")).get("animation");
		EXPECT_EQ(animation.get("moving").toString(), "[\"flares\",\"shadow_fades\",\"particles\",\"water\",\"wind\",\"lightmaps\",\"trails\"]");
		animation = ok(client, "view.animation", json("{\"water\": false}")).get("animation");
		EXPECT_FALSE(animation.get("water").getBool());
		EXPECT_EQ(animation.get("moving").toString(), "[\"flares\",\"shadow_fades\",\"particles\",\"wind\",\"lightmaps\",\"trails\"]");
		EXPECT_FALSE(ok(client, "app.settings").get("while_playing").get("water").getBool());
		const CJsonValue changes = events(client, { "animation_changed" }, from, 5000);
		EXPECT_TRUE(hasEvent(changes, "animation_changed", "\"playing\":true,\"water\":true")) << changes.toString();
		EXPECT_TRUE(hasEvent(changes, "animation_changed", "\"playing\":true,\"water\":false")) << changes.toString();
		animation = ok(client, "view.animation", json("{\"play\": false, \"water\": true}")).get("animation");
		EXPECT_TRUE(animation.get("water").getBool());
		EXPECT_FALSE(animation.get("playing").getBool());
		EXPECT_EQ(animation.get("moving").toString(), "[\"flares\",\"shadow_fades\",\"particles\"]");
		EXPECT_TRUE(ok(client, "app.settings").get("while_playing").get("water").getBool());
		ok(client, "view.animation", json("{\"time\": 0.5}"));

		// the keys replaced as one undo step, then taken back
		CJsonValue keys = CJsonValue::array();
		for (uint i = 0; i < track.get("keys").size(); ++i)
		{
			CJsonValue key = CJsonValue::array();
			key.push(track.get("keys").at(i).get("ticks"));
			key.push(CJsonValue(track.get("keys").at(i).get("value").getNumber() + 0.25));
			keys.push(key);
		}
		CJsonValue args = CJsonValue::object();
		args.set("material", animated);
		args.set("slot", track.get("slot"));
		args.set("coord", track.get("coord"));
		args.set("keys", keys);
		std::printf("[ INFO     ] the first track of the waterfall is %s\n", track.get("interpolation").getString().c_str());
		if (!track.get("editable").getBool())
		{
			EXPECT_TRUE(refused(client, "material.set_track", args).find("not linear") != std::string::npos);
			return;
		}
		const sint64 before = ok(client, "doc.undo_stack").get("count").getInt(0);
		const CJsonValue set = ok(client, "material.set_track", args);
		EXPECT_NEAR(set.get("keys").at(0).get("value").getNumber(), track.get("keys").at(0).get("value").getNumber() + 0.25, 1e-4) << set.toString();
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(0), before + 1);
		CJsonValue twice = args;
		CJsonValue same = CJsonValue::array();
		same.push(keys.at(0));
		same.push(keys.at(0));
		twice.set("keys", same);
		EXPECT_TRUE(refused(client, "material.set_track", twice).find("two keys at") != std::string::npos);
		ok(client, "doc.undo");
		const CJsonValue back = ok(client, "material.tracks", CJsonValue::object().set("material", animated)).get("tracks").at(0);
		EXPECT_EQ(back.get("keys").toString(), track.get("keys").toString());
	});
}

/// The Messages tab through the endpoint: app.messages lists what the tab lists, app.state counts them, the event messages_changed
/// tells a load and a close; ui.tree reaches the lines of the tab, its tab bar and the text of the log as window text, so an endpoint
/// whose content is untrusted gives a place of the log outside the graphics folder by its name only
TEST(MtledCtrl, TheMessagesTabAndTheLogThroughAnEndpointWithUntrustedContent)
{
	CCtrlFixture f(false);
	f.Editor.Project.writeObjModel("models/crate.obj");
	// a save that did not end left a file beside the model: a warning of its load
	{
		QFile left(f.Editor.Project.file("models/crate.obj.saving1"));
		ASSERT_TRUE(left.open(QIODevice::WriteOnly));
		left.write("half a save");
	}
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		EXPECT_FALSE(client.hello().get("trusted").getBool());
		const uint64 from = nextEvent(client);
		ok(client, "doc.open", json("{\"path\": \"models/crate.obj\", \"timeout_ms\": 60000}"), 70000);
		const CJsonValue tab = ok(client, "app.messages");
		EXPECT_EQ(tab.get("scene").getString(), "crate.obj") << tab.toString();
		EXPECT_EQ(tab.get("warnings").getInt(0), 1) << tab.toString();
		EXPECT_FALSE(tab.get("open").getBool());
		bool left = false;
		for (uint i = 0; i < tab.get("messages").size(); ++i)
		{
			const CJsonValue &m = tab.get("messages").at(i);
			left = left || (m.get("level").getString() == "warning" && m.get("about").getString() == "Scene" && m.get("text").getString().find("is left from a save") != std::string::npos);
		}
		EXPECT_TRUE(left) << tab.toString();
		EXPECT_EQ(ok(client, "app.state").get("messages").get("warnings").getInt(0), 1);
		const CJsonValue changed = events(client, std::vector<std::string> { "messages_changed" }, from, 10000);
		EXPECT_TRUE(hasEvent(changed, "messages_changed", "crate.obj")) << changed.toString();
	});
	// a line of the log that names a place outside the graphics folder: the window shows it whole
	const QString outside = QDir::cleanPath(QDir::tempPath() + "/nl_mtled_outside/notes.txt");
	nlinfo("A line of the test about '%s'", QDir::toNativeSeparators(outside).toUtf8().constData());
	CMainWindow *window = f.Editor.window();
	QCoreApplication::processEvents();
	EXPECT_TRUE(window->logPanel()->output()->toPlainText().contains(QDir::toNativeSeparators(outside)));
	window->showBottomTab(CMainWindow::BottomConsole);
	f.run([&](CCtrlTestClient &client) {
		EXPECT_TRUE(ok(client, "app.messages", json("{\"max\": 1}")).get("open").getBool() == false) << "the Console tab is open, not the Messages tab";
		const CJsonValue log = ok(client, "ui.tree", json("{\"root\": \"commandLogOutput\", \"depth\": 0}"));
		EXPECT_NE(std::string::npos, log.toString().find("A line of the test about")) << log.toString().substr(0, 2000);
		expectNoPlace(placeForms({ outside }), log, "the text of the log in ui.tree");
		// the Messages tab with the count of its lines
		const CJsonValue counts = ok(client, "app.messages", json("{\"max\": 1}"));
		const sint64 total = counts.get("errors").getInt(0) + counts.get("warnings").getInt(0) + counts.get("notes").getInt(0);
		const CJsonValue bar = ok(client, "ui.tree", json("{\"root\": \"bottomTabs\", \"depth\": 0}"));
		EXPECT_NE(std::string::npos, bar.toString().find(NLMISC::toString("\"Messages (%d)\"", (int)total))) << bar.toString();
	});
	window->showBottomTab(CMainWindow::BottomMessages);
	f.run([&](CCtrlTestClient &client) {
		EXPECT_TRUE(ok(client, "app.messages").get("open").getBool());
		const CJsonValue rows = ok(client, "ui.tree", json("{\"root\": \"messagesTree\", \"depth\": 0}"));
		EXPECT_NE(std::string::npos, rows.toString().find("is left from a save")) << rows.toString().substr(0, 2000);
		// the close empties the tab
		const uint64 from = nextEvent(client);
		ok(client, "doc.close");
		const CJsonValue closed = ok(client, "app.messages");
		EXPECT_TRUE(closed.get("scene").isNull()) << closed.toString();
		EXPECT_EQ(closed.get("messages").size(), 0u);
		EXPECT_TRUE(hasEvent(events(client, std::vector<std::string> { "messages_changed" }, from, 10000), "messages_changed"));
	});
	window->setBottomPanelShown(false);
}

/// The start page of an endpoint with untrusted content (R2 delta, M1): its recent files outside the project, in folders whose
/// names hold an apostrophe and a comma, reach ui.tree without their paths: the links name the rows (recent:<n>), the folders
/// and the tooltips are paths the window noted
TEST(MtledCtrl, TheStartPageGivesNoPathOfARecentFileOutsideTheProject)
{
	CCtrlFixture f(false);
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	const QString outside = QDir::cleanPath(f.Editor.Project.scratch().filePath("outside place"));
	const QStringList files = { outside + "/Jan's projects/secret door.max", outside + "/Client A, Inc/maps/secret client.max" };
	for (const QString &file : files)
	{
		QDir().mkpath(QFileInfo(file).absolutePath());
		QFile write(file);
		ASSERT_TRUE(write.open(QIODevice::WriteOnly));
	}
	CMainWindow *window = f.Editor.window();
	for (const QString &file : files)
		window->addRecentFile(file);
	window->updateRecentMenu();
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	ASSERT_EQ(window->startRecentRows().size(), 2);
	EXPECT_TRUE(window->startRecentRows().first()->text().contains("href=\"recent:")) << window->startRecentRows().first()->text().toStdString();
	EXPECT_FALSE(window->startRecentRows().first()->text().contains("file:")) << window->startRecentRows().first()->text().toStdString();
	const std::vector<std::string> forms = placeForms({ outside });
	f.run([&](CCtrlTestClient &client) {
		const CJsonValue tree = ok(client, "ui.tree", json("{\"root\": \"startPage\", \"depth\": 6}"));
		EXPECT_NE(std::string::npos, tree.toString().find("startRecentRow")) << tree.toString().substr(0, 2000);
		expectNoPlace(forms, tree, "ui.tree of the start page");
		for (const char *piece : { "Jan's projects", "Client A, Inc", "outside place" })
			EXPECT_EQ(std::string::npos, tree.toString().find(piece)) << piece << " in " << tree.toString().substr(0, 3000);
		EXPECT_EQ(std::string::npos, tree.toString().find("<<a path")) << "a closing tag taken for a path";
		EXPECT_TRUE(ok(client, "app.settings").get("recent_files").toString().find("secret") == std::string::npos);
	});
	// a link still opens its file (the row keeps it): the file is no model the editor reads, and says so
	emit window->startRecentRows().first()->linkActivated("recent:0");
	QCoreApplication::processEvents();
	EXPECT_NE(-1, window->errorText().indexOf("secret client.max")) << window->errorText().toStdString();
}

/// The review's cases of N2 through an endpoint with untrusted content: the title of a file at the root of the graphics folder
/// (the start page showed its bare name), a path of the project the window did not note (a folder of the graphics folder, as
/// the folder tooltips of Select Texture write it), and a recent file at the root of a drive beside a line naming another
/// folder of that drive (a drive this machine does not have: what the window notes of a recent file is the point, not the disk)
TEST(MtledCtrl, TheNotedPathsOfTheWindowHideNothingOfTheProjectAndLeaveNoPieceOfAPathOutside)
{
	CCtrlFixture f(false);
	f.Editor.Project.writeGltfModel("door.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	CMainWindow *window = f.Editor.window();
	window->addRecentFile("Q:/test.max");
	window->updateRecentMenu();
	QLabel *probe = new QLabel(window);
	probe->setObjectName("notedPathsProbe");
	const QString trees = QDir::toNativeSeparators(f.Editor.Project.graphics() + "/textures/trees");
	probe->setText(trees);
	probe->setToolTip("ERROR: cannot open Q:\\other project\\textures\\a.png");
	probe->show();
	QCoreApplication::processEvents();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"door.gltf\"}"), 70000);
		const std::string title = ok(client, "app.state").get("title").getString();
		EXPECT_EQ(0u, title.find("door.gltf")) << title;
		EXPECT_EQ(std::string::npos, title.find("<a path outside")) << title;
		EXPECT_NE(std::string::npos, title.find("<the project>")) << title;
		const CJsonValue tree = ok(client, "ui.tree", json("{\"root\": \"notedPathsProbe\", \"depth\": 1}"));
		const std::string text = tree.toString();
		EXPECT_NE(std::string::npos, text.find(CJsonValue(trees.toStdString()).toString())) << text;
		EXPECT_NE(std::string::npos, text.find("ERROR: cannot open <a path outside the graphics folder>\"")) << text;
		EXPECT_EQ(std::string::npos, text.find("other project")) << text;
		const CJsonValue menu = ok(client, "ui.tree", json("{\"root\": \"startPage\", \"depth\": 6}"));
		EXPECT_EQ(std::string::npos, menu.toString().find("Q:")) << menu.toString().substr(0, 2000);
	});
}

// A file that is read-only on disk, through the endpoint: the notice above the view in app.state (a note, without an action) and in
// the tree of the widgets, not in the texts of the pages; the notice that offers Reload once the file can be written. A glTF that
// keeps its NeL data in the file takes edits all the same: a warning while it has some
TEST(MtledCtrl, AFileReadOnlyOnDisk)
{
	CCtrlFixture f;
	QDir().mkpath(f.Editor.Project.file("max"));
	const QString street = f.Editor.Project.file("max/street.max"), quads = f.Editor.Project.writeGltfModel("props/quads.gltf");
	ASSERT_TRUE(QFile::copy(QString::fromUtf8(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max", street));
	const QFile::Permissions writable = QFile::permissions(quads) | QFile::WriteOwner | QFile::WriteUser;
	const QFile::Permissions locked = QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther;
	ASSERT_TRUE(QFile::setPermissions(street, locked));
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"max/street.max\"}"), 70000);
		CJsonValue notices = ok(client, "app.state").get("notices");
		ASSERT_EQ(notices.size(), 1u) << notices.toString();
		EXPECT_EQ(notices.at(0).get("name").getString(), "readOnlyNotice");
		EXPECT_EQ(notices.at(0).get("level").getString(), "note");
		EXPECT_EQ(notices.at(0).get("text").getString(), "street.max is read-only on disk: it takes no edits.");
		EXPECT_NE(notices.at(0).get("detail").getString().find("not checked out?"), std::string::npos) << notices.toString();
		EXPECT_EQ(notices.at(0).get("actions").size(), 0u) << notices.toString();
		const std::string bar = ok(client, "ui.tree", json("{\"root\": \"fileNotices\"}")).toString();
		for (const char *part : { "readOnlyNoticeText", "street.max is read-only on disk" })
			EXPECT_NE(bar.find(part), std::string::npos) << part << ": " << bar;
		for (const char *page : { "node", "material" })
		{
			ok(client, "ui.page", CJsonValue::object().set("page", page));
			EXPECT_EQ(ok(client, "ui.tree", json("{\"root\": \"materialPanel\", \"depth\": 12}")).toString().find("is read-only on disk\""), std::string::npos) << page;
			EXPECT_EQ(ok(client, "app.state").get("notices").size(), 1u) << page;
		}
		CJsonValue disk = ok(client, "doc.check_disk");
		EXPECT_TRUE(disk.get("read_only_on_disk").getBool()) << disk.toString();
		EXPECT_FALSE(disk.get("writable_again").getBool()) << disk.toString();
		ASSERT_TRUE(QFile::setPermissions(street, writable));
		disk = ok(client, "doc.check_disk");
		EXPECT_FALSE(disk.get("read_only_on_disk").getBool()) << disk.toString();
		EXPECT_TRUE(disk.get("writable_again").getBool()) << disk.toString();
		notices = ok(client, "app.state").get("notices");
		ASSERT_EQ(notices.size(), 1u) << notices.toString();
		EXPECT_EQ(notices.at(0).get("name").getString(), "diskNotice");

		// a glTF: the choice of the place of its data decides which file a save writes
		ok(client, "doc.open", json("{\"path\": \"props/quads.gltf\"}"), 70000);
		ASSERT_TRUE(QFile::setPermissions(quads, locked));
		EXPECT_FALSE(ok(client, "doc.check_disk").get("read_only_on_disk").getBool()) << "its data goes into a sidecar";
		ok(client, "doc.storage", json("{\"place\": \"file\"}"));
		notices = ok(client, "app.state").get("notices");
		ASSERT_EQ(notices.size(), 1u) << notices.toString();
		EXPECT_EQ(notices.at(0).get("level").getString(), "warning") << "an edit that cannot be saved";
		EXPECT_EQ(notices.at(0).get("text").getString(), "quads.gltf is read-only on disk: its edits cannot be saved.");
		ok(client, "doc.undo");
		EXPECT_EQ(ok(client, "app.state").get("notices").size(), 0u);
	});
	QFile::setPermissions(street, writable);
	QFile::setPermissions(quads, writable);
}

/// view.turn_to and view.orientation: the views of the navigation cube by name, at once, about the same target at the same
/// distance, each a step of the view history
TEST(MtledCtrl, TheViewsOfTheNavigationCube)
{
	CCtrlFixture f;
	f.Editor.Project.writeObjModel("models/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/crate.obj\"}"), 70000);
		const CJsonValue start = ok(client, "view.orientation");
		EXPECT_TRUE(start.get("view").isNull()) << "the first view of a scene is between the views of the cube: " << start.toString();
		EXPECT_EQ(start.get("nearest").getString(), "top-front-left") << start.toString();
		EXPECT_TRUE(start.get("navigation_cube").get("shown").getBool());
		EXPECT_TRUE(start.get("navigation_cube").get("drawn").getBool()) << start.toString();
		EXPECT_EQ(start.get("navigation_cube").get("box").size(), 3u);
		EXPECT_FALSE(start.get("navigation_cube").get("turning").getBool());
		{
			// the home button in the top right corner of the box, the box of the axes at the bottom left of the view, as far from
			// its left edge as the box is from the top one
			const CJsonValue cube = start.get("navigation_cube");
			const CJsonValue box = cube.get("box"), home = cube.get("home"), axes = start.get("axes").get("box");
			EXPECT_TRUE(start.get("axes").get("shown").getBool() && start.get("axes").get("drawn").getBool()) << start.toString();
			ASSERT_EQ(home.size(), 3u) << start.toString();
			ASSERT_EQ(axes.size(), 3u) << start.toString();
			const double left = box.at(0).getNumber(), top = box.at(1).getNumber(), side = box.at(2).getNumber();
			EXPECT_GT(home.at(0).getNumber(), left + side / 2) << start.toString();
			EXPECT_LT(home.at(0).getNumber() + home.at(2).getNumber(), left + side) << start.toString();
			EXPECT_LT(home.at(1).getNumber(), top + side / 2) << start.toString();
			EXPECT_GT(home.at(1).getNumber() - home.at(2).getNumber(), top) << start.toString();
			EXPECT_EQ(axes.at(0).getNumber(), top) << start.toString();
			EXPECT_GT(axes.at(1).getNumber(), top + side) << start.toString();
		}
		const double distance = start.get("target_distance").getNumber();

		const CJsonValue top = ok(client, "view.turn_to", json("{\"view\": \"top\"}"));
		EXPECT_EQ(top.get("view").getString(), "top") << top.toString();
		EXPECT_NEAR(top.get("pitch_degrees").getNumber(), -90.0, 1e-3);
		EXPECT_NEAR(top.get("up").at(1).getNumber(), 1.0, 1e-4) << "+Y up the screen from the top";
		EXPECT_NEAR(top.get("direction").at(2).getNumber(), -1.0, 1e-4);
		EXPECT_EQ(top.get("target").toString(), start.get("target").toString());
		EXPECT_NEAR(top.get("target_distance").getNumber(), distance, distance * 1e-4);
		// the faces of an edge or a corner in any order
		const CJsonValue corner = ok(client, "view.turn_to", json("{\"view\": \"right-front-top\"}"));
		EXPECT_EQ(corner.get("view").getString(), "top-front-right") << corner.toString();
		EXPECT_NEAR(corner.get("heading_degrees").getNumber(), 135.0, 1e-3);
		EXPECT_NEAR(corner.get("roll_degrees").getNumber(), 0.0, 1e-3);
		EXPECT_EQ(ok(client, "view.turn_to", json("{\"view\": \"front-left\"}")).get("view").getString(), "front-left");
		EXPECT_EQ(ok(client, "view.camera").get("target").toString(), start.get("target").toString());
		EXPECT_NE(refused(client, "view.turn_to", json("{\"view\": \"top-bottom\"}")).find("top-front-right"), std::string::npos);
		EXPECT_FALSE(refused(client, "view.turn_to", json("{\"view\": \"sideways\"}")).empty());
		EXPECT_FALSE(refused(client, "view.turn_to").empty()) << "the view is required";
		// a step of the view history each
		ok(client, "view.history", json("{\"step\": \"previous\"}"));
		EXPECT_EQ(ok(client, "view.orientation").get("view").getString(), "top-front-right");
		// home: the first view, its framing included
		const CJsonValue home = ok(client, "view.turn_to", json("{\"view\": \"home\"}"));
		EXPECT_TRUE(home.get("view").isNull());
		for (uint i = 0; i < 3; ++i)
		{
			EXPECT_NEAR(home.get("direction").at(i).getNumber(), start.get("direction").at(i).getNumber(), 1e-4);
			EXPECT_NEAR(home.get("target").at(i).getNumber(), start.get("target").at(i).getNumber(), 1e-4);
		}
		// the menu's entries do the same: View > Orientation > Bottom, the bottom view with -Y up the screen
		ok(client, "ui.action", json("{\"action\": \"View/Orientation/Bottom\"}"));
		const CJsonValue bottom = ok(client, "view.orientation");
		EXPECT_EQ(bottom.get("view").getString(), "bottom") << bottom.toString();
		EXPECT_NEAR(bottom.get("up").at(1).getNumber(), -1.0, 1e-4);
		// the cube hidden (View > Navigation Cube), the turns still work
		ok(client, "ui.action", json("{\"action\": \"View/Navigation Cube\", \"checked\": false}"));
		const CJsonValue hidden = ok(client, "view.turn_to", json("{\"view\": \"back\"}"));
		EXPECT_FALSE(hidden.get("navigation_cube").get("shown").getBool());
		EXPECT_FALSE(hidden.get("navigation_cube").get("drawn").getBool());
		EXPECT_EQ(hidden.get("view").getString(), "back");
		// the axes stay: they have a switch of their own (View > Axes)
		EXPECT_TRUE(hidden.get("axes").get("shown").getBool()) << hidden.toString();
		EXPECT_TRUE(hidden.get("axes").get("drawn").getBool()) << hidden.toString();
		EXPECT_EQ(hidden.get("axes").get("box").toString(), start.get("axes").get("box").toString());
		ok(client, "ui.action", json("{\"action\": \"View/Axes\", \"checked\": false}"));
		ok(client, "ui.action", json("{\"action\": \"View/Navigation Cube\", \"checked\": true}"));
		const CJsonValue cubeAlone = ok(client, "view.orientation");
		EXPECT_TRUE(cubeAlone.get("navigation_cube").get("drawn").getBool()) << cubeAlone.toString();
		EXPECT_FALSE(cubeAlone.get("axes").get("shown").getBool()) << cubeAlone.toString();
		EXPECT_FALSE(cubeAlone.get("axes").get("drawn").getBool()) << cubeAlone.toString();
		EXPECT_FALSE(cubeAlone.get("axes").has("box")) << cubeAlone.toString();
		ok(client, "ui.action", json("{\"action\": \"View/Axes\", \"checked\": true}"));
		EXPECT_TRUE(ok(client, "view.orientation").get("axes").get("drawn").getBool());
	});
}

// The NeL properties of the nodes through the endpoint: the catalogue, the properties of a node, several rows stored
// as one undo step, what is refused and why (and that nothing of a refused call is kept), Reset, and the page of the
// panel at the right
TEST(MtledCtrl, TheNelPropertiesOfTheNodes)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	const QString file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(file, error)) << error.toStdString();
	f.Editor.Project.writeGltfModel("models/quads.gltf");
	// a model whose sidecar has a node part the export cannot use (two entries of one name)
	f.Editor.Project.writeGltfModel("models/twice.gltf");
	{
		QFile sidecar(f.Editor.Project.file("models/twice.nel.gltf"));
		ASSERT_TRUE(sidecar.open(QIODevice::WriteOnly));
		sidecar.write("{\"asset\":{\"version\":\"2.0\"},\"materials\":[],\"nodes\":[{\"name\":\"Left\"},{\"name\":\"Left\"}]}");
	}
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file.toStdString()).set("timeout_ms", 150000), 160000);
		// the catalogue: every row of the table
		const CJsonValue catalogue = ok(client, "node.catalogue");
		ASSERT_EQ(catalogue.get("properties").size(), (uint)NLSCENEPROPS::NodePropCount);
		bool listed = false;
		for (uint i = 0; i < catalogue.get("properties").size(); ++i)
		{
			const CJsonValue &row = catalogue.get("properties").at(i);
			if (row.get("key").getString() != "lod.dist_max")
				continue;
			listed = true;
			EXPECT_EQ(row.get("type").getString(), "float") << row.toString();
			EXPECT_EQ(row.get("default").getNumber(), 1000.0) << row.toString();
			EXPECT_EQ(row.get("rollout").getString(), "LOD & MRM") << row.toString();
			EXPECT_EQ(row.get("kinds").at(0).getString(), "geometry") << row.toString();
			EXPECT_TRUE(row.get("max_file").getBool()) << row.toString();
		}
		EXPECT_TRUE(listed);

		const CJsonValue found = ok(client, "scene.nodes", json("{\"filter\": \"FY_Acc_Table_B_1\"}"));
		ASSERT_GE(found.get("nodes").size(), 1u) << found.toString().substr(0, 400);
		const sint64 id = found.get("nodes").at(0).get("id").getInt(0);
		// no nodes given and none selected
		EXPECT_TRUE(refused(client, "node.get", CJsonValue::object()).find("needs nodes") != std::string::npos);
		const CJsonValue keys = json("[\"lod.dist_max\", \"instance.dont_export\", \"collision.camera\"]");
		const CJsonValue got = ok(client, "node.get", CJsonValue::object().set("nodes", idList(id)).set("keys", keys));
		ASSERT_EQ(got.get("properties").size(), 3u) << got.toString();
		EXPECT_TRUE(got.get("stores_properties").getBool()) << got.toString();
		EXPECT_EQ(got.get("properties").at(0).get("nodes").getInt(0), 1) << got.toString();
		EXPECT_TRUE(got.get("properties").at(0).get("editable").getBool()) << got.toString();
		EXPECT_EQ(got.get("nodes").at(0).get("kinds").at(0).getString(), "geometry") << got.toString();
		// without keys: the rows the export reads on the node, none of a light
		const CJsonValue all = ok(client, "node.get", CJsonValue::object().set("nodes", idList(id)));
		bool light = false;
		for (uint i = 0; i < all.get("properties").size(); ++i)
			light = light || (all.get("properties").at(i).get("key").getString() == "light.group" && all.get("properties").at(i).get("nodes").getInt(0) != 0);
		EXPECT_FALSE(light);
		EXPECT_GT(all.get("properties").size(), 50u);

		// three rows: one undo step, an enumeration by the caption of its item
		const CJsonValue set = ok(client, "node.set",
		    CJsonValue::object().set("nodes", idList(id)).set("values", json("{\"lod.dist_max\": 150, \"instance.dont_export\": true, \"collision.camera\": \"Forced\"}")));
		EXPECT_TRUE(set.get("changed").getBool()) << set.toString();
		EXPECT_EQ(set.get("undo_text").getString(), "3 NeL properties on 'FY_Acc_Table_B_1'") << set.toString();
		ASSERT_EQ(set.get("properties").size(), 3u) << set.toString();
		for (uint i = 0; i < 3; ++i)
		{
			const CJsonValue &row = set.get("properties").at(i);
			if (row.get("key").getString() == "lod.dist_max")
				EXPECT_EQ(row.get("value").getNumber(), 150.0) << row.toString();
			else if (row.get("key").getString() == "instance.dont_export")
				EXPECT_TRUE(row.get("value").getBool()) << row.toString();
			else
				EXPECT_EQ(row.get("value").getInt(-1), 2) << row.toString();
			EXPECT_EQ(row.get("stored").getInt(0), 1) << row.toString();
		}
		EXPECT_TRUE(set.get("nodes").at(0).get("edited").getBool()) << set.toString();
		ok(client, "doc.undo");
		const CJsonValue undone = ok(client, "node.get", CJsonValue::object().set("nodes", idList(id)).set("keys", keys));
		EXPECT_EQ(undone.get("properties").toString(), got.get("properties").toString());

		// what is refused, with the reason; a call that is refused for one row keeps nothing of the others
		const auto setRefused = [&](const char *values) {
			return refused(client, "node.set", CJsonValue::object().set("nodes", idList(id)).set("values", json(values)));
		};
		EXPECT_TRUE(setRefused("{\"no.such\": 1}").find("is no property") != std::string::npos);
		EXPECT_TRUE(setRefused("{\"lod.dist_max\": \"far\"}").find("takes a number") != std::string::npos);
		EXPECT_TRUE(setRefused("{\"lod.dist_max\": -1}").find("is no value of") != std::string::npos);
		EXPECT_TRUE(setRefused("{\"instance.group\": \"a/b\"}").find("'/'") != std::string::npos);
		const std::string notRead = setRefused("{\"lod.dist_max\": 151, \"light.group\": 1}");
		EXPECT_TRUE(notRead.find("does not read") != std::string::npos) << notRead;
		const CJsonValue kept = ok(client, "node.get", CJsonValue::object().set("nodes", idList(id)).set("keys", keys));
		EXPECT_EQ(kept.get("properties").toString(), got.get("properties").toString());
		const CJsonValue check = ok(client, "node.set", CJsonValue::object().set("nodes", idList(id)).set("values", json("{\"light.group\": 1, \"lod.dist_max\": 151}")).set("check", true));
		ASSERT_EQ(check.get("checks").size(), 2u) << check.toString();
		for (uint i = 0; i < 2; ++i)
			EXPECT_EQ(check.get("checks").at(i).get("allowed").getBool(), check.get("checks").at(i).get("key").getString() == "lod.dist_max") << check.toString();
		// the check refuses what the call refuses, with the same reason
		for (const char *values : { "{\"instance.group\": \"a/b\"}", "{\"lod.names\": [\"\"]}", "{\"lod.names\": [\"fy_acc_table_b_1\"]}", "{\"lod.dist_max\": -1}" })
		{
			const std::string reason = setRefused(values);
			const CJsonValue checked = ok(client, "node.set", CJsonValue::object().set("nodes", idList(id)).set("values", json(values)).set("check", true));
			ASSERT_EQ(checked.get("checks").size(), 1u) << checked.toString();
			EXPECT_FALSE(checked.get("checks").at(0).get("allowed").getBool()) << values << ": " << checked.toString();
			EXPECT_NE(reason.find(checked.get("checks").at(0).get("reason").getString()), std::string::npos) << values << ": " << reason << " / " << checked.toString();
		}
		// a number a float does not hold is refused, not turned into a reset
		EXPECT_TRUE(setRefused("{\"lod.dist_max\": 1e39}").find("finite") != std::string::npos);
		EXPECT_TRUE(setRefused("{\"mrm.dist_finest\": -1e300}").find("finite") != std::string::npos);
		EXPECT_EQ(ok(client, "node.get", CJsonValue::object().set("nodes", idList(id)).set("keys", keys)).get("properties").toString(), got.get("properties").toString());

		// one event per call that keeps something, none for a call that keeps nothing
		{
			const uint64 from = nextEvent(client);
			ok(client, "node.set", CJsonValue::object().set("nodes", idList(id)).set("values", json("{\"lod.dist_max\": 152, \"lod.blend_length\": 6, \"collision.camera\": 1}")));
			setRefused("{\"lod.dist_max\": 153, \"light.group\": 1}");
			ok(client, "doc.undo");
			const uint64 to = nextEvent(client);
			const CJsonValue changed = events(client, std::vector<std::string>(1, "node_properties_changed"), from, 0);
			EXPECT_EQ(changed.size(), 2u) << "one for the call, one for its undo: " << changed.toString();
			for (uint i = 0; i < changed.size(); ++i)
				EXPECT_LT((uint64)changed.at(i).get("idx").getInt(0), to) << changed.toString();
		}

		// Reset: the row is not stored any more
		ok(client, "node.set", CJsonValue::object().set("nodes", idList(id)).set("values", json("{\"lod.dist_max\": 150}")));
		const CJsonValue reset = ok(client, "node.reset", CJsonValue::object().set("nodes", idList(id)).set("keys", json("[\"lod.dist_max\"]")));
		EXPECT_EQ(reset.get("properties").at(0).get("stored").getInt(-1), 0) << reset.toString();
		EXPECT_EQ(reset.get("properties").at(0).get("value").getNumber(), 1000.0) << reset.toString();
		EXPECT_TRUE(reset.get("changed").getBool()) << reset.toString();
		// again: nothing changes, and the answer says why
		const CJsonValue again = ok(client, "node.reset", CJsonValue::object().set("nodes", idList(id)).set("keys", json("[\"lod.dist_max\"]")));
		EXPECT_FALSE(again.get("changed").getBool()) << again.toString();
		ASSERT_EQ(again.get("unchanged").size(), 1u) << again.toString();
		EXPECT_NE(again.get("unchanged").at(0).getString().find("nothing is stored"), std::string::npos) << again.toString();
		EXPECT_TRUE(refused(client, "node.reset", CJsonValue::object().set("nodes", idList(id)).set("keys", json("[\"no.such\"]"))).find("is no property") != std::string::npos);

		// the selection is the default of nodes, and the page of the panel
		ok(client, "scene.select", CJsonValue::object().set("nodes", idList(id)));
		EXPECT_EQ(ok(client, "node.get", CJsonValue::object().set("keys", json("[\"lod.dist_max\"]"))).get("nodes").at(0).get("id").getInt(0), id);
		EXPECT_EQ(ok(client, "ui.page").get("page").getString(), "material");
		EXPECT_EQ(ok(client, "ui.page", json("{\"page\": \"node\"}")).get("page").getString(), "node");
		EXPECT_EQ(ok(client, "app.state").get("page").getString(), "node");

		// a model of which no node takes edits, by a reason of the whole file: said by node.get, and by node.set before any
		// reason of the node or the row
		ok(client, "doc.open", json("{\"path\": \"models/twice.gltf\", \"discard\": true}"), 70000);
		const CJsonValue twice = ok(client, "scene.nodes", json("{\"filter\": \"Left\"}"));
		ASSERT_EQ(twice.get("nodes").size(), 1u) << twice.toString();
		const sint64 twiceNode = twice.get("nodes").at(0).get("id").getInt(0);
		const CJsonValue unstored = ok(client, "node.get", CJsonValue::object().set("nodes", idList(twiceNode)).set("keys", json("[\"lod.dist_max\"]")));
		EXPECT_FALSE(unstored.get("stores_properties").getBool()) << unstored.toString();
		EXPECT_NE(unstored.get("reason").getString().find("node part of the sidecar"), std::string::npos) << unstored.toString();
		const std::string unstoredSet = refused(client, "node.set", CJsonValue::object().set("nodes", idList(twiceNode)).set("values", json("{\"light.group\": 1}")));
		EXPECT_NE(unstoredSet.find("node part of the sidecar"), std::string::npos) << unstoredSet;
		EXPECT_EQ(unstoredSet.find("does not read"), std::string::npos) << unstoredSet;

		// a model file: the same methods on the nodes of a glTF. A row its export does not read is stored and says so
		// (note); a switch its export reads keeps the node out of the export
		ok(client, "doc.open", json("{\"path\": \"models/quads.gltf\", \"discard\": true}"), 70000);
		const CJsonValue meshes = ok(client, "scene.nodes", json("{\"filter\": \"Left\"}"));
		ASSERT_EQ(meshes.get("nodes").size(), 1u) << meshes.toString();
		const sint64 mesh = meshes.get("nodes").at(0).get("id").getInt(0);
		EXPECT_EQ(meshes.get("nodes").at(0).get("stored_properties").getInt(-1), 0) << meshes.toString();
		const CJsonValue model = ok(client, "node.get", CJsonValue::object().set("nodes", idList(mesh)).set("keys", json("[\"lod.dist_max\", \"instance.dont_export\"]")));
		EXPECT_TRUE(model.get("stores_properties").getBool()) << model.toString();
		ASSERT_EQ(model.get("properties").size(), 2u) << model.toString();
		EXPECT_NE(model.get("properties").at(0).get("note").getString().find("reads this property for neither"), std::string::npos) << model.toString();
		EXPECT_FALSE(model.get("properties").at(1).has("note")) << model.toString();
		const CJsonValue modelCheck = ok(client, "node.set", CJsonValue::object().set("nodes", idList(mesh)).set("values", json("{\"lod.dist_max\": 150}")).set("check", true));
		ASSERT_EQ(modelCheck.get("checks").size(), 1u) << modelCheck.toString();
		EXPECT_TRUE(modelCheck.get("checks").at(0).get("allowed").getBool()) << modelCheck.toString();
		const CJsonValue modelSet = ok(client, "node.set",
		    CJsonValue::object().set("nodes", idList(mesh)).set("values", json("{\"lod.dist_max\": 150, \"instance.dont_export\": true}")));
		EXPECT_TRUE(modelSet.get("changed").getBool()) << modelSet.toString();
		const CJsonValue flagged = ok(client, "scene.nodes", json("{\"filter\": \"Left\"}"));
		EXPECT_EQ(flagged.get("nodes").at(0).get("stored_properties").getInt(-1), 2) << flagged.toString();
		EXPECT_TRUE(flagged.get("nodes").at(0).get("properties_edited").getBool()) << flagged.toString();
		const CJsonValue modelReset = ok(client, "node.reset", CJsonValue::object().set("nodes", idList(mesh)).set("keys", json("[\"lod.dist_max\", \"instance.dont_export\"]")));
		EXPECT_TRUE(modelReset.get("changed").getBool()) << modelReset.toString();
		EXPECT_EQ(ok(client, "scene.nodes", json("{\"filter\": \"Left\"}")).get("nodes").at(0).get("stored_properties").getInt(-1), 0);
	});
}

// What the export makes of the value of Export animated materials (the texture animation of the material of the growth of the aura
// does not play while it is off) is a consequence, not a note: the export follows the row. The two nodes of the file with the switch
// off have the same: node.get gives it as the common text. With the switch of one on again, node.get gives each node's own
// (consequences, the node that has one) and no common text, whichever node comes first
TEST(MtledCtrl, TheConsequenceOfARowIsGivenPerNodeWhereTheNodesDiffer)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	const QString file = "sfx/3dsmax_projects/aura_divinity_growth.max";
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file.toStdString()).set("timeout_ms", 150000), 160000);
		const CJsonValue nodes = ok(client, "scene.nodes");
		sint64 aura = 0, other = 0;
		for (uint i = 0; i < nodes.get("nodes").size(); ++i)
		{
			const CJsonValue &n = nodes.get("nodes").at(i);
			if (n.get("name").getString() == "aura_divinity_growth01")
				aura = n.get("id").getInt(0);
			else if (n.get("name").getString() == "aura_divinity_growth02")
				other = n.get("id").getInt(0);
		}
		ASSERT_NE(aura, 0) << nodes.toString().substr(0, 600);
		ASSERT_NE(other, 0) << nodes.toString().substr(0, 600);
		const auto rowOf = [&](sint64 first, sint64 second) {
			CJsonValue ids = CJsonValue::array();
			ids.push(CJsonValue(first));
			if (second)
				ids.push(CJsonValue(second));
			return ok(client, "node.get", CJsonValue::object().set("nodes", ids).set("keys", json("[\"animation.materials\"]")));
		};
		// the second node has the switch off, as the file stores it
		const CJsonValue alone = rowOf(other, 0);
		const CJsonValue &row = alone.get("properties").at(0);
		EXPECT_NE(row.get("consequence").getString().find("does not play on this node until Export animated materials is on"), std::string::npos)
		    << alone.toString();
		EXPECT_FALSE(row.has("note")) << "the export follows the row: " << alone.toString();
		EXPECT_FALSE(rowOf(aura, 0).get("properties").at(0).has("consequence"));
		// the first off too: the same on both
		ok(client, "node.set", CJsonValue::object().set("nodes", idList(aura)).set("values", json("{\"animation.materials\": false}")));
		const CJsonValue same = rowOf(aura, other);
		EXPECT_EQ(same.get("properties").at(0).get("consequence").getString(), row.get("consequence").getString()) << same.toString();
		EXPECT_FALSE(same.get("properties").at(0).has("consequences")) << same.toString();
		// on again: the second's alone, per node, whichever comes first
		ok(client, "node.set", CJsonValue::object().set("nodes", idList(aura)).set("values", json("{\"animation.materials\": true}")));
		for (int order = 0; order < 2; ++order)
		{
			SCOPED_TRACE(order == 0 ? "the node with the consequence first" : "the node without one first");
			const CJsonValue both = order == 0 ? rowOf(other, aura) : rowOf(aura, other);
			const CJsonValue &r = both.get("properties").at(0);
			EXPECT_FALSE(r.has("consequence")) << both.toString();
			EXPECT_FALSE(r.has("note")) << both.toString();
			ASSERT_EQ(r.get("consequences").size(), 1u) << both.toString();
			EXPECT_EQ(r.get("consequences").at(0).get("node").getInt(0), other) << both.toString();
			EXPECT_EQ(r.get("consequences").at(0).get("text").getString(), row.get("consequence").getString()) << both.toString();
		}
	});
}

// Convert to NeL Material through the endpoint, in a .max file: the check says what the conversion would change and changes
// nothing, the call makes it as one undo step and lists the same sentences, and a material that is a NeL Material is
// refused by the check and by the call with one reason
TEST(MtledCtrl, ConvertToNelMaterialInAMaxFile)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	const QString file = "interfaces/anims_max/cp_zo_hom_view_face.max";
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(file, error)) << error.toStdString();
	f.Editor.Project.writeGltfModel("models/quads.gltf");
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file.toStdString()).set("timeout_ms", 150000), 160000);
		// a Standard material on a node
		ok(client, "material.select", json("{\"name\": \"cheuv\"}"));
		const CJsonValue check = ok(client, "material.convert", json("{\"check\": true}"));
		ASSERT_TRUE(check.get("allowed").getBool()) << check.toString();
		ASSERT_GE(check.get("consequences").size(), 1u) << check.toString();
		EXPECT_EQ(check.get("consequences").at(0).getString(), "1 node takes the NeL Material, and the scene's material library lists it in place of the Standard "
		                                                       "material. The Standard material stays in the file as the material under it.");
		EXPECT_FALSE(check.has("reason"));
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(-1), 0) << "the check changed the document";
		const CJsonValue done = ok(client, "material.convert");
		EXPECT_EQ(done.get("consequences").toString(), check.get("consequences").toString());
		EXPECT_TRUE(done.get("dirty").getBool()) << done.toString();
		CJsonValue stack = ok(client, "doc.undo_stack");
		EXPECT_EQ(stack.get("count").getInt(-1), 1) << stack.toString();
		// what only a NeL Material has takes an edit now
		ok(client, "material.set", json("{\"values\": {\"bUnlighted\": true}}"));
		// a NeL Material is not converted: the call and its check say why, with one reason
		const std::string again = refused(client, "material.convert");
		const CJsonValue checkedAgain = ok(client, "material.convert", json("{\"check\": true}"));
		EXPECT_FALSE(checkedAgain.get("allowed").getBool(true)) << checkedAgain.toString();
		EXPECT_FALSE(checkedAgain.has("consequences"));
		EXPECT_TRUE(again.find(checkedAgain.get("reason").getString()) != std::string::npos) << again;
		// taken back: the model is as it was loaded
		const CJsonValue undone = ok(client, "doc.undo", CJsonValue::object().set("steps", (sint32)2));
		EXPECT_FALSE(undone.get("dirty").getBool()) << undone.toString();
		EXPECT_TRUE(ok(client, "material.convert", json("{\"check\": true}")).get("allowed").getBool());
	});
}

// The name of a node through the endpoint: node.rename and its check, the LOD list that follows, the refusals with the
// reasons of the check, one event per step (the rename, its undo, its redo), the name in scene.nodes, and a node of a model
// file, which takes no other name
TEST(MtledCtrl, TheNameOfANode)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	const QString file = "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max";
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(file, error)) << error.toStdString();
	f.Editor.Project.writeGltfModel("models/quads.gltf");
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file.toStdString()).set("timeout_ms", 150000), 160000);
		const auto idOf = [&](const char *name) {
			const CJsonValue found = ok(client, "scene.nodes", CJsonValue::object().set("filter", std::string(name)));
			for (uint i = 0; i < found.get("nodes").size(); ++i)
				if (found.get("nodes").at(i).get("name").getString() == name)
					return found.get("nodes").at(i).get("id").getInt(0);
			ADD_FAILURE() << "no node " << name << ": " << found.toString().substr(0, 400);
			return (sint64)0;
		};
		const sint64 tree = idOf("FY_S2_palmtree_A");
		const sint64 lod = idOf("FY_S2_palmtreeA_X");
		const auto rename = [&](sint64 node, const std::string &name) { return CJsonValue::object().set("node", node).set("name", name); };

		// the check: taken, one reference follows; the refusals, by the check and by the call with the same reason
		const CJsonValue check = ok(client, "node.rename", rename(lod, "tree_lod1").set("check", true));
		EXPECT_TRUE(check.get("allowed").getBool()) << check.toString();
		EXPECT_EQ(check.get("references").getInt(-1), 1) << check.toString();
		// what the rename would change for the export beyond the name: of a mesh that gives no file, that another file may
		// show it as an XRef object; of the tree, the file of its shape too
		ASSERT_EQ(check.get("consequences").size(), 1u) << check.toString();
		EXPECT_EQ(check.get("consequences").at(0).getString().find("Another file can show 'FY_S2_palmtreeA_X' as an XRef object"), 0u) << check.toString();
		const CJsonValue treeCheck = ok(client, "node.rename", rename(tree, "palm_tree").set("check", true));
		ASSERT_EQ(treeCheck.get("consequences").size(), 2u) << treeCheck.toString();
		EXPECT_NE(treeCheck.get("consequences").at(0).getString().find("'palm_tree.shape' in place of 'fy_s2_palmtree_a.shape' (its shape)"), std::string::npos)
		    << treeCheck.toString();
		for (const char *name : { "", "fy_s2_palmtree_a" })
		{
			const std::string reason = refused(client, "node.rename", rename(lod, name));
			const CJsonValue checked = ok(client, "node.rename", rename(lod, name).set("check", true));
			EXPECT_FALSE(checked.get("allowed").getBool()) << name << ": " << checked.toString();
			EXPECT_NE(reason.find(checked.get("reason").getString()), std::string::npos) << name << ": " << reason << " / " << checked.toString();
		}
		EXPECT_TRUE(refused(client, "node.rename", rename(lod, "fy_s2_palmtree_a")).find("Another node of the scene is named") != std::string::npos);
		EXPECT_TRUE(refused(client, "node.rename", rename(tree, "a/b")).find("'/'") != std::string::npos);
		EXPECT_TRUE(refused(client, "node.rename", rename(99999, "x")).find("no node 99999") != std::string::npos);

		// the rename, its undo and its redo: one event each, no other event of the properties
		const uint64 from = nextEvent(client);
		const CJsonValue done = ok(client, "node.rename", rename(lod, "tree_lod1"));
		EXPECT_TRUE(done.get("changed").getBool()) << done.toString();
		EXPECT_EQ(done.get("node").get("name").getString(), "tree_lod1") << done.toString();
		EXPECT_TRUE(done.get("node").get("name_edited").getBool()) << done.toString();
		EXPECT_EQ(done.get("old_name").getString(), "FY_S2_palmtreeA_X") << done.toString();
		EXPECT_EQ(done.get("references").getInt(-1), 1) << done.toString();
		ASSERT_EQ(done.get("followed").size(), 1u) << done.toString();
		EXPECT_EQ(done.get("followed").at(0).get("node").get("id").getInt(0), tree) << done.toString();
		EXPECT_EQ(done.get("followed").at(0).get("key").getString(), "lod.names") << done.toString();
		EXPECT_EQ(done.get("followed").at(0).get("value").at(0).getString(), "tree_lod1") << done.toString();
		EXPECT_EQ(done.get("undo_text").getString(), "Rename 'FY_S2_palmtreeA_X' to 'tree_lod1' (and in 1 LOD list)") << done.toString();
		// the call does not ask: it renames, and says what its check said
		EXPECT_EQ(done.get("consequences").toString(), check.get("consequences").toString()) << done.toString();
		EXPECT_TRUE(done.get("dirty").getBool()) << done.toString();
		const CJsonValue listed = ok(client, "scene.nodes", json("{\"filter\": \"tree_lod1\"}"));
		ASSERT_EQ(listed.get("nodes").size(), 1u) << listed.toString();
		EXPECT_TRUE(listed.get("nodes").at(0).get("name_edited").getBool()) << listed.toString();
		EXPECT_EQ(listed.get("nodes").at(0).get("saved_name").getString(), "FY_S2_palmtreeA_X") << listed.toString();
		const CJsonValue lists = ok(client, "node.get", CJsonValue::object().set("nodes", idList(tree)).set("keys", json("[\"lod.names\"]")));
		EXPECT_EQ(lists.get("properties").at(0).get("value").at(0).getString(), "tree_lod1") << lists.toString();
		ok(client, "doc.undo");
		ok(client, "doc.redo");
		const uint64 to = nextEvent(client);
		const CJsonValue renamed = events(client, std::vector<std::string>(1, "node_renamed"), from, 0);
		EXPECT_EQ(renamed.size(), 3u) << "one for the rename, its undo and its redo: " << renamed.toString();
		for (uint i = 0; i < renamed.size(); ++i)
		{
			EXPECT_LT((uint64)renamed.at(i).get("idx").getInt(0), to) << renamed.toString();
			EXPECT_EQ(renamed.at(i).get("data").get("node").getInt(0), lod) << renamed.toString();
			ASSERT_EQ(renamed.at(i).get("data").get("referrers").size(), 1u) << renamed.toString();
			EXPECT_EQ(renamed.at(i).get("data").get("referrers").at(0).getInt(0), tree) << renamed.toString();
		}
		if (renamed.size() == 3u)
		{
			EXPECT_EQ(renamed.at(0).get("data").get("name").getString(), "tree_lod1") << renamed.toString();
			EXPECT_EQ(renamed.at(1).get("data").get("name").getString(), "FY_S2_palmtreeA_X") << renamed.toString();
		}
		EXPECT_EQ(events(client, std::vector<std::string>(1, "node_properties_changed"), from, 0).size(), 0u);
		// the same name again: nothing changes, and nothing is said
		const CJsonValue same = ok(client, "node.rename", rename(lod, "tree_lod1"));
		EXPECT_FALSE(same.get("changed").getBool()) << same.toString();
		EXPECT_EQ(same.get("consequences").size(), 0u) << same.toString();

		// a node of a model file takes no other name
		ok(client, "doc.open", json("{\"path\": \"models/quads.gltf\", \"discard\": true}"), 70000);
		const CJsonValue meshes = ok(client, "scene.nodes", json("{\"filter\": \"Left\"}"));
		ASSERT_EQ(meshes.get("nodes").size(), 1u) << meshes.toString();
		const sint64 mesh = meshes.get("nodes").at(0).get("id").getInt(0);
		EXPECT_TRUE(refused(client, "node.rename", rename(mesh, "Left2")).find("by their names") != std::string::npos);
		const CJsonValue modelCheck = ok(client, "node.rename", rename(mesh, "Left2").set("check", true));
		EXPECT_FALSE(modelCheck.get("allowed").getBool()) << modelCheck.toString();
	});
}

// The levels of a multi-LOD shape in scene.nodes: the node with the LOD list has lod_levels, the nodes of its slots in their order
// (itself the first) with the distance each reaches and whether it is a coarse mesh; its LOD node has lod_level and lod_coarse beside
// lod_of and lod; every other node has none of them. The plant has one LOD node, a coarse mesh
TEST(MtledCtrl, TheLevelsOfAMultiLodShapeInSceneNodes)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not name the graphics checkout";
	CCtrlFixture f;
	QString error;
	const QString file = "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max";
	ASSERT_TRUE(f.Editor.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", CJsonValue::object().set("path", file.toStdString()).set("timeout_ms", 150000), 160000);
		const CJsonValue all = ok(client, "scene.nodes", json("{\"limit\": 5000}"));
		const CJsonValue &nodes = all.get("nodes");
		ASSERT_GT(nodes.size(), 2u) << all.toString().substr(0, 400);
		// the node with the list
		int owner = -1;
		for (uint i = 0; i < nodes.size(); ++i)
		{
			if (nodes.at(i).get("lod_levels").isNull())
				continue;
			EXPECT_EQ(owner, -1) << "a second node with levels: " << nodes.at(i).toString();
			owner = (int)i;
		}
		ASSERT_GE(owner, 0) << "no node of the plant has lod_levels: " << all.toString().substr(0, 600);
		const CJsonValue &master = nodes.at((uint)owner);
		const sint64 masterId = master.get("id").getInt(0);
		const CJsonValue &levels = master.get("lod_levels");
		ASSERT_EQ(levels.size(), 2u) << master.toString();
		EXPECT_EQ(levels.at(0).get("level").getInt(0), 1) << master.toString();
		EXPECT_EQ(levels.at(0).get("node").getInt(0), masterId) << "the first level is the node with the list: " << master.toString();
		EXPECT_FALSE(levels.at(0).get("coarse").getBool()) << master.toString();
		EXPECT_GT(levels.at(0).get("dist_max").getNumber(), 0.0) << master.toString();
		EXPECT_EQ(levels.at(1).get("level").getInt(0), 2) << master.toString();
		EXPECT_TRUE(levels.at(1).get("coarse").getBool()) << "the LOD node of this plant is a coarse mesh: " << master.toString();
		EXPECT_GE(levels.at(1).get("dist_max").getNumber(), levels.at(0).get("dist_max").getNumber() - 1e-3) << master.toString();
		EXPECT_TRUE(master.get("lod_level").isNull()) << master.toString();
		EXPECT_TRUE(master.get("lod_of").isNull()) << master.toString();
		// its LOD node, and no other node with a level
		const sint64 lodId = levels.at(1).get("node").getInt(0);
		ASSERT_NE(lodId, masterId) << master.toString();
		bool found = false;
		for (uint i = 0; i < nodes.size(); ++i)
		{
			const CJsonValue &n = nodes.at(i);
			if (n.get("id").getInt(0) != lodId)
			{
				if ((int)i != owner)
					EXPECT_TRUE(n.get("lod_level").isNull() && n.get("lod_coarse").isNull() && n.get("lod_of").isNull()) << n.toString();
				continue;
			}
			found = true;
			EXPECT_EQ(n.get("lod_level").getInt(0), 2) << n.toString();
			EXPECT_TRUE(n.get("lod_coarse").getBool()) << n.toString();
			EXPECT_EQ(n.get("lod_of").getInt(0), masterId) << n.toString();
			EXPECT_EQ(n.get("lod").getInt(0), 1) << "the first name of the list: " << n.toString();
			EXPECT_TRUE(n.get("lod_levels").isNull()) << n.toString();
		}
		EXPECT_TRUE(found) << "the node of the second level is not in scene.nodes: " << lodId;
	});
}

#ifdef NL_MTLED_WITH_MAX
// A .max file saved with the time slider at another frame than 0 (the file of the probe P_keyed_default saved at frame 50):
// the state of the scene gives the time it is shown at, and the Messages tab says it; a file saved at frame 0 gives the time
// and says nothing of it
TEST(MtledCtrl, TheTimeOfAMaxFile)
{
	CCtrlFixture f;
	const QString keyed = QString::fromUtf8(MTLED_REPO_SOURCE) + "nel/tools/3d/pipeline_max/test_scene/keyed_default_50.max";
	const QString street = QString::fromUtf8(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";
	QDir().mkpath(f.Editor.Project.file("max"));
	ASSERT_TRUE(QFile::copy(keyed, f.Editor.Project.file("max/keyed_default_50.max"))) << keyed.toStdString();
	ASSERT_TRUE(QFile::copy(street, f.Editor.Project.file("max/street.max"))) << street.toStdString();
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		EXPECT_TRUE(ok(client, "doc.open", json("{\"path\": \"max/keyed_default_50.max\", \"timeout_ms\": 60000}"), 70000).get("loaded").getBool());
		CJsonValue scene = ok(client, "app.state").get("scene");
		EXPECT_EQ(scene.get("time").get("ticks").getInt(-1), 8000) << scene.toString();
		EXPECT_EQ(scene.get("time").get("text").getString(), "frame 50") << scene.toString();
		const CJsonValue tab = ok(client, "app.messages");
		uint said = 0;
		for (uint k = 0; k < tab.get("messages").size(); ++k)
		{
			if (tab.get("messages").at(k).get("text").getString()
			    == "The file was saved with the time slider at frame 50: the view, the samples and every export show and write the scene at that "
			       "time, as it was on screen when the file was saved. A build that runs the export plugin from a script opens the "
			       "file at frame 0 and exports the scene there: save the file with the time slider at frame 0 for its exports to be these. "
			       "View > Show Frame 0 shows the scene at frame 0 instead, as the export tools read it with --frame 0.")
				++said;
		}
		EXPECT_EQ(said, 1u) << tab.toString();

		ok(client, "doc.close");
		EXPECT_TRUE(ok(client, "doc.open", json("{\"path\": \"max/street.max\", \"timeout_ms\": 60000}"), 70000).get("loaded").getBool());
		scene = ok(client, "app.state").get("scene");
		EXPECT_EQ(scene.get("time").get("ticks").getInt(-1), 0) << scene.toString();
		EXPECT_EQ(scene.get("time").get("text").getString(), "frame 0") << scene.toString();
		const CJsonValue streetTab = ok(client, "app.messages");
		for (uint k = 0; k < streetTab.get("messages").size(); ++k)
			EXPECT_EQ(streetTab.get("messages").at(k).get("text").getString().find("time slider"), std::string::npos) << streetTab.toString();
	});
}

// The same file shown at frame 0 (View > Show Frame 0): the state of the scene says the frame shown and the frame it was
// saved at, the Messages tab says it, the export plan runs the tools that read the scene at a time with --frame 0, and it is
// shown at the frame it was saved at again; a file saved at frame 0 refuses it
TEST(MtledCtrl, AMaxFileShownAtFrame0)
{
	CCtrlFixture f;
	const QString keyed = QString::fromUtf8(MTLED_REPO_SOURCE) + "nel/tools/3d/pipeline_max/test_scene/keyed_default_50.max";
	const QString street = QString::fromUtf8(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";
	QDir().mkpath(f.Editor.Project.file("max"));
	ASSERT_TRUE(QFile::copy(keyed, f.Editor.Project.file("max/keyed_default_50.max"))) << keyed.toStdString();
	ASSERT_TRUE(QFile::copy(street, f.Editor.Project.file("max/street.max"))) << street.toStdString();
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		EXPECT_TRUE(ok(client, "doc.open", json("{\"path\": \"max/keyed_default_50.max\", \"timeout_ms\": 60000}"), 70000).get("loaded").getBool());
		CJsonValue time = ok(client, "app.state").get("scene").get("time");
		EXPECT_FALSE(time.get("at_frame_0").getBool(true)) << time.toString();
		EXPECT_TRUE(time.get("can_show_frame_0").getBool(false)) << time.toString();
		EXPECT_EQ(time.get("shown_text").getString(), "frame 50") << time.toString();

		const CJsonValue shown = ok(client, "doc.show_frame_0", json("{\"on\": true, \"timeout_ms\": 60000}"), 70000);
		EXPECT_TRUE(shown.get("at_frame_0").getBool(false)) << shown.toString();
		time = ok(client, "app.state").get("scene").get("time");
		EXPECT_TRUE(time.get("at_frame_0").getBool(false)) << time.toString();
		EXPECT_EQ(time.get("ticks").getInt(-1), 8000) << time.toString();
		EXPECT_EQ(time.get("text").getString(), "frame 50") << time.toString();
		EXPECT_EQ(time.get("shown_ticks").getInt(-1), 0) << time.toString();
		EXPECT_EQ(time.get("shown_text").getString(), "frame 0") << time.toString();
		const CJsonValue tab = ok(client, "app.messages");
		uint said = 0;
		for (uint k = 0; k < tab.get("messages").size(); ++k)
		{
			if (tab.get("messages").at(k).get("text").getString()
			    == "The file was saved with the time slider at frame 50, and is shown at frame 0 (View > Show Frame 0): the view, the samples and "
			       "every export show and write the scene at frame 0, as a build that runs the export plugin from a script exports it, and the "
			       "export tools run with --frame 0. The keys of its animated numbers are not edited here: the file stores their values at "
			       "frame 50, which an edit of the keys would leave as they were.")
				++said;
		}
		EXPECT_EQ(said, 1u) << tab.toString();
		// the tools that read the scene at a time run with --frame 0, the animation and the skeleton weight template without
		const CJsonValue plan = ok(client, "doc.export_plan");
		const CJsonValue steps = plan.get("steps");
		uint withFrame = 0;
		for (uint k = 0; k < steps.size(); ++k)
		{
			const std::string tool = steps.at(k).get("tool").getString();
			const std::string arguments = steps.at(k).get("arguments").toString();
			const bool given = arguments.find("\"--frame\",\"0\"") != std::string::npos || arguments.find("\"--frame\", \"0\"") != std::string::npos;
			if (tool == "pipeline_max_export_anim" || tool == "pipeline_max_export_swt")
				EXPECT_FALSE(given) << tool << " " << arguments;
			else if (tool == "pipeline_max_export_shape")
				EXPECT_TRUE(given) << tool << " " << arguments;
			withFrame += given ? 1 : 0;
		}
		EXPECT_GT(withFrame, 0u) << plan.toString();

		const CJsonValue back = ok(client, "doc.show_frame_0", json("{\"on\": false, \"timeout_ms\": 60000}"), 70000);
		EXPECT_FALSE(back.get("at_frame_0").getBool(true)) << back.toString();
		time = ok(client, "app.state").get("scene").get("time");
		EXPECT_FALSE(time.get("at_frame_0").getBool(true)) << time.toString();
		EXPECT_EQ(time.get("shown_text").getString(), "frame 50") << time.toString();

		ok(client, "doc.close");
		EXPECT_TRUE(ok(client, "doc.open", json("{\"path\": \"max/street.max\", \"timeout_ms\": 60000}"), 70000).get("loaded").getBool());
		time = ok(client, "app.state").get("scene").get("time");
		EXPECT_FALSE(time.get("can_show_frame_0").getBool(true)) << time.toString();
		const std::string why = refused(client, "doc.show_frame_0", json("{\"on\": true}"));
		EXPECT_NE(why.find("The file was saved with the time slider at frame 0, where the scene is shown already."), std::string::npos) << why;
	});
}
#endif
