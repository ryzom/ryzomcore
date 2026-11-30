/**
 * \file ut_mtled_review_guide.it.cpp
 * \brief The pictures of the artists' guide: panels and dialogs of the real window on the offscreen
 * platform, on files of the graphics checkout (NEL_GRAPHICS_DIR) and generated models, written to
 * review_guide/ of the build tree.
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

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QPainter>
#include <QTimer>
#include <QTreeWidget>

#include "integration_support.h"
#include "test_events.h"
#include "ui/lighting_controller.h"
#include "ui/lighting_panel.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/session_controller.h"
#include "viewport/lightmap_preview.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/map_button.h"
#include "widgets/rollout.h"
#include "widgets/texture_browser.h"
#include "widgets/texture_select_dialog.h"

#include "doc/document.h"
#include "doc/material_node.h"
#include "doc/workspace.h"

#include <nel/3d/shape.h>
#include <nel/misc/aabbox.h>

#include <gtest/gtest.h>

using namespace NLMTL;

namespace {

/// The workshop of the construction project: a building with lights of its own, exported by a project of the workspace
const char *s_Workshop = "stuff/generique/decors/constructions/gen_bt_atelier.max";
/// A building of a continent: its project names the folder of its constructions with the name of the continent
/// ("stuff/" + ContinentName + "/decors/constructions")
const char *s_ContinentBuilding = "stuff/fyros/decors/constructions/fy_cn_sheriff.max";

QString guideDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_GUIDE_OUTPUT);
	QDir().mkpath(dir);
	return dir;
}

void save(const QImage &image, const QString &name)
{
	EXPECT_FALSE(image.isNull()) << name.toStdString();
	EXPECT_TRUE(image.save(guideDir() + "/" + name, "PNG")) << name.toStdString();
}

QWidget *materialFrame(CEditorFixture &f)
{
	return f.window()->findChild<QWidget *>("materialPanel");
}

/// Opens only the rollouts with these titles.
void openRollouts(CEditorFixture &f, const QStringList &titles)
{
	NLMTLUI::CRolloutStack *stack = f.window()->materialPanel()->rolloutStack();
	for (int i = 0; i < stack->count(); ++i)
		stack->rolloutAt(i)->setOpen(titles.contains(stack->rolloutAt(i)->title()));
}

/// The first editable NeL Material of the shown model with a bitmap in its first slot.
TMaterialId texturedMaterial(CEditorFixture &f)
{
	NLMTLDOC::CDocument *doc = f.document();
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		if (node->kind() == NLMTLDOC::NodeNel && node->params().Slots[0].Kind == TexMapBitmap)
			return id;
	}
	return 0;
}

/// A modal dialog the next exec() shows: once it is shown and the condition holds (or after a while), the observer
/// looks at it, then it is grabbed and closed.
void grabNextModal(const QString &name, const std::function<bool(QDialog *)> &ready, int timeoutMs)
{
	QTimer *timer = new QTimer();
	QElapsedTimer *clock = new QElapsedTimer();
	clock->start();
	timer->setInterval(50);
	QObject::connect(timer, &QTimer::timeout, [timer, clock, name, ready, timeoutMs]() {
		QDialog *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
		if (!dialog || (!ready(dialog) && clock->elapsed() < timeoutMs))
		{
			if (clock->elapsed() > timeoutMs + 30000)
			{
				timer->stop();
				timer->deleteLater();
				delete clock;
			}
			return;
		}
		save(dialog->grab().toImage(), name);
		timer->stop();
		timer->deleteLater();
		delete clock;
		dialog->reject();
	});
	timer->start();
}

/// The build workspace of the test root in the scratch project: its directories.py, and every folder it names that
/// is in the graphics checkout made in the scratch graphics folder (empty), so that the dialog marks the same ones
/// missing as on the real project.
bool copyWorkspace(CEditorFixture &f, QString &error)
{
	const QString graphics = corpusGraphics();
	const QString root = QFileInfo(graphics).absolutePath();
	const QString workspace = NLMTLDOC::workspaceFolderOfRoot(root);
	if (!QFileInfo(workspace).isDir())
	{
		error = QString("the project of NEL_GRAPHICS_DIR has no build workspace at '%1'").arg(workspace);
		return false;
	}
	QDirIterator it(workspace, QStringList() << "directories.py", QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext())
	{
		const QString file = it.next();
		const QString relative = QDir(workspace).relativeFilePath(file);
		const QString copy = f.Project.root() + "/leveldesign/workspace/" + relative;
		QDir().mkpath(QFileInfo(copy).absolutePath());
		if (!QFile::copy(file, copy))
		{
			error = QString("'%1' cannot be copied").arg(file);
			return false;
		}
	}
	NLMTLDOC::CWorkspaceFolders real;
	real.setProject(root, graphics, QStringList());
	for (const NLMTLDOC::STextureFolderEntry &entry : real.list(QString()).Entries)
	{
		if (!entry.Missing)
			QDir().mkpath(f.Project.file(entry.Display.left(entry.Display.size() - 1)));
	}
	return true;
}

#define GUIDE_SETUP(f, file)                                                                   \
	if (corpusGraphics().isEmpty())                                                            \
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";        \
	{                                                                                          \
		QString setupError;                                                                    \
		ASSERT_TRUE((f).Project.copyCorpusFile(file, setupError)) << setupError.toStdString(); \
		ASSERT_TRUE((f).start(setupError)) << setupError.toStdString();                        \
		if (!(f).viewReady())                                                                  \
			GTEST_SKIP() << (f).window()->viewport()->problem().toStdString();                 \
		ASSERT_TRUE((f).open(file, setupError)) << setupError.toStdString();                   \
	}

} // namespace

TEST(CUTMtledReviewGuide, workshopPanelsAndDialogs)
{
	CEditorFixture f;
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	{
		QString error;
		ASSERT_TRUE(copyWorkspace(f, error)) << error.toStdString();
	}
	GUIDE_SETUP(f, s_Workshop);
	f.window()->resize(1280, 1000);
	const TMaterialId material = texturedMaterial(f);
	ASSERT_NE(material, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.settle(300);
	NLMTLUI::CMapButton *map = f.rollouts()->mapButton(0);
	ASSERT_TRUE(map && map->isEnabled());

	// the map button's menu, where it opens on a right click
	openRollouts(f, QStringList() << "NeL Textures");
	f.settle(100);
	{
		QWidget *panel = materialFrame(f);
		std::unique_ptr<QMenu> menu(map->createMenu());
		menu->popup(map->mapToGlobal(QPoint(map->width() / 3, map->height() / 2)));
		processEvents();
		ASSERT_TRUE(menu->isVisible());
		// drawn where the right click was: the offscreen screen is smaller than the window, which would push the menu
		// aside
		const QImage menuImage = menu->grab().toImage();
		const QPoint at = map->mapTo(panel, QPoint(map->width() / 3, map->height() / 2));
		QImage picture = panel->grab().toImage();
		{
			QPainter painter(&picture);
			painter.drawImage(at, menuImage);
		}
		save(picture, "map_button_menu.png");
		menu->hide();
	}

	// the placement of a slot, open under its row
	f.rollouts()->setPlacementOpen(0, true);
	f.settle(100);
	save(materialFrame(f)->grab().toImage(), "map_button_placement.png");
	f.rollouts()->setPlacementOpen(0, false);

	// the Color Selector from the Diffuse swatch
	openRollouts(f, QStringList() << "NeL Basic Parameters");
	f.settle(50);
	NLMTLUI::CColorSwatch *diffuse = static_cast<NLMTLUI::CColorSwatch *>(f.rollouts()->control(CParamKey(P_cDiffuse)));
	ASSERT_TRUE(diffuse && diffuse->isEnabled());
	clickAt(diffuse);
	f.settle(100);
	NLMTLUI::CColorSelectorDialog *selector = NLMTLUI::CColorSelectorDialog::shared(f.window());
	ASSERT_TRUE(selector->isVisible());
	save(selector->grab().toImage(), "color_selector.png");
	clickAt(selector->closeButton());
	f.settle(50);

	// the Lighting panel with Lightmaps off: the lights of the view (the Camera light among them), of the scene and of
	// the file
	CLightingController *lighting = f.window()->lighting();
	lighting->reset();
	lighting->setLightmaps(false);
	f.window()->resize(1280, 800);
	f.settle(150);
	f.frame();
	f.window()->showLightingPanel();
	CLightingPopup *popup = f.window()->lightingPopup();
	popup->panel()->refresh();
	f.settle(150);
	save(popup->grab().toImage(), "lighting_panel_lightmaps_off.png");
	popup->hide();

	// the presets on the workshop with the lights of the file on, the view alone, framed on the building (the largest
	// node; the fences and crates around it stay at the edges)
	f.window()->resize(1920, 1080);
	f.settle(150);
	{
		CViewportCore &core = f.window()->viewport()->core();
		NLMISC::CAABBox building;
		float largest = -1.f;
		for (const SPreviewNode &node : f.active()->previewNodes())
		{
			NL3D::IShape *shape = core.shape(node.Id);
			if (!shape)
				continue;
			NLMISC::CAABBox local;
			shape->getAABBox(local);
			const NLMISC::CAABBox world = NLMISC::CAABBox::transformAABBox(node.Matrix, local);
			const NLMISC::CVector size = world.getHalfSize();
			const float volume = size.x * size.y * size.z;
			if (volume > largest)
			{
				largest = volume;
				building = world;
			}
		}
		ASSERT_GT(largest, 0.f);
		// closer than the frame of the whole box: the building fills the picture
		building.setHalfSize(building.getHalfSize() * 0.6f);
		core.frameBox(building);
	}
	const struct
	{
		const char *Name;
		TLightingPreset Preset;
	} presets[] = { { "day", PresetDay }, { "dusk", PresetDusk }, { "night", PresetNight }, { "flat", PresetFlat } };
	for (const auto &preset : presets)
	{
		lighting->reset();
		lighting->applyPreset(preset.Preset);
		f.settle(150);
		save(f.frame(), QString("preset_%1.png").arg(QString::fromLatin1(preset.Name)));
	}
	lighting->reset();
}

TEST(CUTMtledReviewGuide, selectTextureOfAContinentBuilding)
{
	CEditorFixture f;
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	{
		QString error;
		ASSERT_TRUE(copyWorkspace(f, error)) << error.toStdString();
	}
	GUIDE_SETUP(f, s_ContinentBuilding);
	f.window()->resize(1280, 1000);
	const TMaterialId material = texturedMaterial(f);
	ASSERT_NE(material, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.settle(300);
	NLMTLUI::CMapButton *map = f.rollouts()->mapButton(0);
	ASSERT_TRUE(map && map->isEnabled());

	// the Select Texture dialog of the map button, with the groups of the build workspace: the continent's project first
	f.controller()->setTextureChooser(nullptr);
	QString firstGroup;
	QString firstMark;
	QString notes;
	const auto shown = [&firstGroup, &firstMark, &notes](QDialog *dialog) {
		NLMTLUI::CTextureSelectDialog *select = qobject_cast<NLMTLUI::CTextureSelectDialog *>(dialog);
		if (!select)
			return true;
		if (select->folderList()->topLevelItemCount() > 0)
		{
			firstGroup = select->folderList()->topLevelItem(0)->text(0);
			firstMark = select->folderList()->topLevelItem(0)->text(1);
		}
		notes = select->notes().join(" | ");
		const int total = select->browser()->textureModel()->rowCount();
		return select->browser()->textureModel()->loadedCount() >= std::min(total, 12);
	};
	grabNextModal("select_texture_workspace.png", shown, 15000);
	clickAt(map, QPoint(map->width() - 12, map->height() / 2));
	f.settle(50);
	EXPECT_FALSE(f.active()->isDirty()) << "the dialog was cancelled";
	EXPECT_EQ(firstGroup, QString("continents/fyros"));
	EXPECT_EQ(firstMark, QString("this model's project"));
	// every entry of the workspace is understood, and every file is read to its end: the dialog has nothing to say
	EXPECT_TRUE(notes.isEmpty()) << notes.toStdString();
}

TEST(CUTMtledReviewGuide, readOnlyMaterial)
{
	CEditorFixture f;
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(s_Workshop, error)) << error.toStdString();
	// the workshop not checked out: read-only on disk
	const QString path = f.Project.file(s_Workshop);
	const QFile::Permissions writable = QFile::permissions(path);
	struct SWritableAtEnd
	{
		QString Path;
		QFile::Permissions Permissions;
		~SWritableAtEnd() { QFile::setPermissions(Path, Permissions | QFile::WriteOwner | QFile::WriteUser); }
	} atEnd { path, writable };
	ASSERT_TRUE(QFile::setPermissions(path, QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther));
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(s_Workshop, error)) << error.toStdString();
	f.window()->resize(1280, 1000);
	const TMaterialId material = texturedMaterial(f);
	ASSERT_NE(material, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	openRollouts(f, QStringList() << "NeL Basic Parameters" << "NeL Textures");
	f.settle(300);
	EXPECT_FALSE(f.target()->readOnlyReason().isEmpty());
	save(materialFrame(f)->grab().toImage(), "read_only_material.png");

	// checked out: the bar of the Material panel offers Reload
	ASSERT_TRUE(QFile::setPermissions(path, writable | QFile::WriteOwner | QFile::WriteUser));
	emit f.window()->windowActivated();
	f.settle(100);
	EXPECT_TRUE(f.window()->materialPanel()->isDiskBarVisible());
	save(materialFrame(f)->grab().toImage(), "writable_again_bar.png");
}

TEST(CUTMtledReviewGuide, multiBitmapRollout)
{
	CEditorFixture f;
	GUIDE_SETUP(f, NLMTLCORPUS::MultiBitmap);
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId material = 0;
	uint slot = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		for (uint s = 0; s < NumTextureSlots && material == 0; ++s)
		{
			if (node->kind() == NLMTLDOC::NodeNel && node->params().Slots[s].Kind == TexMapMultiBitmap)
			{
				material = id;
				slot = s;
			}
		}
	}
	ASSERT_NE(material, 0u) << "the plant has a multi bitmap";
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.rollouts()->setMultiBitmapSlot((int)slot);
	openRollouts(f, QStringList() << "NeL Textures" << CMaterialRollouts::MultiBitmapTitle);
	f.window()->resize(1280, 1000);
	f.settle(200);
	save(materialFrame(f)->grab().toImage(), "multi_bitmap_rollout.png");
}

TEST(CUTMtledReviewGuide, generatedModels)
{
	CEditorFixture f;
	f.Project.writeGltfModel("props/pair.gltf");
	f.Project.writeObjModel("props/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	f.window()->resize(1280, 1000);

	// a glTF model: the NeL data selector and its note, after a switch to the file
	ASSERT_TRUE(f.open("props/pair.gltf", error)) << error.toStdString();
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Red")));
	openRollouts(f, QStringList() << "NeL Basic Parameters");
	f.settle(200);
	QString storageError;
	ASSERT_TRUE(f.active()->setStorageInFile(true, storageError)) << storageError.toStdString();
	f.settle(100);
	EXPECT_TRUE(f.window()->materialPanel()->storageNote()->isVisible());
	save(materialFrame(f)->grab().toImage(), "nel_data_selector_gltf.png");

	// a model changed on disk with edits made here: Reload and Overwrite
	ASSERT_TRUE(f.open("props/crate.obj", error)) << error.toStdString();
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	openRollouts(f, QStringList() << "NeL Basic Parameters");
	f.settle(200);
	f.target()->requestEdit(CParamKey(P_pSelfIllumAmount), CParamValue::fromFloat(0.4f), SInteraction::single());
	{
		QFile file(f.Project.file("props/crate.obj"));
		ASSERT_TRUE(file.open(QIODevice::Append));
		file.write("# changed by another program\n");
	}
	emit f.window()->windowActivated();
	f.settle(100);
	EXPECT_TRUE(f.window()->materialPanel()->isDiskBarVisible());
	EXPECT_TRUE(f.window()->materialPanel()->overwriteButton()->isEnabled());
	save(materialFrame(f)->grab().toImage(), "disk_changed_bar.png");
}
