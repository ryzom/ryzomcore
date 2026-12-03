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

#include <algorithm>
#include <thread>
#include <vector>

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include <nel/misc/types_nl.h>

#include <nel/misc/bitmap.h>
#include <nel/misc/file.h>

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
	EXPECT_EQ(QStringLiteral("3"), cached.text(QStringLiteral("NL_THUMBNAIL_VERSION")));
	EXPECT_EQ(QStringLiteral("64x32"), cached.text(QStringLiteral("NL_SOURCE_SIZE")));
	EXPECT_EQ(QStringLiteral("1"), cached.text(QStringLiteral("NL_SOURCE_ALPHA"))) << "the picture of writePng has an alpha channel";
	EXPECT_EQ(QStringLiteral("1"), cached.text(QStringLiteral("NL_SOURCE_COLOR"))) << "and color channels";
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

TEST(CUTMtlThumbnailCache, eightBitGreyPicturesAreAlphaTextures)
{
	// as a material gets them: NeL reads a grey picture of 8 bits as an alpha texture, whose color the OpenGL and
	// Direct3D drivers draw black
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
		EXPECT_TRUE(thumbnail.HasAlpha);
		EXPECT_FALSE(thumbnail.HasColor);
		const QColor pixel = thumbnail.Image.pixelColor(10, 10);
		EXPECT_EQ(0, pixel.red() + pixel.green() + pixel.blue()) << "an alpha texture has no color";
	}
	EXPECT_NEAR(100, f.Cache.thumbnail(f.source(QStringLiteral("grey.png"))).Image.pixelColor(3, 3).alpha(), 2);
	EXPECT_NEAR(200, f.Cache.thumbnail(f.source(QStringLiteral("grey.tga"))).Image.pixelColor(3, 3).alpha(), 2);
	const SThumbnail cached = f.Cache.thumbnail(f.source(QStringLiteral("grey.png")));
	EXPECT_TRUE(cached.FromCache);
	EXPECT_FALSE(cached.HasColor) << "and from the cache file the same";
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

namespace {

/// A picture whose left half is transparent with a color of its own, the right half opaque in another color
QImage halfTransparent(int width, int height, const QColor &under, const QColor &opaque)
{
	QImage image(width, height, QImage::Format_RGBA8888);
	for (int y = 0; y < height; ++y)
	{
		uchar *line = image.scanLine(y);
		for (int x = 0; x < width; ++x)
		{
			const QColor &c = x < width / 2 ? under : opaque;
			line[x * 4 + 0] = uchar(c.red());
			line[x * 4 + 1] = uchar(c.green());
			line[x * 4 + 2] = uchar(c.blue());
			line[x * 4 + 3] = x < width / 2 ? 0 : 255;
		}
	}
	return image;
}

/// The bytes red, green, blue, alpha of a pixel
QVector<int> bytesAt(const QImage &image, int x, int y)
{
	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	const uchar *p = rgba.constScanLine(y) + x * 4;
	return QVector<int>() << p[0] << p[1] << p[2] << p[3];
}

QString bytesText(const QVector<int> &bytes)
{
	QStringList parts;
	for (int b : bytes)
		parts << QString::number(b);
	return parts.join(QLatin1Char(','));
}

} // namespace

