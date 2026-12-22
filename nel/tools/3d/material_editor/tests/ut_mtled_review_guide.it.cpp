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

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QPainter>
#include <QStatusBar>
#include <QTimer>
#include <QTreeView>
#include <QTreeWidget>

#include <memory>

#include "integration_support.h"
#include "test_events.h"
#include "ui/lighting_controller.h"
#include "ui/lighting_panel.h"
#include "ui/main_window.h"
#include "widgets/tabbed_panel.h"
#include "ui/material_list_model.h"
#include "ui/material_panel.h"
#include "ui/notice_bar.h"
#include "ui/materials_panel.h"
#include "ui/sample_cache.h"
#include "ui/scene_panel.h"
#include "ui/scene_tree_model.h"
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
	f.window()->lightingPanel()->refresh();
	f.settle(150);
	save(f.window()->lightingPanel()->rolloutStack()->widget()->grab().toImage(), "lighting_panel_lightmaps_off.png");
	f.window()->leftTabs()->setCurrentIndex(0);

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
	EXPECT_EQ(firstMark, QString("exports this scene"));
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

	// checked out: the notice above the view offers Reload
	ASSERT_TRUE(QFile::setPermissions(path, writable | QFile::WriteOwner | QFile::WriteUser));
	emit f.window()->windowActivated();
	f.settle(100);
	EXPECT_TRUE(f.window()->fileNotices()->hasNotice("diskNotice"));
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
	EXPECT_EQ(f.window()->materialPanel()->storageSelector()->currentIndex(), 0);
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
	EXPECT_TRUE(f.window()->fileNotices()->hasNotice("diskNotice"));
	EXPECT_TRUE(f.window()->fileNotices()->row("diskNotice")->button("overwriteButton")->isEnabled());
	save(materialFrame(f)->grab().toImage(), "disk_changed_bar.png");
}

namespace {

QWidget *panelFrame(CEditorFixture &f, const char *name)
{
	return f.window()->findChild<QWidget *>(name);
}

/// The first node of the scene of a kind that has a material and that the view draws (the exported shapes), 0 when none.
quint32 meshWithMaterial(CEditorFixture &f)
{
	IEditorScene *scene = f.controller()->activeScene();
	for (quint32 id : scene->nodeIds())
	{
		const NLMTLDOC::SSceneNode *node = scene->node(id);
		if (node->Kind == NLMTLDOC::SceneNodeMesh && node->TakesMaterial && node->Material != 0 && scene->nodeDraws(id, ShowExportedOnly))
			return id;
	}
	return 0;
}

/// Every slot of the Materials panel shows its sample drawn (or why it cannot be drawn), none that waits.
void expectEverySampleDrawn(CEditorFixture &f)
{
	EXPECT_FALSE(f.controller()->samples()->hasPending());
	for (CSampleGridView *grid : f.window()->materialsPanel()->grids())
	{
		CMaterialListModel *model = grid->slotModel();
		for (int row = 0; row < model->rowCount(); ++row)
		{
			const QModelIndex index = model->index(row);
			EXPECT_NE(model->data(index, CMaterialListModel::SampleStateRole).toInt(), (int)CSampleCache::StatePending)
			    << model->data(index, Qt::DisplayRole).toString().toStdString();
		}
	}
}

/// The window of one scene at a size of the review (its first size, as a window that starts there): a building with
/// a node selected (the tree, the view, the Materials panel, the Material panel), the Scene panel with a filter, the
/// Materials panel with the groups of the Multi/Sub-Objects and the section of the materials on no node open, the
/// view with the grid.
void oneSceneWindowAt(const QSize &size)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(s_ContinentBuilding, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error, true, size)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(s_ContinentBuilding, error)) << error.toStdString();
	{
		const QString tag = QString("%1x%2").arg(size.width()).arg(size.height());
		f.settle(200);
		const quint32 node = meshWithMaterial(f);
		ASSERT_NE(node, 0u);
		f.controller()->selectNodes(std::vector<quint32>(1, node));
		f.window()->viewport()->frameAll();
		f.settle(300);
		save(f.window()->grabWindow(), QString("scene_building_node_selected_%1.png").arg(tag));

		// the filter by name
		const QString name = f.controller()->activeScene()->node(node)->Name;
		f.window()->scenePanel()->setFilter(name.left(qMax(3, name.size() / 2)));
		f.settle(100);
		save(panelFrame(f, "scenePanel")->grab().toImage(), QString("scene_panel_filter_%1.png").arg(tag));
		f.window()->scenePanel()->setFilter(QString());

		// the materials: the groups of the Multi/Sub-Objects, the section of the materials on no node open, a
		// sub-material selected
		CMaterialsPanel *materials = f.window()->materialsPanel();
		materials->setSectionOpen(CMaterialsPanel::SectionNotOnNode, true);
		NLMTLDOC::CDocument *doc = f.document();
		for (NLMTLDOC::TNodeId id : doc->materialList())
		{
			if (doc->node(id)->kind() == NLMTLDOC::NodeMultiSub && !doc->node(id)->subSlots().empty())
			{
				f.controller()->selectMaterial(doc->node(id)->subSlots().front().Child);
				break;
			}
		}
		f.controller()->samples()->flush();
		f.settle(300);
		save(panelFrame(f, "materialsPanel")->grab().toImage(), QString("materials_panel_groups_%1.png").arg(tag));
		// the whole list of the panel, every section, every sample drawn (none waits in the picture)
		QWidget *content = materials->findChild<QWidget *>("materialsContent");
		ASSERT_TRUE(content);
		f.controller()->samples()->flush();
		f.settle(100);
		expectEverySampleDrawn(f);
		const QImage all = content->grab().toImage();
		EXPECT_FALSE(f.controller()->samples()->hasPending()) << "the picture shows a sample that was not drawn";
		save(all, QString("materials_panel_all_%1.png").arg(tag));
		// a material on no node selected: its section in the panel, its use in the Material panel
		const QVector<TMaterialId> held = materials->sectionMaterials(CMaterialsPanel::SectionNotOnNode);
		if (!held.isEmpty())
			f.controller()->selectMaterial(held.first());
		f.controller()->samples()->flush();
		f.settle(300);
		save(f.window()->grabWindow(), QString("materials_not_on_node_open_%1.png").arg(tag));
		materials->setSectionOpen(CMaterialsPanel::SectionNotOnNode, false);

		// the view with the grid
		f.controller()->selectNodes(std::vector<quint32>());
		f.window()->gridAction()->setChecked(true);
		f.settle(200);
		save(f.window()->grabWindow(), QString("view_grid_%1.png").arg(tag));
		f.window()->gridAction()->setChecked(false);
	}
}

} // namespace

