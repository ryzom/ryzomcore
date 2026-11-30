/**
 * \file ut_texture_browser.test.cpp
 * \brief Tests of the texture model and browser, the thumbnail provider and the Select Texture dialog.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <stdexcept>

#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollBar>
#include <QSortFilterProxyModel>
#include <QLabel>
#include <QPlainTextEdit>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>

#include "test_images.h"
#include "test_support.h"
#include "widgets/texture_browser.h"
#include "widgets/texture_select_dialog.h"
#include "widgets/thumbnail_cache.h"
#include "widgets/thumbnail_provider.h"

using namespace NLMTLUI;
using namespace NLMTLTEST;

namespace {

/// Runs the event loop until the condition holds; \return false after the time is up
bool waitFor(const std::function<bool()> &condition, int timeoutMs = 15000)
{
	QElapsedTimer timer;
	timer.start();
	while (!condition())
	{
		if (timer.elapsed() > timeoutMs)
			return false;
		QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
	}
	return true;
}

/// A thumbnail of one colour, the result of a test loader
SThumbnail flatThumbnail(const QColor &color = QColor(10, 120, 200))
{
	SThumbnail thumbnail;
	thumbnail.Image = QImage(32, 32, QImage::Format_RGBA8888);
	thumbnail.Image.fill(color);
	thumbnail.SourceSize = QSize(64, 64);
	return thumbnail;
}

/// A folder of picture files made for a test
QString makeFolder(const CScratchDir &dir, const QString &name, const QStringList &files)
{
	const QString path = dir.file(name);
	QDir().mkpath(path);
	int seed = 0;
	for (const QString &file : files)
	{
		const QString suffix = QFileInfo(file).suffix().toLower();
		if (suffix == QLatin1String("png"))
			writePng(QDir(path).filePath(file), 40 + seed, 30, seed);
		else if (suffix == QLatin1String("tga"))
			writeTga(QDir(path).filePath(file), 40 + seed, 30, seed);
		else if (suffix == QLatin1String("dds"))
			writeDxt1Dds(QDir(path).filePath(file), 16, 16, quint16(0x1234 + seed));
		else
			writeBytes(QDir(path).filePath(file), QByteArray("not a picture"));
		++seed;
	}
	return QDir::cleanPath(path);
}

/// The settings of the dialog in memory
class CMemorySettings : public ITextureDialogSettings
{
public:
	QByteArray dialogGeometry() const override { return Geometry; }
	void setDialogGeometry(const QByteArray &geometry) override { Geometry = geometry; }
	QString lastFolder() const override { return Folder; }
	void setLastFolder(const QString &absoluteFolder) override { Folder = absoluteFolder; }
	QString lastGroup() const override { return Group; }
	void setLastGroup(const QString &group) override { Group = group; }

	QByteArray Geometry;
	QString Folder;
	QString Group;
};

/// What a double click on an item does, as the platform sends it
void doubleClick(QWidget *viewport, const QPoint &pos)
{
	mousePress(viewport, pos);
	mouseRelease(viewport, pos);
	sendMouse(viewport, QEvent::MouseButtonDblClick, pos, Qt::LeftButton, Qt::LeftButton);
	mouseRelease(viewport, pos);
}

} // namespace

TEST(CUTMtlTextureModel, listsTheTextureFilesOfAFolderByName)
{
	CScratchDir dir;
	const QString folder = makeFolder(dir, QStringLiteral("tex"), QStringList() << QStringLiteral("b.png") << QStringLiteral("A.tga") << QStringLiteral("c.dds") << QStringLiteral("notes.txt") << QStringLiteral("model.max") << QStringLiteral("d.JPG") << QStringLiteral("e.jpeg"));
	QDir().mkpath(folder + QStringLiteral("/sub.png"));

	CThumbnailProvider provider([](const QString &) { return flatThumbnail(); }, 1);
	CTextureListModel model(&provider);
	ASSERT_TRUE(model.setDirectory(folder));
	EXPECT_EQ(folder, model.directory());

	QStringList names;
	for (int row = 0; row < model.rowCount(); ++row)
	{
		names << model.index(row, 0).data(Qt::DisplayRole).toString();
		EXPECT_TRUE(QDir::isAbsolutePath(model.filePath(row)));
		EXPECT_EQ(model.filePath(row), model.index(row, 0).data(CTextureListModel::FilePathRole).toString());
		EXPECT_EQ(folder + QLatin1Char('/') + names.last(), model.filePath(row));
	}
	EXPECT_EQ((QStringList() << QStringLiteral("A.tga") << QStringLiteral("b.png") << QStringLiteral("c.dds") << QStringLiteral("d.JPG") << QStringLiteral("e.jpeg")), names) << "textures only, by name without regard to case";
	EXPECT_EQ(1, model.rowOfFile(folder + QStringLiteral("/b.png")));
	EXPECT_EQ(-1, model.rowOfFile(folder + QStringLiteral("/notes.txt")));
	EXPECT_EQ(QString(), model.filePath(99));
	EXPECT_TRUE(CTextureListModel::isSupportedFile(QStringLiteral("x.TGA")));
	EXPECT_FALSE(CTextureListModel::isSupportedFile(QStringLiteral("x.bmp")));
}

TEST(CUTMtlTextureModel, aFolderThatIsNotAbsoluteOrDoesNotExistIsAnError)
{
	CThumbnailProvider provider([](const QString &) { return flatThumbnail(); }, 1);
	CTextureListModel model(&provider);
	QStringList errors;
	QObject::connect(&model, &CTextureListModel::errorOccurred, [&errors](const QString &message) { errors << message; });

	EXPECT_FALSE(model.setDirectory(QStringLiteral("textures/relative")));
	ASSERT_EQ(1, errors.size());
	EXPECT_TRUE(errors[0].contains(QStringLiteral("textures/relative")));
	EXPECT_TRUE(errors[0].contains(QStringLiteral("absolute")));
	EXPECT_EQ(0, model.rowCount());
	EXPECT_TRUE(model.directory().isEmpty());

	CScratchDir dir;
	EXPECT_FALSE(model.setDirectory(dir.file(QStringLiteral("missing"))));
	EXPECT_EQ(2, errors.size());
	EXPECT_EQ(0, model.rowCount());
}

TEST(CUTMtlTextureModel, aThumbnailIsMadeWhenAViewAsksForItAndNotBefore)
{
	CScratchDir dir;
	const QString folder = makeFolder(dir, QStringLiteral("tex"), QStringList() << QStringLiteral("a.png") << QStringLiteral("b.png") << QStringLiteral("c.png") << QStringLiteral("d.png") << QStringLiteral("e.png"));
	std::atomic<int> calls(0);
	QStringList made;
	std::mutex lock;
	CThumbnailProvider provider(
	    [&](const QString &file) {
		    ++calls;
		    std::lock_guard<std::mutex> guard(lock);
		    made << QFileInfo(file).fileName();
		    return flatThumbnail();
	    },
	    2);
	CTextureListModel model(&provider);
	ASSERT_TRUE(model.setDirectory(folder));

	// nothing is made for a list that nobody looks at
	QCoreApplication::processEvents();
	EXPECT_EQ(0, calls.load());

	EXPECT_TRUE(model.index(2, 0).data(Qt::DecorationRole).value<QPixmap>().isNull()) << "an empty picture until it is made";
	ASSERT_TRUE(waitFor([&]() { return model.loadedCount() == 1; }));
	EXPECT_EQ(1, calls.load());
	EXPECT_EQ(QStringLiteral("c.png"), made.value(0));
	EXPECT_TRUE(model.index(2, 0).data(CTextureListModel::LoadedRole).toBool());
	EXPECT_FALSE(model.index(0, 0).data(CTextureListModel::LoadedRole).toBool());
	const QPixmap pixmap = model.index(2, 0).data(Qt::DecorationRole).value<QPixmap>();
	EXPECT_FALSE(pixmap.isNull());
	EXPECT_EQ(QSize(32, 32), pixmap.size());

	// asking again does not make it again
	model.index(2, 0).data(Qt::DecorationRole);
	model.index(2, 0).data(CTextureListModel::ThumbnailRole);
	QCoreApplication::processEvents();
	EXPECT_EQ(1, calls.load());
	EXPECT_TRUE(model.index(2, 0).data(Qt::ToolTipRole).toString().contains(QStringLiteral("64 x 64")));
}

TEST(CUTMtlTextureModel, changingTheFolderCancelsTheWorkOfTheOldOne)
{
	CScratchDir dir;
	QStringList first;
	for (int i = 0; i < 10; ++i)
		first << QStringLiteral("a%1.png").arg(i);
	const QString folderA = makeFolder(dir, QStringLiteral("a"), first);
	const QString folderB = makeFolder(dir, QStringLiteral("b"), QStringList() << QStringLiteral("x.png") << QStringLiteral("y.png") << QStringLiteral("z.png"));

	// one worker that is held at the first file it is given
	std::mutex lock;
	std::condition_variable opened;
	bool open = false;
	std::atomic<bool> started(false);
	std::atomic<int> calls(0);
	QStringList files;
	CThumbnailProvider provider(
	    [&](const QString &file) {
		    ++calls;
		    {
			    std::lock_guard<std::mutex> guard(lock);
			    files << QFileInfo(file).fileName();
		    }
		    started = true;
		    std::unique_lock<std::mutex> hold(lock);
		    opened.wait(hold, [&]() { return open; });
		    return flatThumbnail();
	    },
	    1);
	CTextureListModel model(&provider);
	std::vector<quint64> delivered;
	QObject::connect(&provider, &CThumbnailProvider::thumbnailReady, [&delivered](quint64 generation, const QString &, const SThumbnail &) { delivered.push_back(generation); });

	ASSERT_TRUE(model.setDirectory(folderA));
	const quint64 generationA = model.generation();
	for (int row = 0; row < model.rowCount(); ++row)
		model.index(row, 0).data(Qt::DecorationRole); // the view shows them all
	ASSERT_TRUE(waitFor([&]() { return started.load(); }));
	EXPECT_EQ(1, calls.load()) << "one worker, held at its first file";

	// the folder changes while one file is being made and nine wait
	ASSERT_TRUE(model.setDirectory(folderB));
	EXPECT_NE(generationA, model.generation());
	{
		std::lock_guard<std::mutex> guard(lock);
		open = true;
	}
	opened.notify_all();
	ASSERT_TRUE(provider.waitForIdle(10000));
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();

	EXPECT_EQ(1, calls.load()) << "the nine files that waited were never made";
	EXPECT_TRUE(delivered.empty()) << "and the one that was running is not delivered to the list of another folder";
	EXPECT_EQ(0, model.loadedCount());

	// the new folder works
	for (int row = 0; row < model.rowCount(); ++row)
		model.index(row, 0).data(Qt::DecorationRole);
	ASSERT_TRUE(waitFor([&]() { return model.loadedCount() == 3; }));
	EXPECT_EQ(4, calls.load());
	for (quint64 generation : delivered)
		EXPECT_EQ(model.generation(), generation);
}

TEST(CUTMtlTextureModel, theNewestRequestIsServedFirst)
{
	CScratchDir dir;
	QStringList names;
	for (int i = 0; i < 6; ++i)
		names << QStringLiteral("f%1.png").arg(i);
	const QString folder = makeFolder(dir, QStringLiteral("tex"), names);

	std::mutex lock;
	std::condition_variable opened;
	bool open = false;
	std::atomic<bool> started(false);
	QStringList order;
	CThumbnailProvider provider(
	    [&](const QString &file) {
		    {
			    std::lock_guard<std::mutex> guard(lock);
			    order << QFileInfo(file).fileName();
		    }
		    started = true;
		    std::unique_lock<std::mutex> hold(lock);
		    opened.wait(hold, [&]() { return open; });
		    return flatThumbnail();
	    },
	    1);
	CTextureListModel model(&provider);
	ASSERT_TRUE(model.setDirectory(folder));
	model.index(0, 0).data(Qt::DecorationRole);
	ASSERT_TRUE(waitFor([&]() { return started.load(); }));
	// while the first is held, the view scrolls and asks for 1, 2, 3, 4, 5 in turn: the last is on the screen
	for (int row = 1; row < 6; ++row)
		model.index(row, 0).data(Qt::DecorationRole);
	{
		std::lock_guard<std::mutex> guard(lock);
		open = true;
	}
	opened.notify_all();
	ASSERT_TRUE(waitFor([&]() { return model.loadedCount() == 6; }));
	EXPECT_EQ((QStringList() << QStringLiteral("f0.png") << QStringLiteral("f5.png") << QStringLiteral("f4.png") << QStringLiteral("f3.png") << QStringLiteral("f2.png") << QStringLiteral("f1.png")), order);
}

TEST(CUTMtlTextureModel, aLoaderThatThrowsGivesABrokenThumbnailAndTheProgramGoesOn)
{
	CScratchDir dir;
	const QString folder = makeFolder(dir, QStringLiteral("tex"), QStringList() << QStringLiteral("a.png"));
	CThumbnailProvider provider([](const QString &) -> SThumbnail { throw std::runtime_error("the loader failed"); }, 1);
	CTextureListModel model(&provider);
	ASSERT_TRUE(model.setDirectory(folder));
	model.index(0, 0).data(Qt::DecorationRole);
	ASSERT_TRUE(waitFor([&]() { return model.loadedCount() == 1; }));
	EXPECT_TRUE(model.index(0, 0).data(CTextureListModel::BrokenRole).toBool());
	EXPECT_TRUE(model.index(0, 0).data(Qt::ToolTipRole).toString().contains(QStringLiteral("the loader failed")));
}

TEST(CUTMtlTextureModel, brokenFilesAreMarkedWithTheirReason)
{
	CScratchDir dir;
	const QString folder = makeFolder(dir, QStringLiteral("tex"), QStringList() << QStringLiteral("good.png") << QStringLiteral("bad.png"));
	ASSERT_TRUE(writeBytes(folder + QStringLiteral("/bad.png"), QByteArray("this is not a picture, whatever the name says")));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CThumbnailProvider provider(&cache, 2);
	CTextureListModel model(&provider);
	ASSERT_TRUE(model.setDirectory(folder));
	for (int row = 0; row < model.rowCount(); ++row)
		model.index(row, 0).data(Qt::DecorationRole);
	ASSERT_TRUE(waitFor([&]() { return model.loadedCount() == 2; }));

	const QModelIndex bad = model.index(model.rowOfFile(folder + QStringLiteral("/bad.png")), 0);
	const QModelIndex good = model.index(model.rowOfFile(folder + QStringLiteral("/good.png")), 0);
	EXPECT_TRUE(bad.data(CTextureListModel::BrokenRole).toBool());
	EXPECT_FALSE(good.data(CTextureListModel::BrokenRole).toBool());
	EXPECT_FALSE(bad.data(Qt::DecorationRole).value<QPixmap>().isNull()) << "the broken picture";
	const QString tip = bad.data(Qt::ToolTipRole).toString();
	EXPECT_TRUE(tip.contains(QStringLiteral("bad.png")));
	EXPECT_TRUE(tip.contains(QStringLiteral("cannot be read"))) << qPrintable(tip);
	const QPixmap pixmap = good.data(Qt::DecorationRole).value<QPixmap>();
	EXPECT_EQ(QSize(40 + 0, 30), pixmap.size()) << "the thumbnail of a small picture is the picture";
}

TEST(CUTMtlTextureBrowser, filterNarrowsTheGrid)
{
	CScratchDir dir;
	const QString folder = makeFolder(dir, QStringLiteral("tex"), QStringList() << QStringLiteral("wall_stone.png") << QStringLiteral("wall_brick.tga") << QStringLiteral("floor.png") << QStringLiteral("Roof_wall.dds"));
	CThumbnailProvider provider([](const QString &) { return flatThumbnail(); }, 1);
	CTextureBrowser browser(&provider);
	ASSERT_TRUE(browser.setDirectory(folder));
	EXPECT_EQ(4, browser.fileCount());
	browser.setNameFilter(QStringLiteral("wall"));
	EXPECT_EQ(3, browser.fileCount());
	browser.setNameFilter(QStringLiteral("STONE"));
	EXPECT_EQ(1, browser.fileCount()) << "the filter does not mind the case";
	EXPECT_FALSE(browser.selectFile(folder + QStringLiteral("/floor.png"))) << "a hidden file cannot be selected";
	EXPECT_TRUE(browser.selectFile(folder + QStringLiteral("/wall_stone.png")));
	browser.setNameFilter(QString());
	EXPECT_EQ(4, browser.fileCount());
	EXPECT_EQ(QString(), browser.nameFilter());
}

TEST(CUTMtlTextureBrowser, theSelectedFileIsAnAbsolutePath)
{
	CScratchDir dir;
	const QString folder = makeFolder(dir, QStringLiteral("tex"), QStringList() << QStringLiteral("a.png") << QStringLiteral("b.png"));
	CThumbnailProvider provider([](const QString &) { return flatThumbnail(); }, 1);
	CTextureBrowser browser(&provider);
	QStringList changes;
	QStringList activated;
	QObject::connect(&browser, &CTextureBrowser::currentFileChanged, [&changes](const QString &path) { changes << path; });
	QObject::connect(&browser, &CTextureBrowser::fileActivated, [&activated](const QString &path) { activated << path; });
	ASSERT_TRUE(browser.setDirectory(folder));
	EXPECT_EQ(QString(), browser.selectedFile());

	ASSERT_TRUE(browser.selectFile(folder + QStringLiteral("/b.png")));
	EXPECT_EQ(folder + QStringLiteral("/b.png"), browser.selectedFile());
	EXPECT_TRUE(QDir::isAbsolutePath(browser.selectedFile()));
	EXPECT_EQ(QStringList() << folder + QStringLiteral("/b.png"), changes);

	keyClick(&browser, Qt::Key_Return);
	EXPECT_EQ(QStringList() << folder + QStringLiteral("/b.png"), activated) << "Enter chooses the selected file";
	EXPECT_FALSE(browser.selectFile(folder + QStringLiteral("/missing.png")));
}

TEST(CUTMtlTextureBrowser, selectionIsClearedWhenTheFolderChanges)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a.png"));
	const QString b = makeFolder(dir, QStringLiteral("b"), QStringList() << QStringLiteral("b.png"));
	CThumbnailProvider provider([](const QString &) { return flatThumbnail(); }, 1);
	CTextureBrowser browser(&provider);
	QStringList changes;
	QObject::connect(&browser, &CTextureBrowser::currentFileChanged, [&changes](const QString &path) { changes << path; });
	browser.setDirectory(a);
	ASSERT_TRUE(browser.selectFile(a + QStringLiteral("/a.png")));
	browser.setDirectory(b);
	EXPECT_EQ(QString(), browser.selectedFile());
	EXPECT_EQ(b, browser.directory());
	// the selection went with the folder, and the browser says so
	EXPECT_EQ(QStringList() << a + QStringLiteral("/a.png") << QString(), changes);
}

TEST(CUTMtlTextureBrowser, doubleClickChoosesTheFileUnderThePointer)
{
	CScratchDir dir;
	const QString folder = makeFolder(dir, QStringLiteral("tex"), QStringList() << QStringLiteral("a.png") << QStringLiteral("b.png") << QStringLiteral("c.png"));
	CThumbnailProvider provider([](const QString &) { return flatThumbnail(); }, 1);
	CTextureBrowser browser(&provider);
	QStringList activated;
	QObject::connect(&browser, &CTextureBrowser::fileActivated, [&activated](const QString &path) { activated << path; });
	browser.resize(600, 400);
	browser.show();
	ASSERT_TRUE(browser.setDirectory(folder));
	QCoreApplication::processEvents();

	const QModelIndex second = browser.filterModel()->index(1, 0);
	ASSERT_TRUE(waitFor([&]() { return !browser.visualRect(second).isEmpty(); })) << "the grid is laid out";
	const QRect cell = browser.visualRect(second);
	doubleClick(browser.viewport(), cell.center());
	EXPECT_EQ(QStringList() << folder + QStringLiteral("/b.png"), activated);
	EXPECT_EQ(folder + QStringLiteral("/b.png"), browser.selectedFile());

	// the cells are the 144 x 160 of the 2016 grid
	EXPECT_EQ(CTextureBrowser::cellSize(), cell.size());
	EXPECT_EQ(QSize(144, 160), CTextureBrowser::cellSize());
}

TEST(CUTMtlTextureSelectDialog, listsTheFoldersAndShowsTheFirst)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png") << QStringLiteral("a2.png"));
	const QString b = makeFolder(dir, QStringLiteral("b"), QStringList() << QStringLiteral("b1.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("stuff/a/"), a } << STextureFolder { QStringLiteral("stuff/b/"), b });

	ASSERT_EQ(2, dialog.folderRowCount());
	EXPECT_EQ(QStringLiteral("stuff/a/"), dialog.folderText(0));
	EXPECT_EQ(QStringLiteral("stuff/b/"), dialog.folderText(1));
	EXPECT_EQ(0, dialog.currentFolderRow()) << "the first folder is shown";
	EXPECT_EQ(a, dialog.currentDirectory());
	EXPECT_EQ(2, dialog.browser()->fileCount());

	dialog.setCurrentFolderRow(1);
	EXPECT_EQ(b, dialog.currentDirectory());
	EXPECT_EQ(1, dialog.browser()->fileCount());
	EXPECT_EQ(QStringLiteral("Select Texture"), dialog.windowTitle());
	EXPECT_EQ(-1, dialog.browseRow());
}

TEST(CUTMtlTextureSelectDialog, browseEntryOpensAFolderTreeUnderTheBase)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png"));
	const QString base = makeFolder(dir, QStringLiteral("graphics"), QStringList() << QStringLiteral("root.png"));
	const QString deep = makeFolder(dir, QStringLiteral("graphics/stuff/deep"), QStringList() << QStringLiteral("d1.png") << QStringLiteral("d2.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a });
	dialog.setBrowseBase(base, QStringLiteral("Other folder..."));
	dialog.show();
	QCoreApplication::processEvents();

	ASSERT_EQ(2, dialog.folderRowCount());
	EXPECT_EQ(1, dialog.browseRow());
	EXPECT_EQ(QStringLiteral("Other folder..."), dialog.folderText(1));
	EXPECT_EQ(QDir::cleanPath(base), dialog.browseBase());
	EXPECT_FALSE(dialog.folderTree()->isVisibleTo(&dialog)) << "the tree is there when the entry is chosen";

	dialog.setCurrentFolderRow(1);
	EXPECT_TRUE(dialog.folderTree()->isVisibleTo(&dialog));
	EXPECT_EQ(base, dialog.currentDirectory()) << "the base folder is shown first";

	QFileSystemModel *model = qobject_cast<QFileSystemModel *>(dialog.folderTree()->model());
	ASSERT_NE(nullptr, model);
	const QModelIndex deepIndex = model->index(deep);
	ASSERT_TRUE(deepIndex.isValid());
	dialog.folderTree()->setCurrentIndex(deepIndex);
	EXPECT_EQ(deep, dialog.currentDirectory()) << "a folder of the tree is shown";
	EXPECT_EQ(2, dialog.browser()->fileCount());

	dialog.setCurrentFolderRow(0);
	EXPECT_EQ(a, dialog.currentDirectory());
	EXPECT_FALSE(dialog.folderTree()->isVisibleTo(&dialog));

	// without a base there is no entry
	dialog.setBrowseBase(QString());
	EXPECT_EQ(1, dialog.folderRowCount());
	EXPECT_EQ(-1, dialog.browseRow());
}

TEST(CUTMtlTextureSelectDialog, doubleClickChoosesAndTheResultIsAnAbsolutePath)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png") << QStringLiteral("a2.png") << QStringLiteral("a3.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a });
	dialog.show();
	QCoreApplication::processEvents();
	EXPECT_EQ(QString(), dialog.selectedFile());

	CTextureBrowser *browser = dialog.browser();
	const QModelIndex third = browser->filterModel()->index(2, 0);
	ASSERT_TRUE(waitFor([&]() { return !browser->visualRect(third).isEmpty(); })) << "the grid is laid out";
	const QRect cell = browser->visualRect(third);
	doubleClick(browser->viewport(), cell.center());

	EXPECT_EQ(QDialog::Accepted, dialog.result());
	EXPECT_FALSE(dialog.isVisible());
	EXPECT_EQ(a + QStringLiteral("/a3.png"), dialog.selectedFile());
	EXPECT_TRUE(QDir::isAbsolutePath(dialog.selectedFile()));
	EXPECT_TRUE(QFileInfo(dialog.selectedFile()).isFile());
}

TEST(CUTMtlTextureSelectDialog, aSingleClickEnablesSelectForTheFileUnderThePointer)
{
	// A mouse press moves the current item before it selects it: the button follows the selection
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png") << QStringLiteral("a2.png") << QStringLiteral("a3.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a });
	dialog.show();
	QCoreApplication::processEvents();
	EXPECT_FALSE(dialog.selectButton()->isEnabled());

	CTextureBrowser *browser = dialog.browser();
	const QModelIndex second = browser->filterModel()->index(1, 0);
	ASSERT_TRUE(waitFor([&]() { return !browser->visualRect(second).isEmpty(); })) << "the grid is laid out";
	const QPoint at = browser->visualRect(second).center();
	mousePress(browser->viewport(), at);
	EXPECT_TRUE(dialog.selectButton()->isEnabled()) << "the press selects";
	mouseRelease(browser->viewport(), at);
	EXPECT_TRUE(dialog.selectButton()->isEnabled());
	EXPECT_EQ(a + QStringLiteral("/a2.png"), browser->selectedFile());
	EXPECT_TRUE(dialog.isVisible()) << "a single click does not choose";

	// another file by a click, then Select
	const QModelIndex third = browser->filterModel()->index(2, 0);
	const QPoint other = browser->visualRect(third).center();
	mousePress(browser->viewport(), other);
	mouseRelease(browser->viewport(), other);
	ASSERT_TRUE(dialog.selectButton()->isEnabled());
	dialog.selectButton()->click();
	EXPECT_EQ(QDialog::Accepted, dialog.result());
	EXPECT_EQ(a + QStringLiteral("/a3.png"), dialog.selectedFile());
}

TEST(CUTMtlTextureSelectDialog, selectNeedsASelectionAndCancelLeavesNothing)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png") << QStringLiteral("a2.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));

	{
		CTextureSelectDialog dialog(&cache);
		dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a });
		dialog.show();
		EXPECT_FALSE(dialog.selectButton()->isEnabled());
		dialog.selectButton()->click();
		EXPECT_TRUE(dialog.isVisible()) << "nothing to select yet";
		EXPECT_TRUE(dialog.selectButton()->isDefault());

		ASSERT_TRUE(dialog.browser()->selectFile(a + QStringLiteral("/a2.png")));
		EXPECT_TRUE(dialog.selectButton()->isEnabled());
		dialog.selectButton()->click();
		EXPECT_EQ(QDialog::Accepted, dialog.result());
		EXPECT_EQ(a + QStringLiteral("/a2.png"), dialog.selectedFile());
	}
	{
		CTextureSelectDialog dialog(&cache);
		dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a });
		dialog.show();
		dialog.browser()->selectFile(a + QStringLiteral("/a1.png"));
		dialog.cancelButton()->click();
		EXPECT_EQ(QDialog::Rejected, dialog.result());
		EXPECT_EQ(QString(), dialog.selectedFile());
	}
}

TEST(CUTMtlTextureSelectDialog, filterFieldNarrowsTheThumbnails)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("stone_a.png") << QStringLiteral("stone_b.png") << QStringLiteral("grass.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a });
	EXPECT_EQ(3, dialog.browser()->fileCount());
	dialog.filterEdit()->setText(QStringLiteral("stone"));
	EXPECT_EQ(2, dialog.browser()->fileCount());
	dialog.filterEdit()->clear();
	EXPECT_EQ(3, dialog.browser()->fileCount());
}

TEST(CUTMtlTextureSelectDialog, rememberSizeAndLastFolderThroughTheSettings)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png"));
	const QString b = makeFolder(dir, QStringLiteral("b"), QStringList() << QStringLiteral("b1.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CMemorySettings settings;
	const QList<STextureFolder> folders = QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a } << STextureFolder { QStringLiteral("b/"), b };

	{
		CTextureSelectDialog dialog(&cache);
		dialog.setFolders(folders);
		dialog.setSettings(&settings);
		EXPECT_EQ(a, dialog.currentDirectory()) << "no last folder yet: the first one";
		dialog.show();
		dialog.setCurrentFolderRow(1);
		dialog.resize(777, 555);
		QCoreApplication::processEvents();
		dialog.cancelButton()->click();
	}
	EXPECT_FALSE(settings.Geometry.isEmpty()) << "the size was handed to the settings when the dialog closed";
	EXPECT_EQ(b, settings.Folder);

	// settings before the folders, folders before the settings: the same
	for (int order = 0; order < 2; ++order)
	{
		SCOPED_TRACE(order);
		CTextureSelectDialog dialog(&cache);
		if (order == 0)
		{
			dialog.setSettings(&settings);
			dialog.setFolders(folders);
		}
		else
		{
			dialog.setFolders(folders);
			dialog.setSettings(&settings);
		}
		EXPECT_EQ(b, dialog.currentDirectory()) << "the folder shown last";
		EXPECT_EQ(1, dialog.currentFolderRow());
		dialog.show();
		QCoreApplication::processEvents();
		EXPECT_EQ(777, dialog.width());
		EXPECT_EQ(555, dialog.height());
	}
}

TEST(CUTMtlTextureSelectDialog, aLastFolderThatIsNotInTheListIsIgnored)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png"));
	const QString elsewhere = makeFolder(dir, QStringLiteral("elsewhere"), QStringList() << QStringLiteral("e1.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CMemorySettings settings;
	settings.Folder = elsewhere;
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a });
	dialog.setSettings(&settings);
	EXPECT_EQ(a, dialog.currentDirectory());

	// a last folder that no longer exists
	settings.Folder = dir.file(QStringLiteral("gone"));
	CTextureSelectDialog again(&cache);
	again.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a });
	again.setSettings(&settings);
	EXPECT_EQ(a, again.currentDirectory());
}

TEST(CUTMtlTextureSelectDialog, currentFileSelectsItsFolderAndItself)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png"));
	const QString b = makeFolder(dir, QStringLiteral("b"), QStringList() << QStringLiteral("b1.png") << QStringLiteral("b2.png"));
	const QString base = makeFolder(dir, QStringLiteral("graphics"), QStringList());
	const QString under = makeFolder(dir, QStringLiteral("graphics/sub/deeper"), QStringList() << QStringLiteral("u1.png"));
	const QString elsewhere = makeFolder(dir, QStringLiteral("elsewhere"), QStringList() << QStringLiteral("x1.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a } << STextureFolder { QStringLiteral("b/"), b });
	dialog.setBrowseBase(base);

	dialog.setCurrentFile(b + QStringLiteral("/b2.png"));
	EXPECT_EQ(b, dialog.currentDirectory());
	EXPECT_EQ(1, dialog.currentFolderRow());
	EXPECT_EQ(b + QStringLiteral("/b2.png"), dialog.browser()->selectedFile());

	dialog.setCurrentFile(under + QStringLiteral("/u1.png"));
	EXPECT_EQ(under, dialog.currentDirectory());
	EXPECT_EQ(dialog.browseRow(), dialog.currentFolderRow()) << "a folder under the base is found in the tree";
	EXPECT_EQ(under + QStringLiteral("/u1.png"), dialog.browser()->selectedFile());

	// a folder that has no place in the dialog is still shown
	dialog.setCurrentFile(elsewhere + QStringLiteral("/x1.png"));
	EXPECT_EQ(elsewhere, dialog.currentDirectory());
	EXPECT_EQ(elsewhere + QStringLiteral("/x1.png"), dialog.browser()->selectedFile());
}

TEST(CUTMtlTextureSelectDialog, aFolderThatIsGoneShowsAnErrorAndAnEmptyGrid)
{
	CScratchDir dir;
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("gone/"), dir.file(QStringLiteral("gone")) });
	EXPECT_EQ(0, dialog.browser()->fileCount());
	EXPECT_TRUE(dialog.currentDirectory().isEmpty());
	EXPECT_FALSE(dialog.selectButton()->isEnabled());
}

namespace {

/// The folders of two workspace projects (the model's first), one folder in both, a missing one, and a search path
QList<STextureFolder> groupedFolders(const QString &a, const QString &b, const QString &c, const QString &gone)
{
	QList<STextureFolder> folders;
	STextureFolder f;
	f.DisplayPath = QStringLiteral("stuff/a/");
	f.AbsolutePath = a;
	f.Group = QStringLiteral("common/alpha");
	f.ModelProject = true;
	f.Marks = QStringList() << QStringLiteral("map") << QStringLiteral("water");
	folders << f;
	f.DisplayPath = QStringLiteral("shared/");
	f.AbsolutePath = c;
	f.Marks = QStringList() << QStringLiteral("map");
	folders << f;
	f.Group = QStringLiteral("continents/beta");
	f.ModelProject = false;
	f.DisplayPath = QStringLiteral("stuff/b/");
	f.AbsolutePath = b;
	f.Marks = QStringList() << QStringLiteral("uncompressed");
	folders << f;
	f.DisplayPath = QStringLiteral("shared/");
	f.AbsolutePath = c;
	f.Marks = QStringList() << QStringLiteral("panoply");
	folders << f;
	f.DisplayPath = QStringLiteral("stuff/gone/");
	f.AbsolutePath = gone;
	f.Marks = QStringList() << QStringLiteral("map");
	f.Missing = true;
	f.ToolTip = QStringLiteral("This folder cannot be used: 'stuff/gone': folder 'gone' not found");
	folders << f;
	STextureFolder searchPath;
	searchPath.DisplayPath = QStringLiteral("cfg/");
	searchPath.AbsolutePath = c;
	searchPath.Group = QStringLiteral("Texture search paths of nel.cfg");
	folders << searchPath;
	return folders;
}

} // namespace

TEST(CUTMtlTextureSelectDialog, theFoldersOfTheWorkspaceInTheirGroups)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png"));
	const QString b = makeFolder(dir, QStringLiteral("b"), QStringList() << QStringLiteral("b1.png") << QStringLiteral("b2.png"));
	const QString c = makeFolder(dir, QStringLiteral("c"), QStringList() << QStringLiteral("c1.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(groupedFolders(a, b, c, dir.file(QStringLiteral("gone"))));
	dialog.show();
	QCoreApplication::processEvents();

	// the groups in the order given, the model's project first and marked
	EXPECT_EQ(dialog.groups(), QStringList() << QStringLiteral("common/alpha") << QStringLiteral("continents/beta") << QStringLiteral("Texture search paths of nel.cfg"));
	QTreeWidget *list = dialog.folderList();
	ASSERT_EQ(list->topLevelItemCount(), 3);
	EXPECT_EQ(list->topLevelItem(0)->text(1), QStringLiteral("this model's project"));
	EXPECT_TRUE(list->topLevelItem(0)->isExpanded());
	EXPECT_FALSE(list->topLevelItem(1)->isExpanded()) << "another project stays closed";
	EXPECT_EQ(list->topLevelItem(1)->text(1), QString());
	ASSERT_EQ(dialog.folderRowCount(), 6);
	EXPECT_EQ(dialog.folderText(0), QStringLiteral("stuff/a/"));
	EXPECT_EQ(dialog.folderMarks(0), QStringLiteral("map, water"));
	// a folder two projects name is under each
	EXPECT_EQ(dialog.folderGroup(1), QStringLiteral("common/alpha"));
	EXPECT_EQ(dialog.folderGroup(3), QStringLiteral("continents/beta"));
	// a missing folder says so, greyed, with the reason as tooltip
	EXPECT_EQ(dialog.folderMarks(4), QStringLiteral("map, missing"));
	EXPECT_TRUE(dialog.folderItem(4)->font(0).italic());
	EXPECT_TRUE(dialog.folderItem(4)->toolTip(0).contains(QStringLiteral("cannot be used"))) << dialog.folderItem(4)->toolTip(0).toStdString();
	// the first folder is shown
	EXPECT_EQ(dialog.currentFolderRow(), 0);
	EXPECT_EQ(dialog.currentDirectory(), a);

	// a folder of a closed group opens it
	dialog.setCurrentFolderRow(2);
	EXPECT_TRUE(list->topLevelItem(1)->isExpanded());
	EXPECT_EQ(dialog.currentDirectory(), b);
	EXPECT_EQ(dialog.browser()->fileCount(), 2);
	// a missing folder: the grid is empty and the status line says why
	dialog.setCurrentFolderRow(4);
	EXPECT_EQ(dialog.browser()->fileCount(), 0);
	EXPECT_EQ(dialog.currentFolderRow(), 4);

	// the filter of the folders: by folder, by mark, by project
	dialog.setCurrentFolderRow(0);
	list->topLevelItem(1)->setExpanded(false);
	dialog.folderFilterEdit()->setText(QStringLiteral("shared"));
	EXPECT_FALSE(dialog.isFolderRowHidden(1));
	EXPECT_FALSE(dialog.isFolderRowHidden(3));
	EXPECT_TRUE(dialog.isFolderRowHidden(0));
	EXPECT_TRUE(dialog.isFolderRowHidden(2));
	EXPECT_TRUE(dialog.isFolderRowHidden(5));
	EXPECT_TRUE(list->topLevelItem(1)->isExpanded()) << "a group with a match opens";
	dialog.folderFilterEdit()->setText(QStringLiteral("panoply"));
	EXPECT_FALSE(dialog.isFolderRowHidden(3));
	EXPECT_TRUE(dialog.isFolderRowHidden(1));
	dialog.folderFilterEdit()->setText(QStringLiteral("BETA"));
	EXPECT_FALSE(dialog.isFolderRowHidden(2));
	EXPECT_FALSE(dialog.isFolderRowHidden(4));
	EXPECT_TRUE(dialog.isFolderRowHidden(0));
	// cleared: everything again, the groups open as they were
	dialog.folderFilterEdit()->clear();
	for (int row = 0; row < dialog.folderRowCount(); ++row)
		EXPECT_FALSE(dialog.folderItem(row)->isHidden()) << row;
	EXPECT_TRUE(list->topLevelItem(0)->isExpanded());
	EXPECT_FALSE(list->topLevelItem(1)->isExpanded());

	// Refresh asks the application
	int refreshes = 0;
	QObject::connect(&dialog, &CTextureSelectDialog::refreshRequested, [&refreshes]() { ++refreshes; });
	dialog.refreshButton()->click();
	EXPECT_EQ(refreshes, 1);
	// new folders keep the folder and its group shown
	dialog.setCurrentFolderRow(3);
	ASSERT_TRUE(dialog.browser()->selectFile(c + QStringLiteral("/c1.png")));
	// the user's own open groups: beta closed, alpha open
	list->topLevelItem(1)->setExpanded(false);
	list->topLevelItem(0)->setExpanded(true);
	QList<STextureFolder> again = groupedFolders(a, b, c, dir.file(QStringLiteral("gone")));
	again.removeAt(0);
	// a file that appeared is listed
	makeFolder(dir, QStringLiteral("c"), QStringList() << QStringLiteral("c2.png"));
	const quint64 before = dialog.browser()->textureModel()->generation();
	dialog.replaceFolders(again);
	EXPECT_EQ(dialog.currentFolderRow(), 2) << "the shared folder of beta";
	EXPECT_EQ(dialog.folderGroup(dialog.currentFolderRow()), QStringLiteral("continents/beta"));
	EXPECT_EQ(dialog.currentDirectory(), c);
	EXPECT_EQ(dialog.browser()->textureModel()->generation(), before + 1) << "the folder is read once";
	EXPECT_EQ(dialog.browser()->fileCount(), 2);
	// the texture that was selected stays selected
	EXPECT_EQ(dialog.browser()->selectedFile(), c + QStringLiteral("/c1.png"));
	EXPECT_TRUE(dialog.selectButton()->isEnabled());
	// alpha stays open; beta opens as the group of the folder shown
	EXPECT_TRUE(list->topLevelItem(0)->isExpanded());
	EXPECT_TRUE(list->topLevelItem(1)->isExpanded());

	// with a filter of the folders: the groups the user had open come back when it is cleared
	list->topLevelItem(0)->setExpanded(false);
	dialog.folderFilterEdit()->setText(QStringLiteral("shared"));
	dialog.replaceFolders(again);
	dialog.folderFilterEdit()->clear();
	EXPECT_FALSE(list->topLevelItem(0)->isExpanded()) << "alpha was closed before the filter";
	EXPECT_TRUE(list->topLevelItem(1)->isExpanded());
}

TEST(CUTMtlTextureSelectDialog, notesAboveTheFoldersAndTheirDetails)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CTextureSelectDialog dialog(&cache);
	dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("a/"), a });
	dialog.show();
	QCoreApplication::processEvents();
	EXPECT_FALSE(dialog.notesLabel()->isVisible()) << "nothing to say";

	// no workspace: said once, the folders without groups
	dialog.setNotes(QStringList() << QStringLiteral("No build workspace: 'R:\\leveldesign\\workspace' does not exist."));
	EXPECT_TRUE(dialog.notesLabel()->isVisible());
	EXPECT_TRUE(dialog.notesLabel()->text().contains(QStringLiteral("does not exist")));
	EXPECT_FALSE(dialog.notesLabel()->text().contains(QStringLiteral("Show them")));
	EXPECT_TRUE(dialog.groups().isEmpty());
	EXPECT_EQ(dialog.folderText(0), QStringLiteral("a/"));

	// entries not understood: the count, and each with its file and line under the link
	const QStringList details = QStringList() << QStringLiteral("continents/fyros/directories.py:57: MapSourceDirectories: \"stuff/\" + EcosystemName: EcosystemName is unknown: this file does not assign it before line 57")
	                                          << QStringLiteral("continents/fyros/directories.py:73: WaterMapSourceDirectories: ...");
	dialog.setNotes(QStringList() << QStringLiteral("2 entries of the build workspace were not understood and left out."), details);
	EXPECT_TRUE(dialog.notesLabel()->text().contains(QStringLiteral("Show them")));
	EXPECT_TRUE(dialog.notesLabel()->toolTip().contains(QStringLiteral("directories.py:57"))) << dialog.notesLabel()->toolTip().toStdString();
	EXPECT_FALSE(dialog.notesDetails()->isVisible());
	emit dialog.notesLabel()->linkActivated(QStringLiteral("details"));
	EXPECT_TRUE(dialog.notesDetails()->isVisible());
	EXPECT_TRUE(dialog.notesDetails()->toPlainText().contains(QStringLiteral("directories.py:73")));
	EXPECT_TRUE(dialog.notesLabel()->text().contains(QStringLiteral("Hide them")));
	emit dialog.notesLabel()->linkActivated(QStringLiteral("details"));
	EXPECT_FALSE(dialog.notesDetails()->isVisible());
}

TEST(CUTMtlTextureSelectDialog, theGroupOfTheShownFolderIsInViewWithItsHeader)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	// many projects of one folder each, the model's first
	QList<STextureFolder> folders;
	for (int i = 0; i < 60; ++i)
	{
		STextureFolder f;
		f.DisplayPath = QStringLiteral("stuff/a/");
		f.AbsolutePath = a;
		f.Group = QStringLiteral("continents/project_%1").arg(i, 2, 10, QLatin1Char('0'));
		f.ModelProject = i == 0;
		folders << f;
	}
	for (int chosen : { 0, 40 })
	{
		SCOPED_TRACE(chosen);
		CTextureSelectDialog dialog(&cache);
		dialog.setFolders(folders);
		// placed before the dialog is shown, when the list has no size of its own yet
		dialog.setCurrentFolderRow(chosen);
		dialog.resize(900, 500);
		dialog.show();
		QCoreApplication::processEvents();
		QTreeWidget *list = dialog.folderList();
		QTreeWidgetItem *item = dialog.folderItem(chosen);
		ASSERT_TRUE(item && item->parent());
		const QRect viewport = list->viewport()->rect();
		const QRect header = list->visualItemRect(item->parent());
		const QRect row = list->visualItemRect(item);
		EXPECT_TRUE(viewport.contains(header)) << "the header of the group, with its mark";
		EXPECT_TRUE(viewport.contains(row));
		if (chosen == 0)
			EXPECT_EQ(list->verticalScrollBar()->value(), 0) << "the model's project is at the top";
	}
}

TEST(CUTMtlTextureSelectDialog, theGroupShownLastIsRemembered)
{
	CScratchDir dir;
	const QString a = makeFolder(dir, QStringLiteral("a"), QStringList() << QStringLiteral("a1.png"));
	const QString b = makeFolder(dir, QStringLiteral("b"), QStringList() << QStringLiteral("b1.png"));
	const QString c = makeFolder(dir, QStringLiteral("c"), QStringList() << QStringLiteral("c1.png"));
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));
	CMemorySettings settings;
	const QList<STextureFolder> folders = groupedFolders(a, b, c, dir.file(QStringLiteral("gone")));
	{
		CTextureSelectDialog dialog(&cache);
		dialog.setFolders(folders);
		dialog.setSettings(&settings);
		dialog.setCurrentFolderRow(3);
		dialog.cancelButton()->click();
	}
	EXPECT_EQ(settings.Folder, c);
	EXPECT_EQ(settings.Group, QStringLiteral("continents/beta"));
	{
		// the shared folder is in both projects: the one of the settings
		CTextureSelectDialog dialog(&cache);
		dialog.setFolders(folders);
		dialog.setSettings(&settings);
		EXPECT_EQ(dialog.currentFolderRow(), 3);
		EXPECT_TRUE(dialog.folderList()->topLevelItem(1)->isExpanded());
	}
	{
		// the file of the slot in that folder, without a group: where it comes first, the model's project
		settings.Group.clear();
		CTextureSelectDialog dialog(&cache);
		dialog.setFolders(folders);
		dialog.setSettings(&settings);
		dialog.setCurrentFile(c + QStringLiteral("/c1.png"));
		EXPECT_EQ(dialog.currentFolderRow(), 1);
		EXPECT_EQ(dialog.browser()->selectedFile(), c + QStringLiteral("/c1.png"));
	}
}

TEST(CUTMtlTextureSelectDialog, reviewImages)
{
	CScratchDir dir;
	CThumbnailCache cache(dir.file(QStringLiteral("cache")));

	// pictures of our own, one of them broken, with the folder tree of the browse entry open
	QStringList files;
	for (int i = 0; i < 14; ++i)
		files << QStringLiteral("texture_%1.png").arg(i, 2, 10, QLatin1Char('0'));
	files << QStringLiteral("a_normal_map.tga") << QStringLiteral("a_flat_red.dds") << QStringLiteral("a_broken.png");
	const QString decors = makeFolder(dir, QStringLiteral("graphics/stuff/fyros/decors"), files);
	ASSERT_TRUE(writeBytes(decors + QStringLiteral("/a_broken.png"), QByteArray("not a picture")));
	makeFolder(dir, QStringLiteral("graphics/stuff/fyros/agents"), QStringList() << QStringLiteral("a.png"));
	makeFolder(dir, QStringLiteral("graphics/stuff/matis/decors"), QStringList() << QStringLiteral("m.png"));
	makeFolder(dir, QStringLiteral("graphics/sfx/maps"), QStringList() << QStringLiteral("s.png"));
	const QString base = dir.file(QStringLiteral("graphics"));
	{
		CTextureSelectDialog dialog(&cache);
		dialog.setFolders(QList<STextureFolder>() << STextureFolder { QStringLiteral("stuff/fyros/decors/"), decors } << STextureFolder { QStringLiteral("stuff/fyros/agents/"), base + QStringLiteral("/stuff/fyros/agents") } << STextureFolder { QStringLiteral("sfx/maps/"), base + QStringLiteral("/sfx/maps") });
		dialog.setBrowseBase(base, QStringLiteral("Other folder..."));
		// the grid of 4 by 3 thumbnails beside the folders
		dialog.resize(1000, 560);
		dialog.show();
		QCoreApplication::processEvents();
		// the thumbnails of the files on the screen are made, the others when they are scrolled to
		EXPECT_TRUE(waitFor([&]() { return dialog.browser()->textureModel()->loadedCount() >= 12; }, 60000));
		dialog.browser()->selectFile(decors + QStringLiteral("/texture_03.png"));
		QCoreApplication::processEvents();
		saveWidget(&dialog, QStringLiteral("texture_select_dialog_synthetic"));
		EXPECT_EQ(17, dialog.browser()->textureModel()->rowCount());
		const int broken = dialog.browser()->textureModel()->rowOfFile(decors + QStringLiteral("/a_broken.png"));
		ASSERT_GE(broken, 0);
		EXPECT_TRUE(dialog.browser()->textureModel()->index(broken, 0).data(CTextureListModel::BrokenRole).toBool());

		dialog.setCurrentFolderRow(dialog.browseRow());
		QCoreApplication::processEvents();
		saveWidget(&dialog, QStringLiteral("texture_select_dialog_tree"));
	}

	// the textures of the graphics folder
	const QString graphics = qEnvironmentVariable("NEL_GRAPHICS_DIR");
	if (graphics.isEmpty() || !QFileInfo(graphics).isDir())
		return;
	QStringList textureFolders;
	QDirIterator it(QDir(graphics).filePath(QStringLiteral("stuff")), QStringList() << QStringLiteral("*.png") << QStringLiteral("*.tga") << QStringLiteral("*.dds"), QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext() && textureFolders.size() < 12)
	{
		const QString folderOfFile = QFileInfo(it.next()).absolutePath();
		if (!textureFolders.contains(folderOfFile))
			textureFolders << folderOfFile;
	}
	ASSERT_FALSE(textureFolders.isEmpty());
	CTextureSelectDialog dialog(&cache);
	QList<STextureFolder> folders;
	for (const QString &path : textureFolders)
	{
		const int stuff = path.indexOf(QStringLiteral("/stuff/"));
		folders << STextureFolder { stuff >= 0 ? path.mid(stuff + 1) + QStringLiteral("/") : path, path };
	}
	dialog.setFolders(folders);
	dialog.resize(1000, 600);
	dialog.show();
	QCoreApplication::processEvents();
	const int expected = dialog.browser()->textureModel()->rowCount();
	// the thumbnails of what is on the screen
	waitFor([&]() { return dialog.browser()->textureModel()->loadedCount() >= std::min(expected, 12); }, 20000);
	QCoreApplication::processEvents();
	saveWidget(&dialog, QStringLiteral("texture_select_dialog"));
	EXPECT_GT(expected, 0);
	EXPECT_GT(dialog.browser()->textureModel()->loadedCount(), 0);
}