TEST(CUTMtlThumbnailCache, theColorAndTheAlphaAreResampledApart)
{
	// smooth scaling of RGBA multiplies the color by the alpha: the color under transparent texels is lost, and a low
	// alpha darkens it. Apart, each keeps what is stored.
	const QImage source = halfTransparent(256, 256, QColor(255, 0, 255), QColor(0, 128, 255));
	const QImage small = CThumbnailCache::resample(source, 128);
	ASSERT_EQ(QSize(128, 128), small.size());
	EXPECT_EQ(QImage::Format_RGBA8888, small.format());
	EXPECT_EQ((QVector<int>() << 255 << 0 << 255 << 0), bytesAt(small, 20, 64)) << qPrintable(bytesText(bytesAt(small, 20, 64)));
	EXPECT_EQ((QVector<int>() << 0 << 128 << 255 << 255), bytesAt(small, 108, 64)) << qPrintable(bytesText(bytesAt(small, 108, 64)));

	const QImage color = CThumbnailCache::colorPicture(small);
	EXPECT_EQ(QImage::Format_RGBX8888, color.format());
	EXPECT_EQ((QVector<int>() << 255 << 0 << 255 << 255), bytesAt(color, 20, 64)) << "the stored color, opaque";
	EXPECT_EQ((QVector<int>() << 0 << 128 << 255 << 255), bytesAt(color, 108, 64));
	const QImage alpha = CThumbnailCache::alphaPicture(small);
	EXPECT_EQ(QImage::Format_Grayscale8, alpha.format());
	EXPECT_EQ(0, qGray(alpha.pixel(20, 64)));
	EXPECT_EQ(255, qGray(alpha.pixel(108, 64)));

	// one color under an alpha that runs from 0 to 255: the color stays the same everywhere
	QImage ramp(300, 40, QImage::Format_RGBA8888);
	for (int y = 0; y < ramp.height(); ++y)
		for (int x = 0; x < ramp.width(); ++x)
			ramp.setPixelColor(x, y, QColor(200, 100, 50, x * 255 / (ramp.width() - 1)));
	const QImage scaledRamp = CThumbnailCache::resample(ramp, 128);
	ASSERT_EQ(QSize(128, 17), scaledRamp.size()) << "the aspect stays";
	for (int x = 0; x < scaledRamp.width(); x += 9)
	{
		const QVector<int> p = bytesAt(scaledRamp, x, 8);
		EXPECT_NEAR(200, p[0], 1) << x;
		EXPECT_NEAR(100, p[1], 1) << x;
		EXPECT_NEAR(50, p[2], 1) << x;
	}
	EXPECT_LT(bytesAt(scaledRamp, 0, 8)[3], 8);
	EXPECT_GT(bytesAt(scaledRamp, 127, 8)[3], 247);

	// a picture that is not larger is copied as it is
	const QImage tiny = halfTransparent(16, 8, QColor(10, 20, 30), QColor(40, 50, 60));
	const QImage copied = CThumbnailCache::resample(tiny, 128);
	EXPECT_EQ(tiny.size(), copied.size());
	EXPECT_EQ((QVector<int>() << 10 << 20 << 30 << 0), bytesAt(copied, 1, 1));
	EXPECT_EQ((QVector<int>() << 40 << 50 << 60 << 255), bytesAt(copied, 12, 1));
}

TEST(CUTMtlThumbnailCache, theColorUnderTransparentTexelsIsKeptInTheCache)
{
	SFixture f;
	// a 32 bit TGA larger than a thumbnail, and one smaller
	ASSERT_TRUE(writeRgbaPicture(f.source(QStringLiteral("large.tga")), halfTransparent(512, 256, QColor(255, 0, 255), QColor(0, 128, 255)), false, 32));
	ASSERT_TRUE(writeRgbaPicture(f.source(QStringLiteral("small.png")), halfTransparent(64, 64, QColor(250, 200, 0), QColor(0, 60, 0)), true, 32));
	for (int pass = 0; pass < 2; ++pass)
	{
		SCOPED_TRACE(pass == 0 ? "made" : "from the cache");
		const SThumbnail large = f.Cache.thumbnail(f.source(QStringLiteral("large.tga")));
		ASSERT_FALSE(large.Broken) << qPrintable(large.Error);
		EXPECT_EQ(pass == 1, large.FromCache);
		EXPECT_TRUE(large.HasAlpha);
		ASSERT_EQ(QSize(128, 64), large.Image.size());
		EXPECT_EQ((QVector<int>() << 255 << 0 << 255 << 255), bytesAt(CThumbnailCache::colorPicture(large.Image), 20, 32));
		EXPECT_EQ(0, qGray(CThumbnailCache::alphaPicture(large.Image).pixel(20, 32)));
		EXPECT_EQ((QVector<int>() << 0 << 128 << 255 << 255), bytesAt(CThumbnailCache::colorPicture(large.Image), 108, 32));
		EXPECT_EQ(255, qGray(CThumbnailCache::alphaPicture(large.Image).pixel(108, 32)));

		const SThumbnail small = f.Cache.thumbnail(f.source(QStringLiteral("small.png")));
		ASSERT_FALSE(small.Broken) << qPrintable(small.Error);
		EXPECT_TRUE(small.HasAlpha);
		EXPECT_EQ((QVector<int>() << 250 << 200 << 0 << 0), bytesAt(small.Image, 5, 5)) << qPrintable(bytesText(bytesAt(small.Image, 5, 5)));
		EXPECT_EQ((QVector<int>() << 0 << 60 << 0 << 255), bytesAt(small.Image, 60, 5));
	}
}

