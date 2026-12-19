/**
 * \file ut_mtled_thumbnail.it.cpp
 * \brief The thumbnail a save of a .max file writes: a picture of the scene from the editor's view (real pixels of the
 * view in a hidden window), and the thumbnail kept as it was, with the reason, in a session without a view.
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

#include <gtest/gtest.h>

#ifdef NL_MTLED_WITH_MAX

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSet>

#include "integration_support.h"
#include "ui/main_window.h"
#include "ui/messages_panel.h"
#include "ui/session_controller.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_options.h"
#include "viewport/viewport_widget.h"
#include "doc/document.h"

#include "../../pipeline_max/storage_ole.h"
#include "../../pipeline_max/summary_thumbnail.h"

#include <iostream>
#include <string>
#include <vector>

#define START_OR_FAIL(f)                                                       \
	{                                                                          \
		QString startError;                                                    \
		ASSERT_TRUE((f).start(startError)) << startError.toStdString();        \
		if (!(f).viewReady())                                                  \
			GTEST_SKIP() << (f).window()->viewport()->problem().toStdString(); \
	}

#define OPEN_OR_FAIL(f, file)                                              \
	{                                                                      \
		QString openError;                                                 \
		ASSERT_TRUE((f).open(file, openError)) << openError.toStdString(); \
	}

namespace {

typedef std::vector<uint8> TBytes;

TBytes summaryOf(const QString &path)
{
	TBytes s;
	PIPELINE::MAX::CStorageOleIn in;
	EXPECT_TRUE(in.open(QDir::toNativeSeparators(path).toStdString())) << path.toStdString();
	EXPECT_TRUE(in.readStream("\05SummaryInformation", s)) << path.toStdString();
	return s;
}

QImage pictureOf(const TBytes &rgb, uint width, uint height)
{
	QImage image((int)width, (int)height, QImage::Format_RGB888);
	for (uint y = 0; y < height; ++y)
		memcpy(image.scanLine((int)y), &rgb[(size_t)y * width * 3], (size_t)width * 3);
	return image;
}

// Each 2 x 2 block of a frame averaged, as the view's picture is made
QImage halved(const QImage &frame)
{
	const QImage source = frame.convertToFormat(QImage::Format_RGB888);
	QImage half(source.width() / 2, source.height() / 2, QImage::Format_RGB888);
	for (int y = 0; y < half.height(); ++y)
	{
		const uchar *a = source.constScanLine(y * 2);
		const uchar *b = source.constScanLine(y * 2 + 1);
		uchar *d = half.scanLine(y);
		for (int x = 0; x < half.width() * 3; x += 3)
			for (int c = 0; c < 3; ++c)
				d[x + c] = (uchar)((a[x * 2 + c] + a[x * 2 + 3 + c] + b[x * 2 + c] + b[x * 2 + 3 + c] + 2) / 4);
	}
	return half;
}

int coloursOf(const QImage &image)
{
	QSet<QRgb> colours;
	for (int y = 0; y < image.height(); ++y)
		for (int x = 0; x < image.width(); ++x)
			colours.insert(image.pixel(x, y));
	return colours.size();
}

// A node renamed: an edit that changes nothing the view draws (the first node that takes the name)
bool renameANode(NLMTLDOC::CDocument *doc, const QString &name, NLMTLDOC::TSceneNodeId &node)
{
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		QString error;
		if (doc->renameSceneNode(id, name, &error))
		{
			node = id;
			return true;
		}
	}
	return false;
}

QString copyOf(CEditorFixture &f, const char *repositoryFile, const QString &relative)
{
	const QString path = f.Project.file(relative);
	QDir().mkpath(QFileInfo(path).path());
	EXPECT_TRUE(QFile::copy(QString(MTLED_REPO_SOURCE) + repositoryFile, path)) << repositoryFile;
	QFile(path).setPermissions(QFile(path).permissions() | QFileDevice::WriteOwner);
	return path;
}

int informationAbout(CMessagesPanel *panel, const QString &text)
{
	int count = 0;
	for (const SLoadMessage &message : panel->messages())
		if (message.Level == ProblemInformation && message.Text.contains(text))
			++count;
	return count;
}

} // namespace

// A save of a .max file by the editor writes as its thumbnail a picture of the scene from the view: of the size of the
// file's thumbnail, not the picture it had, the scene alone (no grid, no outline of the selection, no cube), the same
// bytes for a second save of the same view, and the view draws the next frame as before (compared without its grid).
// (The size of a file without a thumbnail is a test of the document: the sample without one is of an older version,
// which takes no edit.)
void checkASaveWritesAPictureOfTheView(TViewportDriver driver, const char *file)
{
	CEditorFixture f(driver);
	const QString relative = QString("max/") + QFileInfo(file).fileName();
	const QString scene = copyOf(f, file, relative);
	f.Project.writeConfig();
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, relative);
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_TRUE(doc);
	uint width = 0, height = 0;
	TBytes old;
	std::string why;
	ASSERT_TRUE(PIPELINE::MAX::summaryThumbnailPixels(summaryOf(scene), width, height, old, why)) << why;

	// the view with what it draws over the scene: the grid, and the outline of a selected node
	CViewportWidget *view = f.window()->viewport();
	SViewportOptions options = view->core().options();
	options.Grid = true;
	options.Outline = true;
	view->setOptions(options);
	NLMTLDOC::TSceneNodeId shape = NLMTLDOC::NoSceneNode;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
		if (shape == NLMTLDOC::NoSceneNode && !doc->sceneNode(id)->Shapes.empty())
			shape = id;
	ASSERT_NE(shape, NLMTLDOC::NoSceneNode);
	doc->selectNodes(std::vector<NLMTLDOC::TSceneNodeId>(1, shape));
	NLMTLDOC::TSceneNodeId renamed = NLMTLDOC::NoSceneNode;
	ASSERT_TRUE(renameANode(doc, "thumbnail_once", renamed));
	f.settle();

	// The frames before and after the save are compared pixel for pixel without the grid; the save is made with the grid
	// shown (the picture leaves it out by itself, checked below). The lines of the grid are tested against the depth of
	// the surfaces they cross, and OpenGL on some devices does not draw such a line the same way twice: on an AMD Radeon
	// a pixel of a line over the landscape zone of the test scene, in front of the zone, passes the depth test in some
	// frames and fails it in others, the same draw with the same state, buffers and depth, made again within one frame,
	// giving either. Without the grid this view tests no line against the scene (the default filter shows no helpers of
	// lights or PACS primitives, and the outline is drawn into a target of its own).
	const auto frameWithoutGrid = [&f, view, &options]() {
		options.Grid = false;
		view->setOptions(options);
		const QImage frame = f.frame();
		options.Grid = true;
		view->setOptions(options);
		return frame;
	};
	QString error;
	const QImage before = frameWithoutGrid();
	ASSERT_FALSE(before.isNull());
	ASSERT_TRUE(f.controller()->saveActive(error)) << error.toStdString();
	const QImage after = frameWithoutGrid();
	EXPECT_EQ(0, differingPixels(before, after, 0)) << "the frame after the save is the frame before it";
	EXPECT_TRUE(f.active()->thumbnailNote().isEmpty()) << f.active()->thumbnailNote().toStdString();

	const TBytes saved = summaryOf(scene);
	TBytes rgb;
	uint w = 0, h = 0;
	ASSERT_TRUE(PIPELINE::MAX::summaryThumbnailPixels(saved, w, h, rgb, why)) << why;
	EXPECT_EQ(w, width);
	EXPECT_EQ(h, height);
	EXPECT_FALSE(rgb == old) << "not the picture the file had";
	const QImage picture = pictureOf(rgb, w, h);
	EXPECT_GT(coloursOf(picture), 16) << "a picture of the scene, not of one colour";
	// (the scene, framed whole, is small in the view)
	EXPECT_GT(foregroundPixels(picture, QColor(options.Background.R, options.Background.G, options.Background.B)), (int)(w * h / 200));
	const QString shot = QString("thumbnail_%1_%2").arg(QFileInfo(file).completeBaseName(), viewportDriverName(driver));
	picture.save(QDir(MTLED_TEST_OUTPUT).filePath(shot + ".png"));
	// the saved file beside the picture, to be opened in the modelling program
	QFile::remove(QDir(MTLED_TEST_OUTPUT).filePath(shot + ".max"));
	EXPECT_TRUE(QFile::copy(scene, QDir(MTLED_TEST_OUTPUT).filePath(shot + ".max")));

	// the scene alone: as a frame of the view of the picture's shape without the grid, the outline and the cube, not
	// as one with them (the frame keeps the marks the view draws on nodes, in the test scene the mark of a problem of a
	// node, about 100 pixels: those differ too). Direct3D draws no frame of another size than its window
	// (grabFrameAt): there the picture is not compared with a frame.
	if (driver != ViewportDirect3d)
	{
		const QSize twice((int)w * 2, (int)h * 2);
		const QImage withOverlays = view->grabFrameAt(twice, &error);
		ASSERT_FALSE(withOverlays.isNull()) << error.toStdString();
		options.Grid = false;
		options.Outline = false;
		view->setOptions(options);
		const QImage plain = view->grabFrameAt(twice, &error);
		ASSERT_FALSE(plain.isNull()) << error.toStdString();
		ASSERT_EQ(plain.size(), twice);
		halved(plain).save(QDir(MTLED_TEST_OUTPUT).filePath(shot + "_frame.png"));
		halved(withOverlays).save(QDir(MTLED_TEST_OUTPUT).filePath(shot + "_frame_overlays.png"));
		const int offPlain = differingPixels(picture, halved(plain), 24);
		const int offOverlays = differingPixels(picture, halved(withOverlays), 24);
		std::cout << "thumbnail " << shot.toStdString() << " " << w << "x" << h << ": " << offPlain << " pixels off the frame without overlays, "
		          << offOverlays << " off the frame with them" << std::endl;
		EXPECT_LT(offPlain, (int)(w * h / 50));
		EXPECT_GT(offOverlays, offPlain * 5);
		options.Grid = true;
		options.Outline = true;
		view->setOptions(options);
	}

	// a second save of the same view: the same thumbnail, byte for byte
	ASSERT_TRUE(doc->renameSceneNode(renamed, "thumbnail_twice", &error)) << error.toStdString();
	f.settle();
	ASSERT_TRUE(f.controller()->saveActive(error)) << error.toStdString();
	EXPECT_TRUE(summaryOf(scene) == saved);
}

const char *const s_TestScene = "nel/tools/3d/pipeline_max/test_scene/test_scene.max";

TEST(CUTMtledThumbnail, aSaveWritesAPictureOfTheViewLegacyOpenGl)
{
	checkASaveWritesAPictureOfTheView(ViewportOpenGl, s_TestScene);
}

TEST(CUTMtledThumbnail, aSaveWritesAPictureOfTheViewOpenGl3)
{
	// (after the legacy OpenGL driver in the same process: the static programs of the engine, the wind tree's of the test
	// scene among them, built by a driver object before this one)
	checkASaveWritesAPictureOfTheView(ViewportOpenGl3, s_TestScene);
}

TEST(CUTMtledThumbnail, aSaveWritesAPictureOfTheViewDirect3d)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "Direct3D is a Windows driver";
#endif
	checkASaveWritesAPictureOfTheView(ViewportDirect3d, s_TestScene);
}

// A session without a view (the window never shown): the save keeps the file's thumbnail and says so, as information
// in the Messages of the scene, once, and the save succeeds
TEST(CUTMtledThumbnail, withoutAViewTheThumbnailStaysAndTheMessagesSaySo)
{
	CEditorFixture f;
	const QString scene = copyOf(f, "nel/tools/3d/pipeline_max/test_scene/test_scene.max", "max/test_scene.max");
	f.Project.writeConfig();
	const TBytes before = summaryOf(scene);
	OPEN_OR_FAIL(f, "max/test_scene.max");
	ASSERT_FALSE(f.viewReady());
	NLMTLDOC::TSceneNodeId renamed = NLMTLDOC::NoSceneNode;
	ASSERT_TRUE(renameANode(f.document(), "thumbnail_once", renamed));
	QString error;
	ASSERT_TRUE(f.controller()->saveActive(error)) << error.toStdString();
	EXPECT_TRUE(summaryOf(scene) == before);
	const QString note = f.active()->thumbnailNote();
	EXPECT_TRUE(note.startsWith("the thumbnail of the file was kept as it was")) << note.toStdString();
	CMessagesPanel *panel = f.window()->messagesPanel();
	EXPECT_EQ(1, informationAbout(panel, "The thumbnail of the file was kept as it was"));
	ASSERT_TRUE(f.document()->renameSceneNode(renamed, "thumbnail_twice", &error)) << error.toStdString();
	ASSERT_TRUE(f.controller()->saveActive(error)) << error.toStdString();
	EXPECT_TRUE(summaryOf(scene) == before);
	EXPECT_EQ(1, informationAbout(panel, "The thumbnail of the file was kept as it was")) << "said once";
}

#endif // NL_MTLED_WITH_MAX
