/**
 * \file ut_mtled_ctrl_ui.it.cpp
 * \brief The ui methods of the control endpoint on the editor in the test process: the widget tree,
 * the controls of the Material panel, pictures of the window, of a panel and of a sample, and input at
 * the level of the widgets (clicks, typing, spinner drags, drop-down items, rollouts, menu actions,
 * the Colour Selector, the Select Texture dialog, a context menu), with the rule that a modal dialog
 * takes the input and the file manager that is not started.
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

#include <chrono>
#include <map>
#include <thread>

#include <QColor>
#include <QFileInfo>
#include <QImage>

#include "ctrl_test_support.h"

#include <nel/misc/json.h>

#include <gtest/gtest.h>

using NLMISC::CJsonValue;

namespace {

CJsonValue ok(CCtrlTestClient &client, const std::string &method, const CJsonValue &args = CJsonValue(), int timeoutMs = 60000)
{
	const SCtrlAnswer answer = client.call(method, args, timeoutMs);
	EXPECT_TRUE(answer.Ok) << method << " " << args.toString() << ": " << answer.Error;
	return answer.Result;
}

std::string refused(CCtrlTestClient &client, const std::string &method, const CJsonValue &args = CJsonValue())
{
	const SCtrlAnswer answer = client.call(method, args);
	EXPECT_FALSE(answer.Ok) << method << " " << args.toString() << " was not refused: " << answer.Result.toString();
	return answer.Error;
}

QImage picture(CCtrlTestClient &client, const std::string &method, const CJsonValue &args = CJsonValue())
{
	const SCtrlAnswer answer = client.call(method, args);
	EXPECT_TRUE(answer.Ok) << method << ": " << answer.Error;
	if (!answer.Ok || answer.Data.empty())
		return QImage();
	return decodeImage(answer.Data[0].second);
}

/// A list of one text
CJsonValue one(const std::string &text)
{
	CJsonValue list = CJsonValue::array();
	list.push(CJsonValue(text));
	return list;
}

CJsonValue value(CCtrlTestClient &client, const std::string &key)
{
	return ok(client, "material.get", CJsonValue::object().set("keys", one(key)).set("details", false)).get("params").at(0).get("value");
}

/// A node of ui.tree with a member of a value, depth first
const CJsonValue *findNode(const CJsonValue &node, const std::string &member, const std::string &wanted)
{
	if (node.get(member).isString() && node.get(member).getString() == wanted)
		return &node;
	const CJsonValue &children = node.get("children");
	for (uint i = 0; i < children.size(); ++i)
	{
		if (const CJsonValue *found = findNode(children.at(i), member, wanted))
			return found;
	}
	return nullptr;
}

const CJsonValue *dialogOfKind(const CJsonValue &dialogs, const std::string &kind)
{
	for (uint i = 0; i < dialogs.get("dialogs").size(); ++i)
	{
		if (dialogs.get("dialogs").at(i).get("kind").getString() == kind)
			return &dialogs.get("dialogs").at(i);
	}
	return nullptr;
}

/// The editor with the crate, its Wood material in the Material panel
void openCrate(CCtrlTestClient &client)
{
	ok(client, "doc.open", json("{\"path\": \"models/crate.obj\"}"), 70000);
	ok(client, "material.select", json("{\"name\": \"Wood\"}"));
}

} // namespace

TEST(MtledCtrlUi, TreePicturesAndControls)
{
	CCtrlFixture f;
	f.Editor.Project.writeObjModel("models/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		openCrate(client);
		const CJsonValue top = ok(client, "ui.tree", json("{\"depth\": 1}"));
		EXPECT_EQ(top.get("tree").get("id").getString(), "mainWindow");
		const CJsonValue panel = ok(client, "ui.tree", json("{\"root\": \"materialPanel\", \"depth\": 40, \"max\": 5000}"));
		EXPECT_FALSE(panel.get("truncated").getBool());
		const CJsonValue *diffuse = findNode(panel.get("tree"), "param", "cDiffuse");
		ASSERT_TRUE(diffuse != nullptr);
		EXPECT_EQ(diffuse->get("class").getString(), "NLMTLUI::CColorSwatch");
		// the id of a node finds it again
		const CJsonValue again = ok(client, "ui.tree", CJsonValue::object().set("root", diffuse->get("id")).set("depth", 0));
		EXPECT_EQ(again.get("tree").get("param").getString(), "cDiffuse");
		// the budget holds whatever the depth
		const CJsonValue cut = ok(client, "ui.tree", json("{\"depth\": 40, \"max\": 5}"));
		EXPECT_TRUE(cut.get("truncated").getBool());

		const CJsonValue controls = ok(client, "ui.panel_controls");
		bool twoSided = false;
		for (uint i = 0; i < controls.get("controls").size(); ++i)
		{
			const CJsonValue &c = controls.get("controls").at(i);
			if (c.get("param").getString() == "bTwoSided")
			{
				twoSided = true;
				EXPECT_EQ(c.get("rollout").getString(), "NeL Basic Parameters");
				EXPECT_FALSE(c.get("text").getString().empty());
			}
		}
		EXPECT_TRUE(twoSided);
		EXPECT_EQ(controls.get("title").getString().find("Wood") != std::string::npos, true) << controls.get("title").toString();

		const CJsonValue state = ok(client, "app.window_size", json("{\"width\": 1100, \"height\": 700}"));
		EXPECT_EQ(state.get("width").getInt(0), 1100);
		const QImage window = picture(client, "ui.grab");
		ASSERT_FALSE(window.isNull());
		EXPECT_EQ(window.width(), 1100);
		EXPECT_EQ(window.height(), 700);
		const QImage materialPanel = picture(client, "ui.grab", json("{\"name\": \"materialPanel\"}"));
		EXPECT_GT(materialPanel.width(), 100);
		EXPECT_LT(materialPanel.width(), window.width());
		// the view's place holds its frame in the picture of the window
		const QImage view = picture(client, "view.screenshot");
		EXPECT_GT(foregroundPixels(view, QColor(view.pixel(0, 0))), 100);
		const QImage sample = picture(client, "ui.sample", json("{\"name\": \"Wood\", \"size\": 64}"));
		EXPECT_EQ(sample.width(), 64);
		EXPECT_EQ(sample.height(), 64);
		ok(client, "material.set", json("{\"values\": {\"cDiffuse\": [0, 0, 1]}}"));
		EXPECT_GT(differingPixels(window, picture(client, "ui.grab")), 50);
		EXPECT_EQ(ok(client, "ui.dialogs").get("dialogs").size(), 0u);
		ok(client, "doc.undo");
	});
}

// The Lights tab through the endpoint: its controls by the names they have, a control of a closed rollout refused with the reason until
// ui.rollout opens it for the run, and what the title bars say (remark)
TEST(MtledCtrlUi, TheRolloutsOfTheLightsTab)
{
	CCtrlFixture f;
	f.Editor.Project.writeLitGltfModel("models/lamps.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		ok(client, "doc.open", json("{\"path\": \"models/lamps.gltf\"}"), 70000);
		ok(client, "view.lighting", json("{\"reset\": true, \"lightmaps\": false}"));
		ok(client, "ui.action", json("{\"action\": \"View/Lighting/Lights Panel\"}"));
		// a switch and a field, as a user does; view.lighting says the same lights
		ok(client, "ui.click", json("{\"name\": \"light_scene.sun\"}"));
		ok(client, "ui.spinner_drag", json("{\"name\": \"light_scene.sun_azimuth\", \"pixels\": 10}"));
		const CJsonValue lights = ok(client, "view.state").get("lighting").get("lights");
		bool found = false;
		for (uint i = 0; i < lights.size(); ++i)
		{
			if (lights.at(i).get("id").getString() != "scene.sun")
				continue;
			found = true;
			EXPECT_TRUE(lights.at(i).get("enabled").getBool()) << lights.at(i).toString();
			EXPECT_GT(lights.at(i).get("azimuth").getNumber(), 190.0) << lights.at(i).toString();
		}
		EXPECT_TRUE(found);
		// the rollouts in the tree, with what their title bars say
		const std::string tree = ok(client, "ui.tree", json("{\"root\": \"lightingPanel\", \"depth\": 12, \"max\": 2000}")).toString();
		for (const char *part : { "\"Sun: Scene Sun\"", "\"View Lights\"", "\"2 of 3 on\"", "\"1 of 3 on\"", "\"2 of 2 on\"", "lightingPreset", "lightingLightmaps", "lightSet_view", "light_view.camera_radius_end",
		         "light_file.0_details" })
			EXPECT_NE(tree.find(part), std::string::npos) << part << ": " << tree.substr(0, 3000);
		// closed, for this run: its controls are not reached, and the reason says so
		EXPECT_FALSE(ok(client, "ui.rollout", json("{\"panel\": \"lights\", \"title\": \"Scene Lights\", \"open\": false}")).get("open").getBool());
		EXPECT_FALSE(refused(client, "ui.click", json("{\"name\": \"light_scene.fill\"}")).empty());
		EXPECT_TRUE(ok(client, "ui.rollout", json("{\"panel\": \"lights\", \"title\": \"Scene Lights\"}")).get("open").getBool());
		ok(client, "ui.click", json("{\"name\": \"light_scene.fill\"}"));
		// ... or by its title bar, which the next start remembers
		ok(client, "ui.click", json("{\"panel\": \"lights\", \"rollout\": \"Scene Lights\"}"));
		const CJsonValue closed = ok(client, "ui.tree", json("{\"root\": \"lightsRollout:3\", \"depth\": 0}")).get("tree");
		EXPECT_EQ(closed.get("title").getString(), "Scene Lights") << closed.toString();
		EXPECT_FALSE(closed.get("open").getBool()) << closed.toString();
		ok(client, "ui.click", json("{\"panel\": \"lights\", \"rollout\": \"Scene Lights\"}"));
		// a title of another panel is none of this one
		const std::string wrong = refused(client, "ui.rollout", json("{\"panel\": \"lights\", \"title\": \"NeL Textures\"}"));
		EXPECT_NE(wrong.find("in the Lights panel; its rollouts are: Lighting, Lightmaps, View Lights, Scene Lights, File Lights"), std::string::npos) << wrong;
		ok(client, "view.lighting", json("{\"reset\": true}"));
	});
}

TEST(MtledCtrlUi, ControlsByInput)
{
	CCtrlFixture f;
	f.Editor.Project.writeObjModel("models/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		openCrate(client);
		// a check box, clicked
		EXPECT_FALSE(value(client, "bTwoSided").getBool());
		const CJsonValue clicked = ok(client, "ui.click", json("{\"param\": \"bTwoSided\"}"));
		EXPECT_TRUE(value(client, "bTwoSided").getBool()) << clicked.toString();
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(0), 1);

		// a spinner, typed into: the panel shows percent, the material stores a fraction
		ok(client, "ui.type", json("{\"param\": \"pOpacity\", \"text\": \"40\"}"));
		EXPECT_NEAR(value(client, "pOpacity").getNumber(), 0.4, 1e-4);
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(0), 2);
		// and dragged, one undo step for the gesture
		ok(client, "ui.spinner_drag", json("{\"param\": \"pOpacity\", \"pixels\": 10}"));
		const double dragged = value(client, "pOpacity").getNumber();
		EXPECT_GT(dragged, 0.4 + 1e-4);
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(0), 3);

		// a drop-down item, through its open list
		const CJsonValue shaderItems = ok(client, "material.get", json("{\"keys\": [\"iShaderType\"]}")).get("params").at(0).get("items");
		ASSERT_GT(shaderItems.size(), 3u);
		EXPECT_TRUE(refused(client, "ui.choose", CJsonValue::object().set("param", "iShaderType").set("item", shaderItems.at(2))).find("closed rollout 'NeL Material'")
		    != std::string::npos);
		ok(client, "ui.rollout", json("{\"title\": \"NeL Material\"}"));
		const CJsonValue chosen = ok(client, "ui.choose", CJsonValue::object().set("param", "iShaderType").set("item", shaderItems.at(2)));
		EXPECT_EQ(value(client, "iShaderType").getInt(0), 3) << chosen.toString();

		// a rollout, then a control in it; a control of a closed rollout is refused with the reason
		const CJsonValue controls = ok(client, "ui.panel_controls");
		std::string hidden;
		std::string disabled;
		for (uint i = 0; i < controls.get("controls").size(); ++i)
		{
			const CJsonValue &c = controls.get("controls").at(i);
			if (hidden.empty() && c.get("rollout").getString() == "NeL Slot 1" && !c.get("shown").getBool())
				hidden = c.get("param").getString();
			if (disabled.empty() && c.get("shown").getBool() && c.has("enabled") && !c.get("enabled").getBool())
				disabled = c.get("param").getString();
		}
		ASSERT_FALSE(hidden.empty()) << controls.toString().substr(0, 600);
		EXPECT_TRUE(refused(client, "ui.click", CJsonValue::object().set("param", hidden)).find("closed rollout 'NeL Slot 1'") != std::string::npos);
		EXPECT_TRUE(ok(client, "ui.rollout", json("{\"title\": \"NeL Slot 1\", \"open\": true}")).get("open").getBool());
		const CJsonValue shown = ok(client, "ui.panel_controls", json("{\"shown_only\": true}"));
		bool nowShown = false;
		for (uint i = 0; i < shown.get("controls").size(); ++i)
			nowShown = nowShown || shown.get("controls").at(i).get("param").getString() == hidden;
		EXPECT_TRUE(nowShown);
		ok(client, "ui.rollout", json("{\"title\": \"NeL Slot 1\", \"open\": false}"));
		if (!disabled.empty())
			EXPECT_TRUE(refused(client, "ui.click", CJsonValue::object().set("param", disabled)).find("is disabled") != std::string::npos);

		// menu entries, as their clicks
		ok(client, "ui.action", json("{\"action\": \"Frame All\"}"));
		const CJsonValue undone = ok(client, "ui.action", json("{\"action\": \"Edit/Undo\"}"));
		EXPECT_EQ(ok(client, "doc.undo_stack").get("index").getInt(0), 3) << undone.toString();
		EXPECT_TRUE(refused(client, "ui.action", json("{\"action\": \"File/Nothing\"}")).find("no menu entry") != std::string::npos);
		const CJsonValue light = ok(client, "ui.action", json("{\"action\": \"View/Lighting/View Lights/Key\", \"checked\": false}"));
		EXPECT_FALSE(light.get("checked").getBool());
		EXPECT_EQ(ok(client, "view.state").get("lighting").get("sets").get("view").getString(), "partial");
		ok(client, "ui.action", json("{\"action\": \"View/Lighting/View Lights/Key\", \"checked\": true}"));

		// a key in the view: Z frames
		ok(client, "view.orbit", json("{\"dx\": 120}"));
		ok(client, "ui.key", json("{\"name\": \"viewport\", \"key\": \"Z\"}"));

		// the Material panel has no Save button any more: File > Save saves the scene
		EXPECT_TRUE(refused(client, "ui.click", json("{\"name\": \"saveButton\"}")).find("no widget named 'saveButton'") != std::string::npos);
		ok(client, "ui.action", json("{\"action\": \"File/Save\"}"));
		const std::string sidecar = ok(client, "doc.capabilities").get("sidecar").getString();
		ASSERT_FALSE(sidecar.empty());
		EXPECT_TRUE(QFileInfo::exists(f.Editor.Project.file(QString::fromStdString(sidecar))));
		EXPECT_FALSE(ok(client, "app.state").get("scene").get("dirty").getBool());
	});
}

TEST(MtledCtrlUi, ColourSelectorAndSelectTexture)
{
	CCtrlFixture f;
	f.Editor.Project.writeObjModel("models/crate.obj");
	f.Editor.Project.writeTexture("textures/stone.png", QColor(90, 90, 90), QColor(140, 140, 140));
	// a texture with an alpha channel beside it
	QImage glass(16, 16, QImage::Format_ARGB32);
	glass.fill(QColor(40, 120, 220, 100));
	ASSERT_TRUE(glass.save(f.Editor.Project.file("textures/glass.png"), "PNG"));
	// and a grey one, which NeL loads as an alpha texture
	QImage mask(16, 16, QImage::Format_Grayscale8);
	mask.fill(QColor(200, 200, 200));
	ASSERT_TRUE(mask.save(f.Editor.Project.file("textures/mask.png"), "PNG"));
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.run([&](CCtrlTestClient &client) {
		openCrate(client);

		// the Colour Selector is modeless: the material follows while it is open, closing it leaves one step
		const sint64 before = ok(client, "doc.undo_stack").get("count").getInt(0);
		ok(client, "ui.click", json("{\"param\": \"cDiffuse\"}"));
		const CJsonValue dialogs = ok(client, "ui.dialogs");
		ASSERT_TRUE(dialogOfKind(dialogs, "color_selector") != nullptr) << dialogs.toString();
		EXPECT_FALSE(dialogOfKind(dialogs, "color_selector")->get("modal").getBool());
		const CJsonValue selector = ok(client, "ui.color_dialog");
		EXPECT_FALSE(selector.get("swatch").getString().empty()) << selector.toString();
		const CJsonValue typed = ok(client, "ui.color_dialog_do", json("{\"action\": \"rgb\", \"value\": [0, 255, 0]}"));
		EXPECT_EQ(typed.get("selector").get("color").toString(), "[0,255,0]") << typed.toString();
		const CJsonValue live = value(client, "cDiffuse");
		EXPECT_NEAR(live.at(1).getNumber(), 1.0, 1e-3) << live.toString();
		EXPECT_NEAR(live.at(0).getNumber(), 0.0, 1e-3);
		const CJsonValue closed = ok(client, "ui.color_dialog_do", json("{\"action\": \"close\"}"));
		EXPECT_FALSE(closed.get("dialog_open").getBool());
		EXPECT_EQ(ok(client, "doc.undo_stack").get("count").getInt(0), before + 1);
		EXPECT_TRUE(refused(client, "ui.color_dialog").find("not open") != std::string::npos);

		// the Select Texture dialog is modal: the call answers when it opened, the window behind it takes no input
		ok(client, "ui.rollout", json("{\"title\": \"NeL Textures\"}"));
		const CJsonValue opened = ok(client, "ui.click", json("{\"param\": \"tTexture_1\"}"));
		EXPECT_TRUE(opened.has("dialog")) << opened.toString();
		EXPECT_EQ(ok(client, "ctrl.state").get("state").getString(), "dialog");
		const std::string held = refused(client, "material.set", json("{\"values\": {\"bTwoSided\": true}}"));
		EXPECT_TRUE(held.find("takes the input") != std::string::npos) << held;
		EXPECT_TRUE(refused(client, "ui.click", json("{\"param\": \"bTwoSided\"}")).find("is behind it") != std::string::npos);
		const CJsonValue texture = ok(client, "ui.texture_dialog");
		int row = -1;
		for (uint i = 0; i < texture.get("folders").size(); ++i)
		{
			if (texture.get("folders").at(i).get("text").getString().find("textures") != std::string::npos && row < 0)
				row = (int)i;
		}
		ASSERT_GE(row, 0) << texture.toString();
		ok(client, "ui.texture_dialog_do", CJsonValue::object().set("action", "folder").set("row", row));
		const CJsonValue listed = ok(client, "ui.texture_dialog");
		EXPECT_EQ(listed.get("directory").getString(), "textures") << listed.toString();
		// Split RGB and Alpha: off, on through a click on it, said by an event and kept by the settings, off again
		EXPECT_FALSE(listed.get("split_channels").getBool()) << listed.toString();
		const CJsonValue mark = ok(client, "ctrl.events", json("{\"last\": 1}"));
		const CJsonValue split = ok(client, "ui.texture_dialog_do", json("{\"action\": \"split_channels\", \"checked\": true}"));
		EXPECT_TRUE(split.get("split_channels").getBool()) << split.toString();
		EXPECT_TRUE(split.get("dialog_open").getBool());
		const CJsonValue said = ok(client, "ctrl.events", CJsonValue::object().set("kinds", one("split_channels_changed")).set("from_idx", mark.get("next_idx")).set("wait_ms", 5000));
		ASSERT_EQ(said.get("events").size(), 1u) << said.toString();
		EXPECT_TRUE(said.get("events").at(0).get("data").get("split_channels").getBool()) << said.toString();
		EXPECT_TRUE(ok(client, "ui.texture_dialog").get("split_channels").getBool());
		EXPECT_TRUE(ok(client, "app.settings").get("texture_dialog_split_channels").getBool());
		// asked as it is: no click
		EXPECT_TRUE(ok(client, "ui.texture_dialog_do", json("{\"action\": \"split_channels\", \"checked\": true}")).get("split_channels").getBool());
		// once its thumbnail is made, a file says whether it has an alpha channel and color channels: an RGB PNG has no
		// alpha, an RGBA one has both, a grey one is an alpha channel without color
		std::map<std::string, CJsonValue> made;
		for (int attempt = 0; attempt < 100 && made.size() < 3; ++attempt)
		{
			made.clear();
			const CJsonValue files = ok(client, "ui.texture_dialog").get("files");
			for (uint i = 0; i < files.size(); ++i)
				if (files.at(i).has("alpha"))
					made[files.at(i).get("name").getString()] = files.at(i);
			if (made.size() < 3)
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
		ASSERT_EQ(made.size(), 3u) << ok(client, "ui.texture_dialog").toString();
		EXPECT_FALSE(made["stone.png"].get("alpha").getBool()) << made["stone.png"].toString();
		EXPECT_TRUE(made["stone.png"].get("color").getBool());
		EXPECT_TRUE(made["glass.png"].get("alpha").getBool()) << made["glass.png"].toString();
		EXPECT_TRUE(made["glass.png"].get("color").getBool());
		EXPECT_TRUE(made["mask.png"].get("alpha").getBool()) << made["mask.png"].toString();
		EXPECT_FALSE(made["mask.png"].get("color").getBool());
		EXPECT_FALSE(ok(client, "ui.texture_dialog_do", json("{\"action\": \"split_channels\", \"checked\": false}")).get("split_channels").getBool());
		EXPECT_FALSE(ok(client, "app.settings").get("texture_dialog_split_channels").getBool());
		const CJsonValue selected = ok(client, "ui.texture_dialog_do", json("{\"action\": \"file\", \"file\": \"stone.png\"}"));
		EXPECT_EQ(selected.get("selected").getString(), "stone.png") << selected.toString();
		// a double click chooses it and closes the dialog
		const CJsonValue accepted = ok(client, "ui.texture_dialog_do", json("{\"action\": \"open_file\", \"file\": \"stone.png\"}"));
		EXPECT_FALSE(accepted.get("dialog_open").getBool()) << accepted.toString();
		EXPECT_NE(ok(client, "ctrl.state").get("state").getString(), "dialog");
		const CJsonValue slot = ok(client, "material.get", json("{\"details\": false}")).get("slots").at(0);
		EXPECT_EQ(slot.get("file").get("resolved").getString(), "textures/stone.png") << slot.toString();

		// opened again and cancelled: nothing changes
		ok(client, "ui.click", json("{\"param\": \"tTexture_1\"}"));
		ok(client, "ui.texture_dialog_do", json("{\"action\": \"cancel\"}"));
		EXPECT_EQ(ok(client, "material.get", json("{\"details\": false}")).get("slots").at(0).get("file").get("resolved").getString(), "textures/stone.png");

		// the file manager is a program outside the window: its entry of the context menu starts nothing
		const CJsonValue menu = ok(client, "ui.click", json("{\"param\": \"tTexture_1\", \"button\": \"right\"}"));
		EXPECT_TRUE(menu.has("popup")) << menu.toString();
		const CJsonValue open = ok(client, "ui.dialogs");
		ASSERT_TRUE(dialogOfKind(open, "menu") != nullptr) << open.toString();
		const CJsonValue from = ok(client, "ctrl.events", json("{\"last\": 1}"));
		ok(client, "ui.menu", json("{\"item\": \"Show in Folder\"}"));
		const CJsonValue notStarted = ok(client, "ctrl.events",
		    CJsonValue::object().set("kinds", one("program_not_started")).set("from_idx", from.get("next_idx")).set("wait_ms", 5000));
		EXPECT_EQ(notStarted.get("events").size(), 1u) << notStarted.toString();
		EXPECT_EQ(ok(client, "ui.dialogs").get("dialogs").size(), 0u);
	});
}