TEST(CUTMtlThumbnailCache, whatHasAnAlphaChannel)
{
	SFixture f;
	const QImage picture = halfTransparent(32, 32, QColor(255, 0, 0), QColor(0, 0, 255));
	ASSERT_TRUE(writeRgbaPicture(f.source(QStringLiteral("rgba.tga")), picture, false, 32));
	ASSERT_TRUE(writeRgbaPicture(f.source(QStringLiteral("rgb.tga")), picture, false, 24));
	ASSERT_TRUE(writeRgbaPicture(f.source(QStringLiteral("rgba.png")), picture, true, 32));
	ASSERT_TRUE(writeRgbaPicture(f.source(QStringLiteral("rgb.png")), picture, true, 24));
	ASSERT_TRUE(writeGrayPng(f.source(QStringLiteral("grey.png")), 32, 32, 90));
	ASSERT_TRUE(writeGrayTga(f.source(QStringLiteral("grey.tga")), 32, 32, 90));
	ASSERT_TRUE(writeGrayAlphaPng(f.source(QStringLiteral("grey_alpha.png")), 32, 32, 90, 30));
	ASSERT_TRUE(writeDxt1Dds(f.source(QStringLiteral("dxt1.dds")), 32, 32, 0xf800));
	// a DXT1 block of three colors whose texels are all the fourth, transparent one: with the alpha depth in the
	// header it is a DXT1 with alpha, without it the drivers draw that texel black
	const char transparentBlock[8] = { char(0x00), char(0xf8), char(0x00), char(0xf8), char(0xff), char(0xff), char(0xff), char(0xff) };
	ASSERT_TRUE(writeDxtDds(f.source(QStringLiteral("dxt1_alpha.dds")), 32, 32, "DXT1", QByteArray(transparentBlock, 8), 1));
	ASSERT_TRUE(writeDxtDds(f.source(QStringLiteral("dxt1_no_alpha.dds")), 32, 32, "DXT1", QByteArray(transparentBlock, 8), 0));
	// DXT3: an explicit alpha of 8 of 15 for every texel, a red color; DXT5: alpha 200, a green color
	QByteArray dxt3(8, char(0x88));
	dxt3.append(QByteArray::fromHex("00f800f800000000"));
	ASSERT_TRUE(writeDxtDds(f.source(QStringLiteral("dxt3.dds")), 32, 32, "DXT3", dxt3));
	QByteArray dxt5 = QByteArray::fromHex("c8c8000000000000");
	dxt5.append(QByteArray::fromHex("e007e00700000000"));
	ASSERT_TRUE(writeDxtDds(f.source(QStringLiteral("dxt5.dds")), 32, 32, "DXT5", dxt5));
	// a grey JPEG, as Qt writes it (NeL reads JPEG only)
	QImage greyJpeg(32, 32, QImage::Format_Grayscale8);
	greyJpeg.fill(QColor(90, 90, 90));
	const bool jpeg = greyJpeg.save(f.source(QStringLiteral("grey.jpg")), "JPG", 100);

	const struct
	{
		const char *Name;
		bool HasAlpha;
		bool HasColor;
		int Alpha; ///< the alpha of texel (2, 2)
	} cases[] = {
		{ "rgba.tga", true, true, 0 },
		{ "rgb.tga", false, true, 255 },
		{ "rgba.png", true, true, 0 },
		{ "rgb.png", false, true, 255 },
		// a grey picture is an alpha texture: its grey is the alpha
		{ "grey.png", true, false, 90 },
		{ "grey.tga", true, false, 90 },
		{ "grey.jpg", true, false, 90 },
		{ "grey_alpha.png", true, true, 30 },
		{ "dxt1.dds", false, true, 255 },
		{ "dxt1_alpha.dds", true, true, 0 },
		{ "dxt1_no_alpha.dds", false, true, 255 },
		{ "dxt3.dds", true, true, 136 },
		{ "dxt5.dds", true, true, 200 },
	};
	for (const auto &c : cases)
	{
		SCOPED_TRACE(c.Name);
		if (!jpeg && QString::fromLatin1(c.Name).endsWith(QLatin1String(".jpg")))
			continue;
		const SThumbnail thumbnail = f.Cache.thumbnail(f.source(QString::fromLatin1(c.Name)));
		ASSERT_FALSE(thumbnail.Broken) << qPrintable(thumbnail.Error);
		EXPECT_EQ(c.HasAlpha, thumbnail.HasAlpha);
		EXPECT_EQ(c.HasColor, thumbnail.HasColor);
		EXPECT_NEAR(c.Alpha, bytesAt(thumbnail.Image, 2, 2)[3], 2);
		// and the same from the cache file
		const SThumbnail again = f.Cache.thumbnail(f.source(QString::fromLatin1(c.Name)));
		EXPECT_TRUE(again.FromCache);
		EXPECT_EQ(c.HasAlpha, again.HasAlpha);
		EXPECT_EQ(c.HasColor, again.HasColor);
	}
	EXPECT_TRUE(jpeg) << "Qt wrote no JPEG: the grey JPEG was not tried";
	EXPECT_EQ((QVector<int>() << 0 << 0 << 0 << 90), bytesAt(f.Cache.thumbnail(f.source(QStringLiteral("grey.tga"))).Image, 2, 2)) << "black, as the drivers draw it";
	// the stored color of the texels, opaque or not
	EXPECT_EQ((QVector<int>() << 255 << 0 << 0 << 0), bytesAt(f.Cache.thumbnail(f.source(QStringLiteral("rgba.tga"))).Image, 2, 2));
	EXPECT_EQ((QVector<int>() << 255 << 0 << 0 << 255), bytesAt(f.Cache.thumbnail(f.source(QStringLiteral("rgb.tga"))).Image, 2, 2)) << "24 bits: the color, opaque";
	EXPECT_EQ((QVector<int>() << 90 << 90 << 90 << 30), bytesAt(f.Cache.thumbnail(f.source(QStringLiteral("grey_alpha.png"))).Image, 2, 2));
	EXPECT_EQ((QVector<int>() << 0 << 0 << 0 << 255), bytesAt(f.Cache.thumbnail(f.source(QStringLiteral("dxt1_no_alpha.dds"))).Image, 2, 2)) << "the fourth color is black, and opaque";
	const QVector<int> dxt3Texel = bytesAt(f.Cache.thumbnail(f.source(QStringLiteral("dxt3.dds"))).Image, 2, 2);
	EXPECT_GT(dxt3Texel[0], 240) << "the color as stored, not multiplied by its alpha";
	const QVector<int> dxt5Texel = bytesAt(f.Cache.thumbnail(f.source(QStringLiteral("dxt5.dds"))).Image, 2, 2);
	EXPECT_GT(dxt5Texel[1], 240);
}

