/**
 * \file ut_mtled_panoply.it.cpp
 * \brief The panoply colors of the view on a character of the graphics checkout with its masks and the panoply
 * settings of the test root's workspace: the frames with the colors off and in two colors, the Panoply
 * drop-down, the settings, a scene no panoply takes, and the review pictures (review_panoply).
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
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QUndoStack>

#include "integration_support.h"
#include "ui/main_window.h"
#include "ui/panoply_selector.h"
#include "ui/session_controller.h"
#include "viewport/display_modes.h"
#include "viewport/panoply_view.h"
#include "viewport/viewport_core.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "ui/material_rollouts.h"
#include "doc/document.h"
#include "widgets/map_button.h"

#include <gtest/gtest.h>

#include <iostream>

#include <nel/3d/mesh_base_instance.h>

namespace {

QString reviewPanoplyDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_PANOPLY_OUTPUT);
	QDir().mkpath(dir);
	return dir;
}

const char *s_PanoplyProject = "leveldesign/workspace/common/characters_maps_hr";
/// A head of hair: masks of the skin and the hair.
const char *s_Head = "stuff/fyros/agents/actors/visages/fy_hof_cheveux_artistic01.max";

/// The panoply of the test root's workspace in the project, and the masks of the textures copied from the checkout.
bool copyPanoply(CIntegrationProject &project, QString &error)
{
	const QString corpus = corpusGraphics();
	const QString source = QFileInfo(corpus).absolutePath() + "/" + s_PanoplyProject;
	if (!QFileInfo(source + "/directories.py").isFile())
	{
		error = QString("the test root has no panoply settings in '%1'").arg(source);
		return false;
	}
	const QString target = project.root() + "/" + s_PanoplyProject;
	QDir().mkpath(target);
	// the projects the build runs
	const QString projects = QFileInfo(corpus).absolutePath() + "/leveldesign/workspace/projects.py";
	QFile::remove(project.root() + "/leveldesign/workspace/projects.py");
	if (!QFile::copy(projects, project.root() + "/leveldesign/workspace/projects.py"))
	{
		error = QString("'%1' cannot be copied").arg(projects);
		return false;
	}
	for (const QString &file : QDir(source).entryList(QStringList() << "*.py" << "*.cfg", QDir::Files))
	{
		QFile::remove(target + "/" + file);
		if (!QFile::copy(source + "/" + file, target + "/" + file))
		{
			error = QString("'%1' cannot be copied").arg(file);
			return false;
		}
	}
	// the masks of each texture of a panoply folder, in the folder of its masks
	for (const QString &relative : project.copiedFiles())
	{
		const QFileInfo info(relative);
		const QString base = info.completeBaseName();
		const QString extension = info.suffix().toLower();
		for (const char *mask : { "skin", "user", "hair", "eyes" })
		{
			const QString maskRelative = info.path() + "/mask/" + base + "_" + mask + "." + extension;
			if (!QFileInfo(corpus + "/" + maskRelative).isFile())
				continue;
			QDir().mkpath(QFileInfo(project.file(maskRelative)).absolutePath());
			if (!QFileInfo(project.file(maskRelative)).exists())
				QFile::copy(corpus + "/" + maskRelative, project.file(maskRelative));
		}
	}
	return true;
}

#define PANOPLY_SETUP(f, file, panoply)                                                        \
	if (corpusGraphics().isEmpty())                                                            \
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";        \
	{                                                                                          \
		QString setupError;                                                                    \
		ASSERT_TRUE((f).Project.copyCorpusFile(file, setupError)) << setupError.toStdString(); \
		if (panoply && !copyPanoply((f).Project, setupError))                                  \
			GTEST_SKIP() << setupError.toStdString();                                          \
		if (!panoply)                                                                          \
			ASSERT_TRUE(QDir((f).Project.workspace()).removeRecursively());                    \
		ASSERT_TRUE((f).start(setupError)) << setupError.toStdString();                        \
		if (!(f).viewReady())                                                                  \
			GTEST_SKIP() << (f).window()->viewport()->problem().toStdString();                 \
		ASSERT_TRUE((f).open(file, setupError)) << setupError.toStdString();                   \
	}

/// Waits until the panoply has calculated what the scene needs and the view took it.
void settlePanoply(CEditorFixture &f)
{
	f.settle(200);
	EXPECT_TRUE(f.controller()->panoply()->waitIdle(120000)) << "the panoply colors were not calculated in time";
	f.settle(300);
}

/// The mean color of the pixels of b that differ from a by more than a tolerance; the count of them.
int changedMean(const QImage &a, const QImage &b, double &r, double &g, double &bl)
{
	r = g = bl = 0.0;
	int count = 0;
	const QImage x = a.convertToFormat(QImage::Format_RGB32), y = b.convertToFormat(QImage::Format_RGB32);
	for (int j = 0; j < x.height() && j < y.height(); ++j)
	{
		for (int i = 0; i < x.width() && i < y.width(); ++i)
		{
			const QRgb p = x.pixel(i, j), q = y.pixel(i, j);
			if (qAbs(qRed(p) - qRed(q)) + qAbs(qGreen(p) - qGreen(q)) + qAbs(qBlue(p) - qBlue(q)) <= 30)
				continue;
			r += qRed(q);
			g += qGreen(q);
			bl += qBlue(q);
			++count;
		}
	}
	if (count > 0)
	{
		r /= count;
		g /= count;
		bl /= count;
	}
	return count;
}

NLMTLDOC::TPanoplyChoice colors(const char *mask, const char *color)
{
	NLMTLDOC::TPanoplyChoice choice;
	choice[mask] = color;
	return choice;
}

} // namespace

TEST(CUTMtledPanoply, theCharacterInTwoColorsAndOff)
{
	CEditorFixture f;
	PANOPLY_SETUP(f, NLMTLCORPUS::Character, true);
	CPanoplyView *panoply = f.controller()->panoply();
	CPanoplySelector *selector = f.window()->panoplySelector();
	settlePanoply(f);

	// what the scene offers: the color slots of the armor's textures (masks of the skin and the user color), from the
	// fyros panoply
	ASSERT_TRUE(panoply->available()) << panoply->unavailableReason().toStdString();
	std::vector<std::string> masks;
	for (const CPanoplyView::SSlot &slot : panoply->colorSlots())
		masks.push_back(slot.Mask);
	EXPECT_EQ(masks, (std::vector<std::string> { "skin", "user" }));
	EXPECT_EQ(panoply->colorSlots()[0].Colors, (std::vector<std::string> { "FY", "MA", "TR", "ZO" }));
	EXPECT_EQ(panoply->colorSlots()[1].Title, QString("User color"));
	EXPECT_EQ(panoply->colorSlots()[1].Colors.size(), 8u);
	EXPECT_FALSE(panoply->enabled());
	EXPECT_EQ(selector->text(), QString("Off"));
	EXPECT_TRUE(selector->isEnabled());
	const std::vector<CPanoplyView::STexture> textures = panoply->textures();
	int withMasks = 0;
	for (const CPanoplyView::STexture &texture : textures)
	{
		withMasks += texture.Masks.isEmpty() ? 0 : 1;
		EXPECT_EQ(texture.State, CPanoplyView::STexture::Source) << texture.File.toStdString();
	}
	std::cout << textures.size() << " textures of the scene in panoply folders, " << withMasks << " with masks" << std::endl;
	ASSERT_GT(withMasks, 0);

	const int undoBefore = f.active()->undoStack()->count();
	const QImage off = f.frame();
	ASSERT_FALSE(off.isNull());

	// the user color U1 (a red) through the drop-down's menu
	QAction *u1 = selector->action("user", "U1");
	ASSERT_TRUE(u1);
	QElapsedTimer timer;
	timer.start();
	u1->trigger();
	const qint64 switched = timer.elapsed();
	EXPECT_LT(switched, 500) << "the switch blocked the window for " << switched << " ms";
	EXPECT_TRUE(panoply->enabled());
	EXPECT_EQ(selector->text(), QString("FY U1"));
	settlePanoply(f);
	std::cout << "the colors of the scene took " << timer.elapsed() << " ms, " << panoply->cacheBytes() / 1024 << " KiB in memory" << std::endl;
	for (const CPanoplyView::STexture &texture : panoply->textures())
	{
		if (texture.Masks.isEmpty())
			continue;
		EXPECT_EQ(texture.State, CPanoplyView::STexture::Shown) << texture.File.toStdString() << ": " << texture.Reason.toStdString();
		EXPECT_FALSE(texture.Variant.isEmpty());
	}
	const QImage red = f.frame();
	double r1, g1, b1;
	const int changed1 = changedMean(off, red, r1, g1, b1);
	std::cout << "U1: " << changed1 << " pixels changed, mean " << r1 << " " << g1 << " " << b1 << std::endl;
	EXPECT_GT(changed1, off.width() * off.height() / 200);
	EXPECT_GT(r1, b1 + 20.0);

	// U5, a blue, through the method the endpoint calls
	f.controller()->choosePanoply(true, colors("user", "U5"));
	settlePanoply(f);
	EXPECT_EQ(selector->text(), QString("FY U5"));
	const QImage blue = f.frame();
	double r5, g5, b5;
	const int changed5 = changedMean(off, blue, r5, g5, b5);
	std::cout << "U5: " << changed5 << " pixels changed, mean " << r5 << " " << g5 << " " << b5 << std::endl;
	EXPECT_GT(changed5, off.width() * off.height() / 200);
	EXPECT_GT(b5, r5 + 20.0);
	EXPECT_GT(differingPixels(red, blue, 24), off.width() * off.height() / 200);
	// the settings keep the choice
	EXPECT_TRUE(f.settings().panoplyEnabled());
	EXPECT_EQ(f.settings().panoplyColors().value("user"), QString("U5"));

	// Off: the source textures, the frame of before
	QAction *offAction = selector->action(std::string(), std::string());
	ASSERT_TRUE(offAction);
	offAction->trigger();
	settlePanoply(f);
	EXPECT_FALSE(panoply->enabled());
	EXPECT_EQ(selector->text(), QString("Off"));
	EXPECT_FALSE(f.settings().panoplyEnabled());
	const QImage offAgain = f.frame();
	EXPECT_LE(differingPixels(off, offAgain, 8), off.width() * off.height() / 1000);
	// back to U5: from the memory, without a calculation
	timer.restart();
	f.controller()->choosePanoply(true, colors("user", "U5"));
	EXPECT_EQ(panoply->calculating(), 0);
	settlePanoply(f);
	EXPECT_LE(differingPixels(blue, f.frame(), 8), off.width() * off.height() / 1000);

	// a view matter only: no edit, nothing to save
	EXPECT_EQ(f.active()->undoStack()->count(), undoBefore);
	EXPECT_FALSE(f.active()->isDirty());
}

/// The colors on, then Checker and Textures Off: the stand-ins replace the variants shown, at the variant's size and with
/// the variant's alpha where the material reads it (the checker comes after the panoply in the view's materials).
TEST(CUTMtledPanoply, theCheckerStandsForTheVariantShown)
{
	CEditorFixture f;
	PANOPLY_SETUP(f, NLMTLCORPUS::Character, true);
	CPanoplyView *panoply = f.controller()->panoply();
	settlePanoply(f);
	ASSERT_TRUE(panoply->available()) << panoply->unavailableReason().toStdString();
	f.controller()->choosePanoply(true, colors("user", "U5"));
	settlePanoply(f);
	CViewportCore &core = f.window()->viewport()->core();
	// the variants the materials of the view show: their place, share name and picture
	struct SVariant
	{
		uint32 Instance;
		uint Material;
		std::string ShareName;
		uint32 Width, Height;
	};
	std::vector<SVariant> variants;
	for (uint32 id : core.instanceIds())
	{
		NL3D::UInstance instance = core.instance(id);
		NL3D::CMeshBaseInstance *mesh = instance.empty() ? nullptr : dynamic_cast<NL3D::CMeshBaseInstance *>(instance.getObjectPtr());
		for (uint m = 0; mesh && m < mesh->Materials.size(); ++m)
		{
			NL3D::ITexture *texture = mesh->Materials[m].getTexture(0);
			if (!dynamic_cast<CPanoplyTexture *>(texture))
				continue;
			texture->generate();
			variants.push_back({ id, m, texture->getShareName(), texture->getWidth(), texture->getHeight() });
			texture->release();
		}
	}
	ASSERT_FALSE(variants.empty()) << "the view shows variants";
	for (TTextureMode mode : { TexturesChecker, TexturesOff })
	{
		SViewportOptions options = f.window()->viewportOptions();
		options.Textures = mode;
		f.window()->setViewportOptions(options);
		f.settle(100);
		int withAlpha = 0;
		for (const SVariant &variant : variants)
		{
			NL3D::UInstance instance = core.instance(variant.Instance);
			NL3D::CMeshBaseInstance *mesh = instance.empty() ? nullptr : dynamic_cast<NL3D::CMeshBaseInstance *>(instance.getObjectPtr());
			ASSERT_TRUE(mesh && variant.Material < mesh->Materials.size());
			const CStandInTexture *standIn = dynamic_cast<const CStandInTexture *>(mesh->Materials[variant.Material].getTexture(0));
			ASSERT_TRUE(standIn) << "a stand-in in place of " << variant.ShareName;
			if (standIn->keepsAlpha())
			{
				++withAlpha;
				// the stand-in of the variant: its size, and its alpha by the variant's share name
				EXPECT_EQ(standIn->standInWidth(), variant.Width);
				EXPECT_EQ(standIn->standInHeight(), variant.Height);
				EXPECT_NE(standIn->getShareName().find(variant.ShareName), std::string::npos) << standIn->getShareName();
			}
			else if (mode == TexturesChecker)
			{
				EXPECT_EQ(standIn->standInWidth(), variant.Width) << "the variant's size";
				EXPECT_EQ(standIn->standInHeight(), variant.Height);
			}
		}
		std::cout << variants.size() << " variants shown, " << withAlpha << " stand-ins with the variant's alpha in " << textureModeName(mode) << std::endl;
	}
	EXPECT_FALSE(f.active()->isDirty());
}

/// Checker on first, the colors after: the variants that come replace the stand-ins of the files by stand-ins of
/// the variants (CSceneBinding::refreshShownTextures shows every material again as a switch does).
TEST(CUTMtledPanoply, theVariantsThatComeInCheckerHaveTheirStandIns)
{
	CEditorFixture f;
	PANOPLY_SETUP(f, NLMTLCORPUS::Character, true);
	CPanoplyView *panoply = f.controller()->panoply();
	settlePanoply(f);
	ASSERT_TRUE(panoply->available()) << panoply->unavailableReason().toStdString();
	SViewportOptions options = f.window()->viewportOptions();
	options.Textures = TexturesChecker;
	f.window()->setViewportOptions(options);
	f.settle(100);
	f.controller()->choosePanoply(true, colors("user", "U5"));
	settlePanoply(f);
	f.settle(100);
	CViewportCore &core = f.window()->viewport()->core();
	int ofVariants = 0;
	for (uint32 id : core.instanceIds())
	{
		NL3D::UInstance instance = core.instance(id);
		NL3D::CMeshBaseInstance *mesh = instance.empty() ? nullptr : dynamic_cast<NL3D::CMeshBaseInstance *>(instance.getObjectPtr());
		for (uint m = 0; mesh && m < mesh->Materials.size(); ++m)
		{
			const CStandInTexture *standIn = dynamic_cast<const CStandInTexture *>(mesh->Materials[m].getTexture(0));
			if (standIn && standIn->getShareName().find("nl_material_editor:panoply:") != std::string::npos)
				++ofVariants;
		}
	}
	std::cout << ofVariants << " stand-ins of variants" << std::endl;
	EXPECT_GT(ofVariants, 0) << "the stand-ins take the variants that came";
	// the budget counts what is shown: the stand-ins of the files no longer shown were forgotten
	EXPECT_EQ(f.controller()->scene()->textureModes().droppedAlpha(), 0u);
	EXPECT_FALSE(f.active()->isDirty());
}

TEST(CUTMtledPanoply, aTextureThePanoplyCannotUseSaysWhy)
{
	// two panoply folders, one that the editor cannot use: its texture is shown as it is, the state and the texture's
	// own line say why, beside the colored one
	CScratchDir scratch;
	const QString root = scratch.path() + "/";
	QImage picture(16, 16, QImage::Format_RGB32);
	picture.fill(QColor(150, 110, 60));
	QImage mask(16, 16, QImage::Format_Grayscale8);
	mask.fill(QColor(255, 255, 255));
	QDir().mkpath(root + "a/mask");
	QDir().mkpath(root + "b");
	ASSERT_TRUE(picture.save(root + "a/x.png"));
	ASSERT_TRUE(mask.save(root + "a/mask/x_user.png"));
	ASSERT_TRUE(picture.save(root + "b/y.png"));
	std::vector<NLMTLDOC::SPanoplyConfigFile> files(1);
	files[0].Name = "c.cfg";
	files[0].Text = "mask_extensions = { \"user\" }; bitmap_extensions = { \"png\" }; user_hues = { 10 }; user_lightness = { 0 }; user_saturations = { 0 };"
	                " user_luminosities = { 0 }; user_constrasts = { 0 }; user_color_id = { \"U1\" };";
	std::shared_ptr<NLMTLDOC::SPanoplySettings> settings(new NLMTLDOC::SPanoplySettings());
	settings->WorkspaceExists = true;
	settings->Workspace = root + "workspace";
	std::shared_ptr<NLMTLDOC::SPanoplyEntry> usable(new NLMTLDOC::SPanoplyEntry());
	QString error;
	ASSERT_TRUE(NLMTLDOC::parsePanoplyConfig(files, usable->Config, error)) << error.toStdString();
	usable->Source = "common/chars/directories.py:1";
	usable->TextureFolder = QDir::cleanPath(root + "a");
	usable->MaskFolder = QDir::cleanPath(root + "a/mask");
	usable->Usable = true;
	std::shared_ptr<NLMTLDOC::SPanoplyEntry> unusable(new NLMTLDOC::SPanoplyEntry());
	unusable->Source = "common/chars/directories.py:2";
	unusable->TextureFolder = QDir::cleanPath(root + "b");
	unusable->Reason = "The panoply of common/chars/directories.py:2 is not used: a reason.";
	settings->Entries.push_back(usable);
	settings->Entries.push_back(unusable);

	CPanoplyView view;
	view.setScene(QStringList() << root + "a/x.png" << root + "b/y.png", settings, true);
	ASSERT_TRUE(view.available()) << view.unavailableReason().toStdString();
	view.setChoice(true, colors("user", "U1"));
	ASSERT_TRUE(view.waitIdle(30000));
	EXPECT_TRUE(view.stateText().contains("1 texture in these colors")) << view.stateText().toStdString();
	EXPECT_TRUE(view.stateText().contains("1 texture is shown as it is: " + unusable->Reason)) << view.stateText().toStdString();
	EXPECT_EQ(view.textureNote(root + "a/x.png"), QString("Panoply colors: shown as x_U1.tga, as the build writes it."));
	EXPECT_EQ(view.textureNote(root + "b/y.png"), "Panoply colors: shown as it is. " + unusable->Reason);
	// with the colors off, no line
	view.setChoice(false, NLMTLDOC::TPanoplyChoice());
	EXPECT_TRUE(view.textureNote(root + "b/y.png").isEmpty());
}

TEST(CUTMtledPanoply, theTexturesAfterTheOneTheBuildStopsAtGetNoColors)
{
	// the build stops at b, whose mask has another size: a, before it, is in colors; c, after it, gets nothing from the
	// build and shows the magenta checks with the reason; x is written again by d4/x after it, which its line says
	CScratchDir scratch;
	const QString root = scratch.path() + "/";
	QImage picture(16, 16, QImage::Format_RGB32);
	picture.fill(QColor(150, 110, 60));
	QImage mask(16, 16, QImage::Format_Grayscale8);
	mask.fill(QColor(255, 255, 255));
	QImage large(32, 32, QImage::Format_Grayscale8);
	large.fill(QColor(255, 255, 255));
	QDir().mkpath(root + "t/mask");
	QDir().mkpath(root + "t/d4");
	for (const char *name : { "a", "b", "c" })
		ASSERT_TRUE(picture.save(root + "t/" + name + ".png"));
	ASSERT_TRUE(mask.save(root + "t/mask/a_user.png"));
	ASSERT_TRUE(large.save(root + "t/mask/b_user.png"));
	ASSERT_TRUE(mask.save(root + "t/mask/c_user.png"));
	QDir().mkpath(root + "u/mask");
	QDir().mkpath(root + "u/d4");
	ASSERT_TRUE(picture.save(root + "u/x.png"));
	ASSERT_TRUE(mask.save(root + "u/mask/x_user.png"));
	ASSERT_TRUE(picture.save(root + "u/d4/x.png"));
	std::vector<NLMTLDOC::SPanoplyConfigFile> files(1);
	files[0].Name = "c.cfg";
	files[0].Text = "mask_extensions = { \"user\" }; bitmap_extensions = { \"png\" }; user_hues = { 10 }; user_lightness = { 0 }; user_saturations = { 0 };"
	                " user_luminosities = { 0 }; user_constrasts = { 0 }; user_color_id = { \"U1\" };";
	std::shared_ptr<NLMTLDOC::SPanoplySettings> settings(new NLMTLDOC::SPanoplySettings());
	settings->WorkspaceExists = true;
	settings->Workspace = root + "workspace";
	QString error;
	for (const char *folder : { "t", "u" })
	{
		std::shared_ptr<NLMTLDOC::SPanoplyEntry> entry(new NLMTLDOC::SPanoplyEntry());
		ASSERT_TRUE(NLMTLDOC::parsePanoplyConfig(files, entry->Config, error)) << error.toStdString();
		entry->Project = "common/chars";
		entry->Source = QString("common/chars/directories.py:%1").arg(folder);
		entry->TextureFolder = QDir::cleanPath(root + folder);
		entry->MaskFolder = QDir::cleanPath(root + folder + "/mask");
		entry->Usable = true;
		settings->Entries.push_back(entry);
	}

	CPanoplyView view;
	view.setScene(QStringList() << root + "t/a.png" << root + "t/c.png" << root + "u/x.png", settings, true);
	ASSERT_TRUE(view.available()) << view.unavailableReason().toStdString();
	view.setChoice(true, colors("user", "U1"));
	ASSERT_TRUE(view.waitIdle(30000));
	std::map<QString, CPanoplyView::STexture> byName;
	for (const CPanoplyView::STexture &texture : view.textures())
		byName[QFileInfo(texture.File).fileName()] = texture;
	EXPECT_EQ(byName["a.png"].State, CPanoplyView::STexture::Shown);
	EXPECT_EQ(byName["c.png"].State, CPanoplyView::STexture::Failed);
	EXPECT_TRUE(byName["c.png"].Reason.startsWith("The build stops at '" + QDir::toNativeSeparators(root + "t/b.png") + "', before this texture: The mask"))
	    << byName["c.png"].Reason.toStdString();
	EXPECT_TRUE(byName["c.png"].Reason.endsWith("This texture gets no colors from that build; the game has none, or those of an earlier build."))
	    << byName["c.png"].Reason.toStdString();
	EXPECT_TRUE(view.textureNote(root + "t/c.png").contains("magenta checks. The build stops at")) << view.textureNote(root + "t/c.png").toStdString();
	EXPECT_EQ(byName["x.png"].State, CPanoplyView::STexture::Shown);
	EXPECT_TRUE(byName["x.png"].Note.contains("The build writes x_U1.tga again after this texture, from '" + QDir::toNativeSeparators(root + "u/d4/x.png") + "'"))
	    << byName["x.png"].Note.toStdString();
	EXPECT_TRUE(view.textureNote(root + "u/x.png").contains("again after this texture")) << view.textureNote(root + "u/x.png").toStdString();
	EXPECT_TRUE(view.stateText().contains("1 texture cannot be shown in these colors (magenta checks)")) << view.stateText().toStdString();
}

TEST(CUTMtledPanoply, theLandscapeOfZonesIsNoPanoplyTexture)
{
	// the Matis capital, read where it is: zones drawn by the landscape with the tile bank, and 27 shapes. The tiles are
	// the landscape's, never textures of a material: the panoply takes none of them, whatever the colors chosen
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.openFile(corpusGraphics() + "/landscape/ligo/jungle/max/zonematerial-foret-18_village_a.max", error)) << error.toStdString();
	f.settle(300);
	ASSERT_TRUE(f.window()->viewport()->core().hasLandscape());
	f.controller()->choosePanoply(true, colors("user", "U1"));
	settlePanoply(f);
	CPanoplyView *panoply = f.controller()->panoply();
	const QStringList files = f.controller()->scene()->textureFiles();
	std::cout << files.size() << " textures of the scene's materials" << std::endl;
	for (const QString &file : files)
		EXPECT_FALSE(file.contains("/tiles/", Qt::CaseInsensitive)) << file.toStdString();
	EXPECT_TRUE(panoply->textures().empty());
	EXPECT_FALSE(panoply->available());
	EXPECT_TRUE(panoply->unavailableReason().startsWith("No texture of the scene is in a folder of the panoply settings")) << panoply->unavailableReason().toStdString();
}

TEST(CUTMtledPanoply, theTextureSlotsSayWhatTheViewShows)
{
	CEditorFixture f;
	PANOPLY_SETUP(f, NLMTLCORPUS::Character, true);
	f.controller()->choosePanoply(true, colors("user", "U1"));
	settlePanoply(f);
	// the tooltips of the texture slots (the Multi Bitmap's IDs among them) say what the view shows of each texture
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_TRUE(doc);
	bool colored = false;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		if (!f.controller()->selectMaterial((TMaterialId)id))
			continue;
		f.settle(20);
		for (uint slot = 0; slot < 8; ++slot)
		{
			NLMTLUI::CMapButton *button = f.rollouts()->mapButton(slot);
			if (!button)
				continue;
			colored = colored || (button->note().contains("Panoply colors: shown as ") && button->note().contains("_U1.tga"));
			EXPECT_TRUE(button->note().isEmpty() || button->toolTip().endsWith(button->note())) << button->toolTip().toStdString();
		}
	}
	EXPECT_TRUE(colored);
	// with the colors off, no line
	f.controller()->choosePanoply(false, NLMTLDOC::TPanoplyChoice());
	f.settle(50);
	for (uint slot = 0; slot < 8; ++slot)
		if (NLMTLUI::CMapButton *button = f.rollouts()->mapButton(slot))
			EXPECT_TRUE(button->note().isEmpty()) << button->note().toStdString();
}

TEST(CUTMtledPanoply, theColorsStayForTheNextSceneAndTheNextStart)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(NLMTLCORPUS::Character, error)) << error.toStdString();
	ASSERT_TRUE(f.Project.copyCorpusFile(NLMTLCORPUS::Building, error)) << error.toStdString();
	if (!copyPanoply(f.Project, error))
		GTEST_SKIP() << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(NLMTLCORPUS::Character, error)) << error.toStdString();
	CPanoplyView *panoply = f.controller()->panoply();
	f.controller()->choosePanoply(true, colors("user", "U3"));
	f.controller()->choosePanoply(true, colors("skin", "MA"));
	settlePanoply(f);
	EXPECT_EQ(panoply->variantText(), QString("MA U3"));

	// a scene no panoply takes offers nothing; the colors stay chosen for the next one
	ASSERT_TRUE(f.open(NLMTLCORPUS::Building, error)) << error.toStdString();
	settlePanoply(f);
	EXPECT_FALSE(panoply->available());
	EXPECT_EQ(f.window()->panoplySelector()->text(), QString("Off"));
	EXPECT_TRUE(panoply->enabled());
	ASSERT_TRUE(f.open(NLMTLCORPUS::Character, error)) << error.toStdString();
	settlePanoply(f);
	EXPECT_EQ(f.window()->panoplySelector()->text(), QString("MA U3"));
	int shown = 0;
	for (const CPanoplyView::STexture &texture : panoply->textures())
		shown += texture.State == CPanoplyView::STexture::Shown ? 1 : 0;
	EXPECT_GT(shown, 0);

	// the next start of the editor shows them (the settings, the same for every project)
	EXPECT_TRUE(f.settings().panoplyEnabled());
	EXPECT_EQ(f.settings().panoplyColors().value("user"), QString("U3"));
	EXPECT_EQ(f.settings().panoplyColors().value("skin"), QString("MA"));
	{
		CEditorApp next(&f.settings(), ViewportOpenGl);
		CPanoplyView *nextPanoply = next.window()->controller()->panoply();
		EXPECT_TRUE(nextPanoply->enabled());
		EXPECT_EQ(nextPanoply->colors().at("user"), std::string("U3"));
		EXPECT_EQ(nextPanoply->colors().at("skin"), std::string("MA"));
	}

	// a color the scene does not offer for a slot shows the first color of the slot, as the game gives a slot it is not told
	f.controller()->choosePanoply(true, colors("skin", "XX"));
	EXPECT_EQ(panoply->variantText(), QString("FY U3"));
}

TEST(CUTMtledPanoply, aHeadOffersTheSkinAndTheHair)
{
	CEditorFixture f;
	PANOPLY_SETUP(f, s_Head, true);
	settlePanoply(f);
	CPanoplyView *panoply = f.controller()->panoply();
	ASSERT_TRUE(panoply->available()) << panoply->unavailableReason().toStdString();
	std::vector<std::string> masks;
	for (const CPanoplyView::SSlot &slot : panoply->colorSlots())
		masks.push_back(slot.Mask);
	for (const CPanoplyView::STexture &texture : panoply->textures())
		std::cout << "  " << QFileInfo(texture.File).fileName().toStdString() << ": " << texture.Masks.join(", ").toStdString() << std::endl;
	EXPECT_EQ(masks, (std::vector<std::string> { "skin", "hair" }));
	const QImage off = f.frame();
	f.controller()->choosePanoply(true, colors("hair", "H6"));
	settlePanoply(f);
	EXPECT_EQ(panoply->variantText(), QString("FY H6"));
	EXPECT_EQ(panoply->failed(), 0) << panoply->stateText().toStdString();
	EXPECT_GT(differingPixels(off, f.frame(), 24), 0);
	const QString dir = reviewPanoplyDir();
	off.save(dir + "/head_off.png");
	f.frame().save(dir + "/head_fy_h6.png");
	f.controller()->choosePanoply(true, colors("hair", "H2"));
	f.controller()->choosePanoply(true, colors("skin", "TR"));
	settlePanoply(f);
	f.frame().save(dir + "/head_tr_h2.png");
}

TEST(CUTMtledPanoply, anEditedMaskIsTakenWhenTheSceneIsReadAgain)
{
	CEditorFixture f;
	PANOPLY_SETUP(f, NLMTLCORPUS::Character, true);
	CPanoplyView *panoply = f.controller()->panoply();
	f.controller()->choosePanoply(true, colors("user", "U1"));
	settlePanoply(f);
	const QImage red = f.frame();
	// every mask of the user color painted black: no part of the armor takes the color any more
	int painted = 0;
	for (const CPanoplyView::STexture &texture : panoply->textures())
	{
		if (!texture.Masks.contains("user"))
			continue;
		const QFileInfo info(texture.File);
		const QString mask = info.absolutePath() + "/mask/" + info.completeBaseName() + "_user." + info.suffix().toLower();
		QImage picture(mask);
		ASSERT_FALSE(picture.isNull()) << mask.toStdString();
		picture.fill(Qt::black);
		ASSERT_TRUE(picture.save(mask)) << mask.toStdString();
		++painted;
	}
	ASSERT_GT(painted, 0);
	// as an edited texture, the view takes it when the scene is read again
	QString error;
	ASSERT_NE(f.controller()->revertActive(CSessionController::UnsavedDiscard, error), CSessionController::RevertFailed) << error.toStdString();
	f.settle(500);
	ASSERT_TRUE(waitUntil([&f]() { return f.active() != nullptr; }, 120000));
	settlePanoply(f);
	const QImage plain = f.frame();
	double r, g, b;
	const int changed = changedMean(red, plain, r, g, b);
	std::cout << "after the masks were painted black and the scene read again: " << changed << " pixels changed, mean " << r << " " << g << " " << b << std::endl;
	EXPECT_GT(changed, red.width() * red.height() / 200);
	EXPECT_LT(r, g + 40.0);
}

TEST(CUTMtledPanoply, aSceneNoPanoplyTakesOffersOff)
{
	CEditorFixture f;
	PANOPLY_SETUP(f, NLMTLCORPUS::Building, true);
	settlePanoply(f);
	CPanoplyView *panoply = f.controller()->panoply();
	EXPECT_FALSE(panoply->available());
	EXPECT_TRUE(panoply->unavailableReason().contains("No texture of the scene is in a folder of the panoply settings")) << panoply->unavailableReason().toStdString();
	CPanoplySelector *selector = f.window()->panoplySelector();
	EXPECT_FALSE(selector->isEnabled());
	EXPECT_EQ(selector->text(), QString("Off"));
	EXPECT_TRUE(selector->toolTip().contains(panoply->unavailableReason())) << selector->toolTip().toStdString();
	EXPECT_EQ(selector->panoplyMenu()->actions().size(), 1);
}

TEST(CUTMtledPanoply, withoutAWorkspaceTheSelectorSaysWhy)
{
	CEditorFixture f;
	PANOPLY_SETUP(f, NLMTLCORPUS::Character, false);
	settlePanoply(f);
	CPanoplyView *panoply = f.controller()->panoply();
	EXPECT_FALSE(panoply->available());
	EXPECT_TRUE(panoply->unavailableReason().contains("no build workspace")) << panoply->unavailableReason().toStdString();
	EXPECT_FALSE(f.window()->panoplySelector()->isEnabled());
}

TEST(CUTMtledPanoply, reviewPictures)
{
	CEditorFixture f;
	PANOPLY_SETUP(f, NLMTLCORPUS::Character, true);
	settlePanoply(f);
	CPanoplyView *panoply = f.controller()->panoply();
	ASSERT_TRUE(panoply->available()) << panoply->unavailableReason().toStdString();
	const QString dir = reviewPanoplyDir();
	f.frame().save(dir + "/character_off.png");
	struct SView
	{
		const char *Mask;
		const char *Color;
		const char *Name;
	};
	const SView views[] = {
		{ "user", "U1", "character_fy_u1.png" },
		{ "user", "U3", "character_fy_u3.png" },
		{ "user", "U5", "character_fy_u5.png" },
		{ "user", "U7", "character_fy_u7.png" },
		{ "user", "U8", "character_fy_u8.png" },
		{ "skin", "ZO", "character_zo_u8.png" },
		{ "hair", "H3", "character_zo_u8_h3.png" },
	};
	for (const SView &view : views)
	{
		f.controller()->choosePanoply(true, colors(view.Mask, view.Color));
		settlePanoply(f);
		EXPECT_EQ(panoply->failed(), 0) << panoply->stateText().toStdString();
		f.frame().save(dir + "/" + view.Name);
	}
	// the window with the drop-down's menu open in its place
	f.window()->resize(1280, 800);
	f.settle(300);
	QString viewError;
	QImage window = f.window()->grabWindow(&viewError);
	QMenu *menu = f.window()->panoplySelector()->panoplyMenu();
	menu->popup(f.window()->panoplySelector()->mapToGlobal(QPoint(0, f.window()->panoplySelector()->height())));
	f.settle(300);
	const QImage menuImage = menu->grab().toImage();
	menu->hide();
	menuImage.save(dir + "/menu.png");
	window.save(dir + "/window.png");
}
