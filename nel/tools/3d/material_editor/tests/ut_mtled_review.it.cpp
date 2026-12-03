/**
 * \file ut_mtled_review.it.cpp
 * \brief Pictures of the panels for a person to look at: each rollout as generated, the Material
 * panel, the Materials grid and the Multi/Sub-Object panel, at 100 and 125 percent, into the
 * review folder of the build tree.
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
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QSettings>
#include <QSortFilterProxyModel>

#include <algorithm>

#include "editor_settings.h"
#include "viewport/hidden_window.h"
#include "project.h"
#include "review_support.h"
#include "test_events.h"
#include "test_tree.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/material_rollouts.h"
#include "memory_document.h"
#include "ui/sample_cache.h"
#include "ui/session_controller.h"
#include "viewport/sample_renderer.h"
#include "viewport/viewport_core.h"
#include "widgets/rollout.h"
#include "widgets/texture_browser.h"
#include "widgets/texture_select_dialog.h"
#include "widgets/thumbnail_cache.h"

#include <nel/3d/material.h>

#include <gtest/gtest.h>

namespace {

QString fileTitle(const QString &title)
{
	QString name = title;
	name.replace(' ', '_');
	name.replace('/', '_');
	return name;
}

void reviewRollouts(double scale)
{
	CScratchDir scratch;
	CMemoryDocument *document = createReviewDocument(scratch, "stuff/house.max");
	std::unique_ptr<CMemoryDocument> owner(document);
	const QString percent = QString::number(qRound(scale * 100));

	CMaterialPanel panel(nullptr, nullptr, scale);
	QFont font = QApplication::font();
	font.setPointSizeF(font.pointSizeF() * scale);
	panel.setFont(font);
	panel.resize(qRound(360 * scale), qRound(1400 * scale));
	panel.show();
	const TMaterialId stone = document->findMaterial("stone_wall");
	panel.setTarget(document->materials()->editTarget(stone));
	NLMTLUI::CRolloutStack *stack = panel.rolloutStack();
	for (int i = 0; i < stack->count(); ++i)
		stack->rolloutAt(i)->setOpen(true);
	// the placement of the first slot open, as the artist would look at it
	panel.rollouts()->setPlacementOpen(0, true);
	processEvents(6);
	for (int i = 0; i < stack->count(); ++i)
	{
		NLMTLUI::CRollout *rollout = stack->rolloutAt(i);
		if (rollout->isHidden())
			continue;
		saveReview(rollout->grab().toImage(), QString("generated_rollout_%1_%2.png").arg(fileTitle(rollout->title()), percent));
	}

	// a multi bitmap: its rollout under the textures
	const TMaterialId door = document->findMaterial("door_wood");
	panel.setTarget(document->materials()->editTarget(door));
	processEvents(6);
	NLMTLUI::CRollout *multi = panel.rollouts()->rollout(CMaterialRollouts::RolloutMultiBitmap);
	EXPECT_FALSE(multi->isHidden());
	saveReview(multi->grab().toImage(), QString("generated_rollout_Additionnal_bitmaps_%1.png").arg(percent));
	saveReview(panel.rollouts()->rollout(CMaterialRollouts::RolloutTextures)->grab().toImage(), QString("generated_rollout_NeL_Textures_multi_%1.png").arg(percent));

	// read-only and Standard presentations
	panel.resize(qRound(360 * scale), qRound(700 * scale));
	panel.setTarget(document->materials()->editTarget(document->findMaterial("locked_trim")));
	stack->rolloutAt(0)->setOpen(true);
	for (int i = 1; i < stack->count(); ++i)
		stack->rolloutAt(i)->setOpen(false);
	processEvents(6);
	saveReview(panel.grab().toImage(), QString("material_panel_read_only_%1.png").arg(percent));
	panel.setTarget(document->materials()->editTarget(document->findMaterial("legacy_standard")));
	processEvents(6);
	saveReview(panel.grab().toImage(), QString("material_panel_standard_%1.png").arg(percent));
}

} // namespace

TEST(CUTMtledReview, rolloutsAt100Percent)
{
	reviewRollouts(1.0);
}

TEST(CUTMtledReview, rolloutsAt125Percent)
{
	reviewRollouts(1.25);
}

namespace {

/// The window with the demo model open, its samples drawn by a driver in a hidden window.
void reviewWindow(int width, int height)
{
	CScratchDir scratch;
	CMemoryDocument *document = createReviewDocument(scratch, "stuff/decors/house.max");
	scratch.make(QStringList() << "project/graphics/stuff/decors/house.max");
	QSettings store(scratch.filePath("settings.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CMemorySession session;
	session.addDocument(document);
	CMainWindow window(&settings, ViewportOpenGl);
	window.setSession(&session);
	window.setProject(CProject::stated(scratch.filePath("project"), QString()));
	window.resize(width, height);
	window.show();
	processEvents();

#ifdef NL_OS_WINDOWS
	CHiddenWindow hidden(256, 256);
	CViewportCore core;
	std::string error;
	CSampleRenderer renderer;
	if (hidden.isValid() && core.init(ViewportOpenGl, hidden.child(), 256, 256, error))
	{
		renderer.setDriver(core.driver(), ViewportOpenGl);
		window.controller()->samples()->setRenderer([&](TMaterialId id, int size, QImage &image, QString &message) {
			NL3D::CMaterial material;
			if (!document->materials()->previewMaterial(id, material, message))
				return false;
			image = renderer.renderImage(material, size, message);
			return !image.isNull();
		});
	}
#endif

	QString message;
	ASSERT_TRUE(window.openFile(scratch.filePath("project/graphics/stuff/decors/house.max"), message)) << message.toStdString();
	processEvents(6);
	ASSERT_EQ(window.controller()->activeDocument(), (IEditorDocument *)document);
	CSessionController *controller = window.controller();
	ASSERT_TRUE(controller->selectMaterial(document->findMaterial("stone_wall")));
	NLMTLUI::CRolloutStack *stack = window.materialPanel()->rolloutStack();
	stack->rollout("NeL Textures")->setOpen(true);
	stack->rollout("NeL Material")->setOpen(true);
	processEvents(4);
	controller->samples()->flush();
	processEvents(4);
	const QString size = QString("%1x%2").arg(width).arg(height);
	saveReview(window.grab().toImage(), QString("window_%1_100.png").arg(size));

	// a Multi/Sub-Object: its panel under the view, the second slot edited
	ASSERT_TRUE(controller->selectMaterial(document->subMaterialIds(document->findMaterial("building"))[1]));
	processEvents(4);
	controller->samples()->flush();
	processEvents(4);
	saveReview(window.grab().toImage(), QString("window_%1_100_multisub.png").arg(size));
	window.setSession(nullptr);
#ifdef NL_OS_WINDOWS
	renderer.setDriver(nullptr, ViewportOpenGl);
	core.release();
#endif
}

} // namespace

TEST(CUTMtledReview, windowAt1280x800)
{
	reviewWindow(1280, 800);
}

TEST(CUTMtledReview, windowAt1920x1080)
{
	reviewWindow(1920, 1080);
}

// Select Texture on texture folders of the graphics checkout, with the textures as they are and with the color and
// the alpha side by side: alpha used as specular (monsters), as a cutout (vegetation), buildings, most without alpha, and
// grey masks, which are alpha textures without color
TEST(CUTMtledReview, selectTextureSplitsRgbAndAlpha)
{
	const QString graphics = qEnvironmentVariable("NEL_GRAPHICS_DIR");
	if (graphics.isEmpty() || !QFileInfo(graphics).isDir())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CScratchDir scratch;
	NLMTLUI::CThumbnailCache cache(scratch.filePath("thumbnails"));
	const char *const folders[] = { "stuff/tryker/agents/_textures/monster", "stuff/fyros/decors/_textures/vegetations", "stuff/matis/decors/_textures/batiments",
		"stuff/fyros/agents/_textures/actors/mask" };
	const char *const names[] = { "monster", "vegetation", "buildings", "masks" };
	for (int i = 0; i < 4; ++i)
	{
		SCOPED_TRACE(folders[i]);
		const QString folder = QDir(graphics).filePath(QString::fromLatin1(folders[i]));
		ASSERT_TRUE(QFileInfo(folder).isDir());
		NLMTLUI::CTextureSelectDialog dialog(&cache);
		dialog.setFolders(QList<NLMTLUI::STextureFolder>() << NLMTLUI::STextureFolder { QString::fromLatin1(folders[i]) + "/", folder });
		dialog.resize(1080, 620);
		dialog.show();
		NLMTLUI::CTextureListModel *model = dialog.browser()->textureModel();
		const auto settle = [&]() {
			QElapsedTimer timer;
			timer.start();
			while (timer.elapsed() < 30000 && model->loadedCount() < std::min(model->rowCount(), 12))
				QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
			processEvents(4);
		};
		settle();
		ASSERT_GT(model->rowCount(), 0);
		dialog.browser()->setCurrentIndex(dialog.browser()->filterModel()->index(1, 0));
		processEvents(2);
		saveReview(dialog.grab().toImage(), QString("select_texture_%1.png").arg(names[i]));
		dialog.setSplitChannels(true);
		settle();
		saveReview(dialog.grab().toImage(), QString("select_texture_%1_split.png").arg(names[i]));
		int withAlpha = 0;
		for (int row = 0; row < model->rowCount(); ++row)
			withAlpha += model->index(row, 0).data(NLMTLUI::CTextureListModel::HasAlphaRole).toBool() ? 1 : 0;
		RecordProperty(names[i], withAlpha);
		dialog.reject();
	}
}