TEST(CUTMtlThumbnailCache, aCacheFileOfAnOlderVersionIsMadeAgain)
{
	SFixture f;
	const QString path = f.source(QStringLiteral("wall.png"));
	ASSERT_TRUE(writeRgbaPicture(path, halfTransparent(256, 256, QColor(255, 0, 255), QColor(0, 128, 255)), true, 32));
	ASSERT_FALSE(f.Cache.thumbnail(path).Broken);
	const QString cacheFile = f.Cache.cacheFilePath(path);

	// the cache file as version 1 wrote it: the color multiplied by the alpha, nothing said of the alpha channel
	QImage old;
	ASSERT_TRUE(old.load(cacheFile, "PNG"));
	QImage written = old.convertToFormat(QImage::Format_RGBA8888);
	for (const QString &key : old.textKeys())
		written.setText(key, old.text(key));
	written.setText(QStringLiteral("NL_THUMBNAIL_VERSION"), QStringLiteral("1"));
	written.setText(QStringLiteral("NL_SOURCE_ALPHA"), QString());
	written.setText(QStringLiteral("NL_SOURCE_COLOR"), QString());
	ASSERT_TRUE(written.save(cacheFile, "PNG"));
	const SThumbnail again = f.Cache.thumbnail(path);
	EXPECT_FALSE(again.FromCache) << "a file of version 1 is made again";
	EXPECT_TRUE(again.HasAlpha);
	QImage replaced;
	ASSERT_TRUE(replaced.load(cacheFile, "PNG"));
	EXPECT_EQ(QStringLiteral("3"), replaced.text(QStringLiteral("NL_THUMBNAIL_VERSION")));
	EXPECT_TRUE(f.Cache.thumbnail(path).FromCache);

	// of the version, but without the alpha or the color channels said, or with a value that is not 0 or 1: made again
	// as well
	for (const QString &channels : { QStringLiteral("NL_SOURCE_ALPHA"), QStringLiteral("NL_SOURCE_COLOR") })
		for (const QString &value : { QString(), QStringLiteral("yes") })
		{
			QImage cached;
			ASSERT_TRUE(cached.load(cacheFile, "PNG"));
			QImage rewritten = cached.convertToFormat(QImage::Format_RGBA8888);
			for (const QString &key : cached.textKeys())
				rewritten.setText(key, key == channels ? value : cached.text(key));
			ASSERT_TRUE(rewritten.save(cacheFile, "PNG"));
			EXPECT_FALSE(f.Cache.thumbnail(path).FromCache) << qPrintable(channels) << " " << qPrintable(value);
		}
	EXPECT_TRUE(f.Errors.isEmpty());
}

