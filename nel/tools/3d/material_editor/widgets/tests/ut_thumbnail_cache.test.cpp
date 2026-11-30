/**
 * \file ut_thumbnail_cache.test.cpp
 * \brief Tests of CThumbnailCache: miss and hit, invalidation, damaged files, every picture format, unwritable folders.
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

#include <thread>
#include <vector>

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include "test_images.h"
#include "test_support.h"
#include "widgets/thumbnail_cache.h"

using namespace NLMTLUI;
using namespace NLMTLTEST;

namespace {

/// A cache in the scratch folder, counting its error signals
struct SFixture
{
	CScratchDir Dir;
	QString CacheDir;
	CThumbnailCache Cache;
	QStringList Errors;

	SFixture()
	    : CacheDir(Dir.file(QStringLiteral("cache/thumbnails")))
	    , Cache(CacheDir)
	{
		QObject::connect(&Cache, &CThumbnailCache::cacheError, [this](const QString &message) { Errors << message; });
	}

	QString source(const QString &name) const { return Dir.file(name); }
	int cacheFileCount() const { return QDir(CacheDir).entryList(QDir::Files | QDir::Hidden).size(); }
};

} // namespace

TEST(CUTMtlThumbnailCache, missThenHit)
{
	SFixture f;
	ASSERT_TRUE(writePng(f.source(QStringLiteral("wall.png")), 200, 100));

	const SThumbnail first = f.Cache.thumbnail(f.source(QStringLiteral("wall.png")));
	ASSERT_FALSE(first.Broken) << qPrintable(first.Error);
	EXPECT_FALSE(first.FromCache);
	EXPECT_EQ(QSize(128, 64), first.Image.size()) << "the long side is 128, the aspect stays";
	EXPECT_EQ(QSize(200, 100), first.SourceSize);
	EXPECT_EQ(1, f.cacheFileCount());
	EXPECT_TRUE(QFileInfo::exists(f.Cache.cacheFilePath(f.source(QStringLiteral("wall.png")))));

	const SThumbnail second = f.Cache.thumbnail(f.source(QStringLiteral("wall.png")));
	ASSERT_FALSE(second.Broken);
	EXPECT_TRUE(second.FromCache);
	EXPECT_EQ(first.Image, second.Image);
	EXPECT_EQ(QSize(200, 100), second.SourceSize);
	EXPECT_EQ(1, f.cacheFileCount());
	EXPECT_TRUE(f.Errors.isEmpty());
	EXPECT_TRUE(f.Cache.isCacheUsable());
}

TEST(CUTMtlThumbnailCache, theCacheFolderIsCreatedOnTheFirstUse)
{
	SFixture f;
	EXPECT_FALSE(QFileInfo::exists(f.CacheDir));
	ASSERT_TRUE(writePng(f.source(QStringLiteral("a.png")), 16, 16));
	f.Cache.thumbnail(f.source(QStringLiteral("a.png")));
	EXPECT_TRUE(QFileInfo(f.CacheDir).isDir());
}

TEST(CUTMtlThumbnailCache, cacheFileIsNamedByTheHashOfTheAbsolutePath)
{
	SFixture f;
	const QString path = f.source(QStringLiteral("wall.png"));
	const QString key = CThumbnailCache::cacheKey(path);
	EXPECT_EQ(40, key.size());
	EXPECT_EQ(key, key.toLower());
	for (QChar c : key)
		EXPECT_TRUE(c.isDigit() || (c >= QLatin1Char('a') && c <= QLatin1Char('f')));

	// the SHA-1 of the path as text, checked against Qt's own
	QString normalised = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#ifdef Q_OS_WIN
	normalised = normalised.toLower();
#endif
	EXPECT_EQ(QString::fromLatin1(QCryptographicHash::hash(normalised.toUtf8(), QCryptographicHash::Sha1).toHex()), key);

	EXPECT_EQ(QDir(f.CacheDir).filePath(key + QStringLiteral(".png")), f.Cache.cacheFilePath(path));

	// one file, one key, whatever the spelling
	EXPECT_EQ(key, CThumbnailCache::cacheKey(f.Dir.path() + QStringLiteral("/sub/../wall.png")));
	EXPECT_EQ(key, CThumbnailCache::cacheKey(QDir::toNativeSeparators(path)));
	EXPECT_NE(key, CThumbnailCache::cacheKey(f.source(QStringLiteral("wall2.png"))));
#ifdef Q_OS_WIN
	EXPECT_EQ(key, CThumbnailCache::cacheKey(path.toUpper()));
#endif
}

TEST(CUTMtlThumbnailCache, sizeAndTimeAreStoredInThePngTextChunks)
{
	SFixture f;
	const QString path = f.source(QStringLiteral("wall.png"));
	ASSERT_TRUE(writePng(path, 64, 32));
	f.Cache.thumbnail(path);

	QImage cached;
	ASSERT_TRUE(cached.load(f.Cache.cacheFilePath(path), "PNG"));
	EXPECT_EQ(QString::number(QFileInfo(path).size()), cached.text(QStringLiteral("NL_ASSET_SIZE")));
	EXPECT_EQ(QString::number(QFileInfo(path).lastModified().toSecsSinceEpoch()), cached.text(QStringLiteral("NL_ASSET_MODIFICATION")));
	EXPECT_EQ(QStringLiteral("128"), cached.text(QStringLiteral("NL_THUMBNAIL_SIZE")));
	EXPECT_EQ(QStringLiteral("1"), cached.text(QStringLiteral("NL_THUMBNAIL_VERSION")));
	EXPECT_EQ(QStringLiteral("64x32"), cached.text(QStringLiteral("NL_SOURCE_SIZE")));
}

TEST(CUTMtlThumbnailCache, aChangedSizeInvalidatesTheThumbnail)
{
	SFixture f;
	const QString path = f.source(QStringLiteral("wall.png"));
	ASSERT_TRUE(writePng(path, 100, 100, 1));
	const QDateTime time = QFileInfo(path).lastModified();
	const SThumbnail before = f.Cache.thumbnail(path);
	ASSERT_FALSE(before.Broken);

	// another picture of another size under the same modification time
	ASSERT_TRUE(writePng(path, 120, 60, 2));
	ASSERT_TRUE(setModificationTime(path, time));
	const SThumbnail after = f.Cache.thumbnail(path);
	ASSERT_FALSE(after.Broken);
	EXPECT_FALSE(after.FromCache) << "the size differs";
	EXPECT_EQ(QSize(120, 60), after.SourceSize);
	EXPECT_NE(before.Image, after.Image);
	EXPECT_TRUE(f.Cache.thumbnail(path).FromCache) << "and now the new thumbnail is the cached one";
}

TEST(CUTMtlThumbnailCache, aChangedTimeInvalidatesTheThumbnail)
{
	SFixture f;
	const QString path = f.source(QStringLiteral("wall.png"));
	ASSERT_TRUE(writePng(path, 100, 100, 1));
	const QDateTime time = QFileInfo(path).lastModified();
	ASSERT_FALSE(f.Cache.thumbnail(path).Broken);

	// the same size of file, a different picture, a later modification time
	const qint64 size = QFileInfo(path).size();
	ASSERT_TRUE(writePng(path, 100, 100, 1));
	ASSERT_EQ(size, QFileInfo(path).size());
	ASSERT_TRUE(setModificationTime(path, time.addSecs(10)));
	EXPECT_FALSE(f.Cache.thumbnail(path).FromCache) << "the time differs";
	EXPECT_TRUE(f.Cache.thumbnail(path).FromCache);

	// and going back to the earlier time is a change as well
	ASSERT_TRUE(setModificationTime(path, time));
	EXPECT_FALSE(f.Cache.thumbnail(path).FromCache);
}

TEST(CUTMtlThumbnailCache, aThumbnailOfAnotherSizeOrVersionIsNotUsed)
{
	SFixture f;
	const QString path = f.source(QStringLiteral("wall.png"));
	ASSERT_TRUE(writePng(path, 300, 300));
	f.Cache.thumbnail(path);

	// the same folder asked for 64 pixel thumbnails
	CThumbnailCache small(f.CacheDir, 64);
	QStringList problems;
	QObject::connect(&small, &CThumbnailCache::cacheError, [&problems](const QString &message) { problems << message; });
	const SThumbnail thumbnail = small.thumbnail(path);
	EXPECT_TRUE(problems.isEmpty()) << (problems.isEmpty() ? "" : qPrintable(problems[0]));
	ASSERT_FALSE(thumbnail.Broken);
	EXPECT_FALSE(thumbnail.FromCache);
	EXPECT_EQ(QSize(64, 64), thumbnail.Image.size());
	EXPECT_TRUE(small.thumbnail(path).FromCache);
}

TEST(CUTMtlThumbnailCache, aCorruptCacheFileIsReplaced)
{
	SFixture f;
	const QString path = f.source(QStringLiteral("wall.png"));
	ASSERT_TRUE(writePng(path, 100, 100));
	const SThumbnail first = f.Cache.thumbnail(path);
	const QString cacheFile = f.Cache.cacheFilePath(path);
	const QByteArray good = readBytes(cacheFile);
	ASSERT_FALSE(good.isEmpty());

	// not a PNG at all
	ASSERT_TRUE(writeBytes(cacheFile, QByteArray("this is not a png file")));
	SThumbnail again = f.Cache.thumbnail(path);
	ASSERT_FALSE(again.Broken);
	EXPECT_FALSE(again.FromCache);
	EXPECT_EQ(first.Image, again.Image);
	EXPECT_TRUE(f.Cache.thumbnail(path).FromCache) << "replaced by a good one";

	// cut short
	ASSERT_TRUE(writeBytes(cacheFile, good.left(good.size() / 2)));
	again = f.Cache.thumbnail(path);
	EXPECT_FALSE(again.Broken);
	EXPECT_FALSE(again.FromCache);
	EXPECT_TRUE(f.Cache.thumbnail(path).FromCache);

	// empty
	ASSERT_TRUE(writeBytes(cacheFile, QByteArray()));
	EXPECT_FALSE(f.Cache.thumbnail(path).FromCache);
	EXPECT_TRUE(f.Cache.thumbnail(path).FromCache);

	// a good PNG without the text chunks: nothing says which file it belongs to
	QImage bare = first.Image;
	ASSERT_TRUE(bare.save(cacheFile, "PNG"));
	EXPECT_FALSE(f.Cache.thumbnail(path).FromCache);
	EXPECT_TRUE(f.Errors.isEmpty());
}

TEST(CUTMtlThumbnailCache, aCorruptSourceGetsABrokenThumbnailAndTheReason)
{
	SFixture f;
	// bytes that are no picture
	ASSERT_TRUE(writeBytes(f.source(QStringLiteral("garbage.png")), QByteArray("garbage that is not a picture at all, ") + QByteArray(200, 'x')));
	// a real picture cut in half
	ASSERT_TRUE(writePng(f.source(QStringLiteral("whole.png")), 64, 64));
	const QByteArray whole = readBytes(f.source(QStringLiteral("whole.png")));
	ASSERT_TRUE(writeBytes(f.source(QStringLiteral("cut.png")), whole.left(whole.size() / 2)));
	// a PNG header followed by nothing
	ASSERT_TRUE(writeBytes(f.source(QStringLiteral("header.png")), whole.left(8)));
	// empty
	ASSERT_TRUE(writeBytes(f.source(QStringLiteral("empty.tga")), QByteArray()));
	// a DDS that claims an enormous size
	QByteArray huge(128 + 64, 0);
	huge.replace(0, 4, "DDS ");
	huge[4] = 124;
	huge[12] = char(0xff);
	huge[13] = char(0xff);
	huge[14] = char(0xff);
	huge[15] = char(0x7f);
	huge[16] = char(0xff);
	huge[17] = char(0xff);
	huge[18] = char(0xff);
	huge[19] = char(0x7f);
	huge.replace(84, 4, "DXT1");
	ASSERT_TRUE(writeBytes(f.source(QStringLiteral("huge.dds")), huge));

	for (const QString &name : { QStringLiteral("garbage.png"), QStringLiteral("cut.png"), QStringLiteral("header.png"), QStringLiteral("empty.tga"), QStringLiteral("huge.dds") })
	{
		SCOPED_TRACE(qPrintable(name));
		const SThumbnail thumbnail = f.Cache.thumbnail(f.source(name));
		EXPECT_TRUE(thumbnail.Broken);
		EXPECT_FALSE(thumbnail.Error.isEmpty());
		EXPECT_FALSE(thumbnail.Image.isNull()) << "a broken thumbnail has its picture";
		EXPECT_EQ(QSize(128, 128), thumbnail.Image.size());
		EXPECT_FALSE(thumbnail.FromCache);
	}
	EXPECT_EQ(0, f.cacheFileCount()) << "broken thumbnails are not cached";
	EXPECT_TRUE(f.Errors.isEmpty());

	// the good one still works after all that
	EXPECT_FALSE(f.Cache.thumbnail(f.source(QStringLiteral("whole.png"))).Broken);
}

TEST(CUTMtlThumbnailCache, aMissingFileOrAFolderIsBroken)
{
	SFixture f;
	const SThumbnail missing = f.Cache.thumbnail(f.source(QStringLiteral("nothing.png")));
	EXPECT_TRUE(missing.Broken);
	EXPECT_FALSE(missing.Error.isEmpty());
	QDir().mkpath(f.source(QStringLiteral("folder.png")));
	const SThumbnail folder = f.Cache.thumbnail(f.source(QStringLiteral("folder.png")));
	EXPECT_TRUE(folder.Broken);
}

TEST(CUTMtlThumbnailCache, compressedDdsIsDecodedBeforeItIsResampled)
{
	SFixture f;
	// a flat red DXT1 picture: 256 x 256 is scaled down, 8 x 8 is left as it is
	ASSERT_TRUE(writeDxt1Dds(f.source(QStringLiteral("big.dds")), 256, 256, 0xf800));
	ASSERT_TRUE(writeDxt1Dds(f.source(QStringLiteral("small.dds")), 8, 8, 0x07e0));

	const SThumbnail big = f.Cache.thumbnail(f.source(QStringLiteral("big.dds")));
	ASSERT_FALSE(big.Broken) << qPrintable(big.Error);
	EXPECT_EQ(QSize(128, 128), big.Image.size());
	EXPECT_EQ(QSize(256, 256), big.SourceSize);
	EXPECT_EQ(QImage::Format_RGBA8888, big.Image.format());
	QColor centre = big.Image.pixelColor(64, 64);
	EXPECT_GT(centre.red(), 240);
	EXPECT_LT(centre.green(), 16);
	EXPECT_LT(centre.blue(), 16);
	EXPECT_EQ(255, centre.alpha());

	const SThumbnail small = f.Cache.thumbnail(f.source(QStringLiteral("small.dds")));
	ASSERT_FALSE(small.Broken) << qPrintable(small.Error);
	EXPECT_EQ(QSize(8, 8), small.Image.size()) << "a small picture is not enlarged";
	centre = small.Image.pixelColor(4, 4);
	EXPECT_GT(centre.green(), 240);
	EXPECT_LT(centre.red(), 16);

	// and from the cache the same
	EXPECT_TRUE(f.Cache.thumbnail(f.source(QStringLiteral("big.dds"))).FromCache);
}

TEST(CUTMtlThumbnailCache, eightBitPicturesAreConvertedToRgba)
{
	SFixture f;
	ASSERT_TRUE(writeGrayPng(f.source(QStringLiteral("grey.png")), 64, 64, 100));
	ASSERT_TRUE(writeGrayTga(f.source(QStringLiteral("grey.tga")), 64, 64, 200));
	for (const QString &name : { QStringLiteral("grey.png"), QStringLiteral("grey.tga") })
	{
		SCOPED_TRACE(qPrintable(name));
		const SThumbnail thumbnail = f.Cache.thumbnail(f.source(name));
		ASSERT_FALSE(thumbnail.Broken) << qPrintable(thumbnail.Error);
		EXPECT_EQ(QImage::Format_RGBA8888, thumbnail.Image.format());
		EXPECT_EQ(QSize(64, 64), thumbnail.Image.size());
		const QColor pixel = thumbnail.Image.pixelColor(10, 10);
		EXPECT_EQ(pixel.red(), pixel.green());
		EXPECT_EQ(pixel.red(), pixel.blue());
		EXPECT_EQ(255, pixel.alpha()) << "a grey picture is a picture, not an alpha mask";
	}
	EXPECT_NEAR(100, f.Cache.thumbnail(f.source(QStringLiteral("grey.png"))).Image.pixelColor(3, 3).red(), 2);
	EXPECT_NEAR(200, f.Cache.thumbnail(f.source(QStringLiteral("grey.tga"))).Image.pixelColor(3, 3).red(), 2);
}

TEST(CUTMtlThumbnailCache, everyFormatTheBitmapLoaderKnowsHasAThumbnail)
{
	SFixture f;
	ASSERT_TRUE(writePng(f.source(QStringLiteral("a.png")), 40, 40, 1));
	ASSERT_TRUE(writeTga(f.source(QStringLiteral("b.tga")), 40, 40, 2));
	ASSERT_TRUE(writeDxt1Dds(f.source(QStringLiteral("c.dds")), 40, 40, 0x1234));
	for (const QString &name : { QStringLiteral("a.png"), QStringLiteral("b.tga"), QStringLiteral("c.dds") })
	{
		SCOPED_TRACE(qPrintable(name));
		const SThumbnail thumbnail = f.Cache.thumbnail(f.source(name));
		EXPECT_FALSE(thumbnail.Broken) << qPrintable(thumbnail.Error);
		EXPECT_EQ(QSize(40, 40), thumbnail.SourceSize);
	}
	// the extension does not decide: the loader looks at the file
	ASSERT_TRUE(writeBytes(f.source(QStringLiteral("really_a_tga.png")), readBytes(f.source(QStringLiteral("b.tga")))));
	EXPECT_FALSE(f.Cache.thumbnail(f.source(QStringLiteral("really_a_tga.png"))).Broken);
}

TEST(CUTMtlThumbnailCache, aspectRatioIsKeptAndSmallPicturesAreNotEnlarged)
{
	SFixture f;
	const struct
	{
		int Width;
		int Height;
		int ExpectedWidth;
		int ExpectedHeight;
	} cases[] = {
		{ 512, 128, 128, 32 },
		{ 64, 256, 32, 128 },
		{ 128, 128, 128, 128 },
		{ 200, 200, 128, 128 },
		{ 16, 16, 16, 16 },
		{ 100, 30, 100, 30 },
	};
	int i = 0;
	for (const auto &c : cases)
	{
		const QString path = f.source(QStringLiteral("t%1.png").arg(i++));
		ASSERT_TRUE(writePng(path, c.Width, c.Height));
		const SThumbnail thumbnail = f.Cache.thumbnail(path);
		ASSERT_FALSE(thumbnail.Broken);
		EXPECT_EQ(QSize(c.ExpectedWidth, c.ExpectedHeight), thumbnail.Image.size()) << c.Width << "x" << c.Height;
	}
}

TEST(CUTMtlThumbnailCache, aFolderThatCannotBeCreatedIsReportedOnceAndThumbnailsStayInMemory)
{
	CScratchDir dir;
	// a file where the cache folder's parent should be: no folder can be made below it
	ASSERT_TRUE(writeBytes(dir.file(QStringLiteral("blocked")), QByteArray("a file")));
	const QString cacheDir = dir.file(QStringLiteral("blocked/cache/thumbnails"));
	CThumbnailCache cache(cacheDir);
	QStringList errors;
	QObject::connect(&cache, &CThumbnailCache::cacheError, [&errors](const QString &message) { errors << message; });

	ASSERT_TRUE(writePng(dir.file(QStringLiteral("a.png")), 50, 50, 1));
	ASSERT_TRUE(writePng(dir.file(QStringLiteral("b.png")), 60, 60, 2));
	for (int round = 0; round < 3; ++round)
		for (const QString &name : { QStringLiteral("a.png"), QStringLiteral("b.png") })
		{
			const SThumbnail thumbnail = cache.thumbnail(dir.file(name));
			EXPECT_FALSE(thumbnail.Broken) << qPrintable(thumbnail.Error);
			EXPECT_FALSE(thumbnail.FromCache);
			EXPECT_FALSE(thumbnail.Image.isNull());
		}
	ASSERT_EQ(1, errors.size()) << "reported once";
	EXPECT_TRUE(errors[0].contains(QDir::toNativeSeparators(cacheDir))) << "it names the folder: " << qPrintable(errors[0]);
	EXPECT_TRUE(errors[0].contains(QStringLiteral("memory"))) << "it says what happens now";
	EXPECT_FALSE(cache.isCacheUsable());

	// nothing was written anywhere else
	EXPECT_FALSE(QFileInfo::exists(cacheDir));
	QStringList files;
	QDirIterator it(dir.path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
	while (it.hasNext())
		files << QFileInfo(it.next()).fileName();
	files.sort();
	EXPECT_EQ((QStringList() << QStringLiteral("a.png") << QStringLiteral("b.png") << QStringLiteral("blocked")), files);
}

TEST(CUTMtlThumbnailCache, aCacheFileThatCannotBeWrittenIsReportedAndTheCacheStaysOn)
{
	SFixture f;
	ASSERT_TRUE(writePng(f.source(QStringLiteral("a.png")), 50, 50, 1));
	ASSERT_TRUE(writePng(f.source(QStringLiteral("b.png")), 60, 60, 2));
	// the folder exists, and a folder sits where the cache file of a.png has to be (as a file another
	// program holds)
	ASSERT_TRUE(QDir().mkpath(f.Cache.cacheFilePath(f.source(QStringLiteral("a.png")))));

	const SThumbnail first = f.Cache.thumbnail(f.source(QStringLiteral("a.png")));
	EXPECT_FALSE(first.Broken);
	ASSERT_EQ(1, f.Errors.size());
	EXPECT_TRUE(f.Errors[0].contains(QDir::toNativeSeparators(f.Cache.cacheFilePath(f.source(QStringLiteral("a.png")))))) << "it names the file: " << qPrintable(f.Errors[0]);
	EXPECT_FALSE(f.Errors[0].contains(QStringLiteral("another cache folder"))) << "no remedy the tool does not offer";
	EXPECT_TRUE(f.Cache.isCacheUsable()) << "one file says nothing of the others";

	const SThumbnail second = f.Cache.thumbnail(f.source(QStringLiteral("b.png")));
	EXPECT_FALSE(second.Broken);
	EXPECT_EQ(1, f.Errors.size());
	EXPECT_TRUE(QFileInfo(f.Cache.cacheFilePath(f.source(QStringLiteral("b.png")))).isFile()) << "the other thumbnails are cached";
	EXPECT_TRUE(f.Cache.thumbnail(f.source(QStringLiteral("b.png"))).FromCache);
}

TEST(CUTMtlThumbnailCache, noCacheFolderMeansMemoryOnlyWithoutAnError)
{
	CScratchDir dir;
	CThumbnailCache cache((QString()));
	int errors = 0;
	QObject::connect(&cache, &CThumbnailCache::cacheError, [&errors](const QString &) { ++errors; });
	ASSERT_TRUE(writePng(dir.file(QStringLiteral("a.png")), 50, 50));
	const SThumbnail thumbnail = cache.thumbnail(dir.file(QStringLiteral("a.png")));
	EXPECT_FALSE(thumbnail.Broken);
	EXPECT_FALSE(thumbnail.FromCache);
	EXPECT_EQ(0, errors);
	EXPECT_FALSE(cache.isCacheUsable());
}

TEST(CUTMtlThumbnailCache, manyThreadsMakeAndShareThumbnails)
{
	SFixture f;
	std::vector<QString> files;
	for (int i = 0; i < 6; ++i)
	{
		const QString path = f.source(QStringLiteral("t%1.png").arg(i));
		ASSERT_TRUE(writePng(path, 300 + i, 200, i));
		files.push_back(path);
	}

	std::vector<int> broken(4, 0);
	std::vector<std::thread> threads;
	for (int t = 0; t < 4; ++t)
		threads.emplace_back([&f, &files, &broken, t]() {
			for (int round = 0; round < 3; ++round)
				for (const QString &file : files)
					if (f.Cache.thumbnail(file).Broken)
						++broken[t];
		});
	for (std::thread &thread : threads)
		thread.join();

	for (int t = 0; t < 4; ++t)
		EXPECT_EQ(0, broken[t]);
	EXPECT_EQ(6, f.cacheFileCount()) << "one cache file for each picture and no temporary files left";
	for (const QString &file : files)
	{
		QImage cached;
		EXPECT_TRUE(cached.load(f.Cache.cacheFilePath(file), "PNG")) << qPrintable(file);
		EXPECT_TRUE(f.Cache.thumbnail(file).FromCache);
	}
	EXPECT_TRUE(f.Errors.isEmpty()) << (f.Errors.isEmpty() ? "" : qPrintable(f.Errors[0]));
}

TEST(CUTMtlThumbnailCache, brokenImageIsDrawnAtTheSizeAsked)
{
	const QImage image = CThumbnailCache::brokenImage(128);
	EXPECT_EQ(QSize(128, 128), image.size());
	EXPECT_EQ(QSize(64, 64), CThumbnailCache::brokenImage(64).size());
	EXPECT_NE(0, image.pixelColor(64, 64).alpha() + image.pixelColor(30, 30).alpha()) << "something is drawn";
	saveImage(image, QStringLiteral("thumbnail_broken"));
}

TEST(CUTMtlThumbnailCache, thumbnailsOfTheGraphicsFolder)
{
	const QString graphics = qEnvironmentVariable("NEL_GRAPHICS_DIR");
	if (graphics.isEmpty() || !QFileInfo(graphics).isDir())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics folder is not available";

	SFixture f;
	QStringList files;
	QDirIterator it(QDir(graphics).filePath(QStringLiteral("stuff")), QStringList() << QStringLiteral("*.png") << QStringLiteral("*.tga") << QStringLiteral("*.dds"), QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext() && files.size() < 60)
		files << it.next();
	ASSERT_FALSE(files.isEmpty()) << "no textures under " << qPrintable(graphics);

	int broken = 0;
	for (const QString &file : files)
	{
		const SThumbnail thumbnail = f.Cache.thumbnail(file);
		if (thumbnail.Broken)
		{
			++broken;
			ADD_FAILURE() << qPrintable(file) << ": " << qPrintable(thumbnail.Error);
		}
		EXPECT_FALSE(thumbnail.Image.isNull());
		EXPECT_LE(std::max(thumbnail.Image.width(), thumbnail.Image.height()), 128);
	}
	EXPECT_EQ(0, broken);
	for (const QString &file : files)
		EXPECT_TRUE(f.Cache.thumbnail(file).FromCache) << qPrintable(file);
	RecordProperty("textures", files.size());
}
