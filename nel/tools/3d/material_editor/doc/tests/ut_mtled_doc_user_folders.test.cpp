/**
 * \file ut_mtled_doc_user_folders.test.cpp
 * \brief The per-user folders of the editor: the folder one variable names, and the bounds of the caches.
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

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <gtest/gtest.h>

#include <nel/misc/path.h>

#include "doc/user_folders.h"
#include "doc_test_util.h"

using namespace NLMTLDOC;

namespace {

/// Sets the variable for a test and puts back its value.
class CUserFolderVariable
{
public:
	explicit CUserFolderVariable(const QByteArray &value)
	    : m_Was(qgetenv(UserFolderVariable))
	    , m_WasSet(qEnvironmentVariableIsSet(UserFolderVariable))
	{
		if (value.isNull())
			qunsetenv(UserFolderVariable);
		else
			qputenv(UserFolderVariable, value);
	}
	~CUserFolderVariable()
	{
		if (m_WasSet)
			qputenv(UserFolderVariable, m_Was);
		else
			qunsetenv(UserFolderVariable);
	}

private:
	QByteArray m_Was;
	bool m_WasSet;
};

/// A file of size bytes, last written days before now.
void cacheFile(const QDir &folder, const QString &name, int bytes, int days, const QDateTime &now)
{
	QFile file(folder.filePath(name));
	ASSERT_TRUE(file.open(QIODevice::WriteOnly));
	file.write(QByteArray(bytes, 'x'));
	// written out first, or the close would stamp it again
	ASSERT_TRUE(file.flush());
	ASSERT_TRUE(file.setFileTime(now.addDays(-days), QFileDevice::FileModificationTime));
}

QString hashName(int i, const char *extension)
{
	return QString("%1").arg(i, 40, 16, QChar('0')) + extension;
}

} // namespace

TEST(CUTMtledDocUserFolders, oneVariableNamesTheFolderOfEveryPerUserFile)
{
	MTLEDTEST::CScratchProject project("user_folders_named");
	const QString named = QString::fromStdString(project.root()) + "/user";
	{
		CUserFolderVariable variable(QDir::toNativeSeparators(named).toUtf8());
		ASSERT_TRUE(userFolderNamed());
		EXPECT_EQ(userFolder(), named + "/");
		EXPECT_EQ(userLogFile(), named + "/nl_material_editor.log");
		EXPECT_EQ(userSettingsFile(), named + "/nl_material_editor.ini");
		EXPECT_EQ(probeCacheFolder(), named + "/cache/probe/");
		EXPECT_EQ(thumbnailCacheFolder(), named + "/cache/thumbnails/");
		// the current folder of the probe children is not a cache folder
		EXPECT_EQ(probeWorkingFolder(), named + "/nl_material_editor_probe/");
		EXPECT_FALSE(probeWorkingFolder().startsWith(probeCacheFolder()));
	}
	{
		// a folder that is not absolute names nothing, with the reason
		CUserFolderVariable variable("relative/user");
		QString error;
		EXPECT_TRUE(userFolder(&error).isEmpty());
		EXPECT_TRUE(error.contains(UserFolderVariable)) << error.toStdString();
		EXPECT_TRUE(error.contains("no absolute folder")) << error.toStdString();
		EXPECT_TRUE(probeCacheFolder().isEmpty());
	}
	{
		// without it: the local per-user NeL application directory, and the settings are the user's own store
		CUserFolderVariable variable { QByteArray() };
		ASSERT_FALSE(userFolderNamed());
		QString local = QString::fromUtf8(NLMISC::CPath::getApplicationDirectory("NeL", true).c_str());
		if (!local.endsWith('/'))
			local += '/';
		EXPECT_EQ(userFolder(), local);
		EXPECT_EQ(probeCacheFolder(), local + "cache/probe/");
		EXPECT_TRUE(userSettingsFile().isEmpty());
	}
}

TEST(CUTMtledDocUserFolders, aCacheKeepsItsBounds)
{
	MTLEDTEST::CScratchProject project("user_folders_cache");
	const QDir folder(QString::fromStdString(project.root()) + "/cache");
	ASSERT_TRUE(folder.mkpath("."));
	const QDateTime now = QDateTime::currentDateTime();
	const QRegularExpression names = probeCacheNames();
	// 0 and 1 too old; 2 to 7 of 1000 bytes each, 7 the newest
	for (int i = 0; i < 8; ++i)
		cacheFile(folder, hashName(i, ".probe"), 1000, i < 2 ? CacheFileDays + 10 - i : 20 - i, now);
	// the temporary file of a write, too old
	cacheFile(folder, hashName(8, ".probe.Ab12Cd"), 10, CacheFileDays + 1, now);
	// not a file of the cache: never removed
	cacheFile(folder, "notes.txt", 5000, CacheFileDays + 100, now);
	cacheFile(folder, hashName(9, ".png"), 5000, CacheFileDays + 100, now);

	// the age first, then the oldest until the rest is within the size
	const SCacheEviction done = evictCache(folder.path(), names, 3500, CacheFileDays, now);
	EXPECT_TRUE(done.Errors.isEmpty()) << done.Errors.join('\n').toStdString();
	EXPECT_EQ(done.Removed, 6);
	EXPECT_EQ(done.Kept, 3);
	EXPECT_EQ(done.KeptBytes, 3000);
	for (int i = 0; i < 5; ++i)
		EXPECT_FALSE(QFileInfo::exists(folder.filePath(hashName(i, ".probe")))) << i;
	for (int i = 5; i < 8; ++i)
		EXPECT_TRUE(QFileInfo::exists(folder.filePath(hashName(i, ".probe")))) << i;
	EXPECT_FALSE(QFileInfo::exists(folder.filePath(hashName(8, ".probe.Ab12Cd"))));
	EXPECT_TRUE(QFileInfo::exists(folder.filePath("notes.txt")));
	EXPECT_TRUE(QFileInfo::exists(folder.filePath(hashName(9, ".png"))));

	// within its bounds: nothing goes
	const SCacheEviction again = evictCache(folder.path(), names, 3500, CacheFileDays, now);
	EXPECT_EQ(again.Removed, 0);
	EXPECT_EQ(again.Kept, 3);
	// the thumbnails by their own names
	EXPECT_TRUE(thumbnailCacheNames().match(hashName(9, ".png")).hasMatch());
	EXPECT_FALSE(thumbnailCacheNames().match(hashName(9, ".probe")).hasMatch());
	// a folder that is not there is no error
	const SCacheEviction none = evictCache(folder.filePath("missing"), names, 0, 0, now);
	EXPECT_EQ(none.Removed + none.Kept, 0);
	EXPECT_TRUE(none.Errors.isEmpty());
}

TEST(CUTMtledDocUserFolders, theFoldersOfWorkThatAStoppedEditorLeftGoAfterADay)
{
	MTLEDTEST::CScratchProject project("user_folders_work");
	// the staging folders of Save As glTF, in the per-user cache
	EXPECT_TRUE(saveAsCacheFolder().endsWith("/cache/save_as/")) << saveAsCacheFolder().toStdString();
	const QDir folder(QString::fromStdString(project.root()) + "/cache/save_as");
	ASSERT_TRUE(folder.mkpath(".nl_material_editor_export_12_1/source"));
	{
		QFile copy(folder.filePath(".nl_material_editor_export_12_1/source/door.max"));
		ASSERT_TRUE(copy.open(QIODevice::WriteOnly));
		copy.write(QByteArray(1000, 'x'));
	}
	{
		// a file of the folder itself is no folder of work
		QFile note(folder.filePath("note.txt"));
		ASSERT_TRUE(note.open(QIODevice::WriteOnly));
		note.write("kept");
	}
	// made now: it stays while the day lasts (it may be the work of an editor that runs)
	const SCacheEviction early = evictFolders(folder.path(), CacheFolderDays, QDateTime::currentDateTime());
	EXPECT_EQ(early.Removed, 0);
	EXPECT_EQ(early.Kept, 1);
	EXPECT_EQ(early.KeptBytes, 1000);
	EXPECT_TRUE(QFileInfo::exists(folder.filePath(".nl_material_editor_export_12_1/source/door.max")));
	// a day later it goes, with what it holds; the file stays
	const SCacheEviction late = evictFolders(folder.path(), CacheFolderDays, QDateTime::currentDateTime().addDays(CacheFolderDays).addSecs(60));
	EXPECT_TRUE(late.Errors.isEmpty()) << late.Errors.join('\n').toStdString();
	EXPECT_EQ(late.Removed, 1);
	EXPECT_EQ(late.RemovedBytes, 1000);
	EXPECT_FALSE(QFileInfo::exists(folder.filePath(".nl_material_editor_export_12_1")));
	EXPECT_TRUE(QFileInfo::exists(folder.filePath("note.txt")));
	EXPECT_EQ(evictFolders(folder.filePath("missing"), CacheFolderDays, QDateTime::currentDateTime()).Removed, 0);
}