TEST(CUTMtlThumbnailCache, texturesOfTheGraphicsFolderSayWhetherTheyHaveAnAlphaChannel)
{
	const QString graphics = qEnvironmentVariable("NEL_GRAPHICS_DIR");
	if (graphics.isEmpty() || !QFileInfo(graphics).isDir())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics folder is not available";

	// what the file stores, read from its header here (a PNG's color type, a TGA's depth and image type); a grey
	// picture is an alpha texture without color
	const auto stored = [](const QString &file, bool &known, bool &color) -> bool {
		const QByteArray head = readBytes(file).left(32);
		known = false;
		color = true;
		if (file.endsWith(QLatin1String(".png"), Qt::CaseInsensitive) && head.size() >= 26)
		{
			const int type = uchar(head[25]);
			// a palette may have transparency in a chunk of its own: not judged from the header; a grey picture has an
			// alpha channel either way (its grey, or a transparency chunk that makes it grey with alpha), its color is
			// not judged
			known = type != 3;
			color = type != 0;
			return type == 0 || type == 4 || type == 6;
		}
		if (file.endsWith(QLatin1String(".tga"), Qt::CaseInsensitive) && head.size() >= 18)
		{
			const int imageType = uchar(head[2]);
			known = true;
			color = imageType != 3 && imageType != 11;
			return !color || ((imageType == 2 || imageType == 10) && uchar(head[16]) == 32);
		}
		return false;
	};

	SFixture f;
	QStringList files;
	// folders of the formats: RGBA and RGB PNGs, 24 and 32 bit TGAs (RLE among them), grey PNGs and TGAs
	for (const char *folder : { "stuff/tryker/agents/_textures/monster", "stuff/matis/decors/_textures/batiments", "interfaces/r2_decals", "interfaces/v3_outgame/fullscreen", "interfaces/v3_outgame/3d", "landscape/ligo/desert" })
	{
		QDirIterator it(QDir(graphics).filePath(QString::fromLatin1(folder)), QStringList() << QStringLiteral("*.png") << QStringLiteral("*.tga"), QDir::Files);
		int taken = 0;
		while (it.hasNext() && taken < 12)
		{
			files << it.next();
			++taken;
		}
	}
	ASSERT_FALSE(files.isEmpty()) << "no textures under " << qPrintable(graphics);

	int withAlpha = 0;
	int without = 0;
	for (const QString &file : files)
	{
		SCOPED_TRACE(qPrintable(file));
		const SThumbnail thumbnail = f.Cache.thumbnail(file);
		ASSERT_FALSE(thumbnail.Broken) << qPrintable(thumbnail.Error);
		bool known = false;
		bool color = true;
		const bool expected = stored(file, known, color);
		if (known)
			EXPECT_EQ(expected, thumbnail.HasAlpha);
		if (known && file.endsWith(QLatin1String(".tga"), Qt::CaseInsensitive))
			EXPECT_EQ(color, thumbnail.HasColor);
		(thumbnail.HasAlpha ? withAlpha : without) += 1;
		if (!thumbnail.HasAlpha)
		{
			const QImage alpha = CThumbnailCache::alphaPicture(thumbnail.Image);
			for (int y = 0; y < alpha.height(); y += 7)
				for (int x = 0; x < alpha.width(); x += 7)
					ASSERT_EQ(255, qGray(alpha.pixel(x, y))) << "a texture without an alpha channel is opaque";
		}

		// the color is the stored color: against NeL's own reading of the file, as a material gets it, where the
		// thumbnail is not scaled
		if (std::max(thumbnail.SourceSize.width(), thumbnail.SourceSize.height()) <= CThumbnailCache::DefaultSize)
		{
			NLMISC::CIFile stream;
			ASSERT_TRUE(stream.open(file.toUtf8().constData()));
			NLMISC::CBitmap bitmap;
			ASSERT_TRUE(bitmap.loadUntrusted(stream, CThumbnailCache::MaxSourceSize));
			ASSERT_TRUE(bitmap.convertToType(NLMISC::CBitmap::RGBA));
			const QImage color = CThumbnailCache::colorPicture(thumbnail.Image);
			const QImage alpha = CThumbnailCache::alphaPicture(thumbnail.Image);
			ASSERT_EQ(QSize(int(bitmap.getWidth()), int(bitmap.getHeight())), color.size());
			const uint8 *pixels = bitmap.getPixels().getPtr();
			for (int y = 0; y < color.height(); ++y)
				for (int x = 0; x < color.width(); ++x)
				{
					const uint8 *p = pixels + (y * color.width() + x) * 4;
					const uchar *q = color.constScanLine(y) + x * 4;
					if (thumbnail.HasColor)
						ASSERT_TRUE(p[0] == q[0] && p[1] == q[1] && p[2] == q[2]) << x << "," << y;
					else
						ASSERT_TRUE(q[0] == 0 && q[1] == 0 && q[2] == 0) << x << "," << y;
					if (thumbnail.HasAlpha)
						ASSERT_EQ(int(p[3]), int(alpha.constScanLine(y)[x])) << x << "," << y;
				}
		}
	}
	EXPECT_GT(withAlpha, 0);
	EXPECT_GT(without, 0);
	RecordProperty("with_alpha", withAlpha);
	RecordProperty("without_alpha", without);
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
