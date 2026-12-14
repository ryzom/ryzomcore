/**
 * \file ut_mtled_dependencies.it.cpp
 * \brief The files the view reads besides the model, watched on disk: a texture or a particle system written, replaced or
 * created again is shown as it is now, a file half written is never taken, a file beside them is not taken.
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

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>

#include "integration_support.h"
#include "test_tree.h"
#include "ui/dependency_watcher.h"

#include <nel/misc/displayer.h>
#include <nel/misc/log.h>

#include <utility>
#include <vector>

#include <gtest/gtest.h>

namespace {

/// The bytes of a picture of two colours in checks, as a PNG file holds it
QByteArray pngBytes(const QColor &a, const QColor &b)
{
	QImage image(64, 64, QImage::Format_RGB32);
	for (int y = 0; y < 64; ++y)
		for (int x = 0; x < 64; ++x)
			image.setPixelColor(x, y, ((x / 8) + (y / 8)) % 2 ? b : a);
	QByteArray bytes;
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "PNG");
	return bytes;
}

bool writeInPlace(const QString &path, const QByteArray &bytes)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return false;
	return file.write(bytes) == bytes.size();
}

/// Written to another file of the folder and renamed over it, as image editors save
bool writeAndReplace(const QString &path, const QByteArray &bytes)
{
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly))
		return false;
	file.write(bytes);
	return file.commit();
}

/// Runs the event loop for a while.
void pump(int msecs)
{
	waitUntil([]() { return false; }, msecs);
}

/// The changes a watcher gave, in order
struct SChanges
{
	std::vector<std::pair<QStringList, QStringList>> Calls;
	/// (the connection goes with it)
	QObject Context;
	explicit SChanges(CDependencyWatcher *watcher)
	{
		QObject::connect(watcher, &CDependencyWatcher::filesChanged, &Context, [this](const QStringList &changed, const QStringList &vanished) {
			Calls.push_back(std::make_pair(changed, vanished));
		});
	}
	int count() const { return (int)Calls.size(); }
};

} // namespace

// The watch alone: a file written in place, replaced by a rename, deleted and created again is taken once each time it has
// settled; one written in several parts while the checks go on is taken once, when it is whole; a file of the same folder that is
// not watched is never taken
TEST(CUTMtledDependencies, theWatcherTakesAFileOnceItHasSettled)
{
	CScratchDir scratch;
	const QString texture = scratch.filePath("textures/wood.png");
	const QString other = scratch.filePath("textures/stone.png");
	QDir().mkpath(QFileInfo(texture).absolutePath());
	ASSERT_TRUE(writeInPlace(texture, pngBytes(Qt::red, Qt::white)));
	ASSERT_TRUE(writeInPlace(other, pngBytes(Qt::gray, Qt::black)));
	CDependencyWatcher watcher;
	watcher.setFiles(QStringList() << texture);
	ASSERT_EQ(1, watcher.files().size());
	SChanges spy(&watcher);

	// written in place
	ASSERT_TRUE(writeInPlace(texture, pngBytes(Qt::green, Qt::white)));
	ASSERT_TRUE(waitUntil([&spy]() { return spy.count() == 1; }, 5000));
	EXPECT_EQ(QStringList() << QDir::cleanPath(texture), spy.Calls[0].first);
	EXPECT_TRUE(spy.Calls[0].second.isEmpty());

	// written in parts, a part at a time, faster than the checks: taken once, whole
	{
		const QByteArray bytes = pngBytes(Qt::blue, Qt::yellow);
		QFile file(texture);
		ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		const int parts = 6;
		for (int k = 0; k < parts; ++k)
		{
			const int from = bytes.size() * k / parts, to = bytes.size() * (k + 1) / parts;
			file.write(bytes.mid(from, to - from));
			file.flush();
			pump(CDependencyWatcher::SettleMs * 3 / 5);
			EXPECT_EQ(1, spy.count()) << "taken while it was written, at part " << k;
		}
		file.close();
	}
	ASSERT_TRUE(waitUntil([&spy]() { return spy.count() == 2; }, 5000));
	pump(CDependencyWatcher::SettleMs * 3);
	EXPECT_EQ(2, spy.count()) << "several writes in a row are one change";

	// replaced by a rename, then written in place again: still watched
	ASSERT_TRUE(writeAndReplace(texture, pngBytes(Qt::cyan, Qt::black)));
	ASSERT_TRUE(waitUntil([&spy]() { return spy.count() == 3; }, 5000));
	EXPECT_EQ(QStringList() << QDir::cleanPath(texture), spy.Calls[2].first);
	ASSERT_TRUE(writeInPlace(texture, pngBytes(Qt::magenta, Qt::black)));
	ASSERT_TRUE(waitUntil([&spy]() { return spy.count() == 4; }, 5000)) << "the file is watched again after its replacement";

	// deleted: gone, its folder watched; created again: there again
	ASSERT_TRUE(QFile::remove(texture));
	ASSERT_TRUE(waitUntil([&spy]() { return spy.count() == 5; }, 5000));
	EXPECT_TRUE(spy.Calls[4].first.isEmpty());
	EXPECT_EQ(QStringList() << QDir::cleanPath(texture), spy.Calls[4].second);
	ASSERT_TRUE(writeInPlace(texture, pngBytes(Qt::red, Qt::black)));
	ASSERT_TRUE(waitUntil([&spy]() { return spy.count() == 6; }, 5000));
	EXPECT_EQ(QStringList() << QDir::cleanPath(texture), spy.Calls[5].first);

	// a file of the same folder that is not watched
	ASSERT_TRUE(writeInPlace(other, pngBytes(Qt::white, Qt::black)));
	ASSERT_TRUE(writeAndReplace(other, pngBytes(Qt::black, Qt::white)));
	pump(CDependencyWatcher::SettleMs * 4);
	EXPECT_EQ(6, spy.count()) << "a file nobody reads was taken";
	EXPECT_FALSE(watcher.hasPending());
}