TEST(CUTMtledReviewGuide, oneSceneWindowAt1280x800)
{
	oneSceneWindowAt(QSize(1280, 800));
}

TEST(CUTMtledReviewGuide, oneSceneWindowAt1920x1080)
{
	oneSceneWindowAt(QSize(1920, 1080));
}

/// A material dragged over a node of the tree: the row it would go to, the hint in the status bar; then the
/// assignment it made, one undo step.
TEST(CUTMtledReviewGuide, assignmentByADrop)
{
	CEditorFixture f;
	GUIDE_SETUP(f, s_ContinentBuilding);
	f.window()->resize(1280, 800);
	f.settle(200);
	const quint32 node = meshWithMaterial(f);
	ASSERT_NE(node, 0u);
	IEditorScene *scene = f.controller()->activeScene();
	// another material than the node's
	TMaterialId other = 0;
	for (NLMTLDOC::TNodeId id : f.document()->topLevel())
	{
		if (id != scene->node(node)->Material)
			other = id;
	}
	ASSERT_NE(other, 0u);
	CScenePanel *panel = f.window()->scenePanel();
	QTreeView *view = panel->view();
	const QModelIndex row = panel->model()->indexOfNode(node);
	view->scrollTo(row);
	const QPoint at = view->visualRect(row).center();
	std::unique_ptr<QMimeData> data(CMaterialsPanel::dragData(f.active()->materials(), other));
	QDragEnterEvent enter(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(view->viewport(), &enter);
	QDragMoveEvent move(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(view->viewport(), &move);
	f.settle(100);
	save(f.window()->grabWindow(), "scene_drag_over_node.png");
	QDropEvent drop(at, Qt::CopyAction, data.get(), Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(view->viewport(), &drop);
	f.settle(300);
	EXPECT_EQ(scene->node(node)->Material, other) << f.window()->statusBar()->currentMessage().toStdString();
	save(f.window()->grabWindow(), "scene_after_drop.png");
}

/// The context menu of the Scene panel on a node of a building: Assign and Remove Material, Frame Selection, the switches
/// of the view, folding. The menu is a window of its own: it is drawn over the picture of the window where it opened.
TEST(CUTMtledReviewGuide, scenePanelContextMenu)
{
	CEditorFixture f;
	GUIDE_SETUP(f, s_ContinentBuilding);
	f.window()->resize(1280, 800);
	f.settle(200);
	const quint32 node = meshWithMaterial(f);
	ASSERT_NE(node, 0u);
	f.controller()->selectNodes(std::vector<quint32>(1, node));
	f.settle(100);
	CScenePanel *panel = f.window()->scenePanel();
	QTreeView *view = panel->view();
	const QModelIndex row = panel->model()->indexOfNode(node);
	view->scrollTo(row);
	const QPoint at = view->visualRect(row).center();
	QImage picture;
	QStringList entries;
	// while the menu runs its own loop: the window, the menu over it, then the menu closed
	QTimer::singleShot(300, [&]() {
		QWidget *popup = QApplication::activePopupWidget();
		QMenu *menu = qobject_cast<QMenu *>(popup);
		if (!menu)
			return;
		for (QAction *action : menu->actions())
		{
			if (!action->isSeparator())
				entries << action->text();
		}
		picture = f.window()->grabWindow();
		QPainter painter(&picture);
		painter.drawImage(f.window()->mapFromGlobal(menu->pos()), menu->grab().toImage());
		painter.end();
		menu->close();
	});
	emit view->customContextMenuRequested(at);
	ASSERT_FALSE(picture.isNull()) << "the context menu did not open";
	EXPECT_TRUE(entries.filter("Assign").size() == 1) << entries.join(" | ").toStdString();
	EXPECT_TRUE(entries.contains("Frame &Selection")) << entries.join(" | ").toStdString();
	save(picture, "scene_panel_context_menu.png");
}

/// A character: its bones folded under their helpers, its meshes shown.
TEST(CUTMtledReviewGuide, characterWithItsBones)
{
	CEditorFixture f;
	GUIDE_SETUP(f, NLMTLCORPUS::Character);
	f.window()->resize(1280, 800);
	f.settle(300);
	save(f.window()->grabWindow(), "scene_character_bones_folded.png");
	save(panelFrame(f, "scenePanel")->grab().toImage(), "scene_panel_character.png");
}

/// A glTF of the converter: the primitives of its meshes, each a row with its material.
TEST(CUTMtledReviewGuide, gltfPrimitivesInTheTree)
{
	const QString samples = qEnvironmentVariable("NEL_GLTF_SAMPLE_DIR");
	const QString folder = samples + "/stuff/matis/decors/constructions/ma_mairie_annexe.max";
	if (samples.isEmpty() || !QFileInfo(folder + "/ma_mairie_annexe.gltf").exists())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR with the glTF of ma_mairie_annexe.max is needed";
	CEditorFixture f;
	QDir().mkpath(f.Project.file("converted"));
	ASSERT_TRUE(QFile::copy(folder + "/ma_mairie_annexe.gltf", f.Project.file("converted/ma_mairie_annexe.gltf")));
	ASSERT_TRUE(QFile::copy(folder + "/ma_mairie_annexe.bin", f.Project.file("converted/ma_mairie_annexe.bin")));
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open("converted/ma_mairie_annexe.gltf", error)) << error.toStdString();
	f.window()->resize(1280, 800);
	CScenePanel *panel = f.window()->scenePanel();
	// the first node with several primitives, unfolded and selected
	IEditorScene *scene = f.controller()->activeScene();
	for (quint32 id : scene->nodeIds())
	{
		if (scene->node(id)->Primitives.size() > 1)
		{
			const QModelIndex row = panel->model()->indexOfNode(id);
			panel->view()->expand(row);
			panel->view()->scrollTo(row, QAbstractItemView::PositionAtTop);
			f.controller()->selectNodes(std::vector<quint32>(1, id));
			break;
		}
	}
	f.settle(300);
	save(f.window()->grabWindow(), "scene_gltf_primitives.png");
}

/// The window without a scene: the hint of how to open a file; and the message for a file in no project.
TEST(CUTMtledReviewGuide, emptyWindowAndAFileInNoProject)
{
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	f.window()->resize(1280, 800);
	f.settle(200);
	save(f.window()->grabWindow(), "empty_window.png");
	// a model in a folder 'models' at the top of the scratch tree, above which no folder holds '.nel' (the scratch tree
	// lies in the build tree; a build tree in a project root would give that project). The editor runs from the top of the
	// scratch tree: the window names the file from there, as a user who started it in that folder sees it
	const QString models = f.Project.scratch().filePath("models");
	QDir().mkpath(models);
	QFile file(models + "/barrel.obj");
	ASSERT_TRUE(file.open(QIODevice::WriteOnly));
	file.write("o Barrel\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
	file.close();
	if (!CProject::findRoot(models).isEmpty())
		GTEST_SKIP() << "a folder above the build tree holds '.nel': " << CProject::findRoot(models).toStdString();
	// the current folder of the process back as it was, whatever the end of the test
	struct SCurrentFolder
	{
		const QString Before = QDir::currentPath();
		~SCurrentFolder() { QDir::setCurrent(Before); }
	} restore;
	ASSERT_TRUE(QDir::setCurrent(f.Project.scratch().path()));
	EXPECT_FALSE(f.openFile(models + "/barrel.obj", error));
	EXPECT_TRUE(error.contains("is in no project")) << error.toStdString();
	EXPECT_EQ(f.window()->startPath()->text(), QDir::toNativeSeparators("models/barrel.obj"));
	EXPECT_EQ(f.window()->startPath()->toolTip(), QDir::toNativeSeparators(CProject::normalisePath(models + "/barrel.obj")));
	EXPECT_TRUE(f.window()->errorText().contains(QString("'%1' is in no project").arg(QDir::toNativeSeparators("models/barrel.obj"))))
	    << f.window()->errorText().toStdString();
	f.settle(100);
	save(f.window()->grabWindow(), "file_in_no_project.png");
}
