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
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMap>
#include <QSaveFile>
#include <QStatusBar>
#include <QUndoStack>

#include "doc/document.h"
#include "doc/particle_system.h"
#include "integration_support.h"
#include "test_tree.h"
#include "ui/dependency_watcher.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"

#include <nel/misc/displayer.h>
#include <nel/misc/log.h>
#include <nel/misc/mem_stream.h>
#include <nel/3d/shape.h>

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

/// The lines NeL logs while it lives
struct SLogLines : public NLMISC::IDisplayer
{
	QStringList Lines;
	SLogLines()
	{
		NLMISC::InfoLog->addDisplayer(this);
		NLMISC::WarningLog->addDisplayer(this);
	}
	~SLogLines() override
	{
		NLMISC::InfoLog->removeDisplayer(this);
		NLMISC::WarningLog->removeDisplayer(this);
	}
	void doDisplay(const NLMISC::CLog::TDisplayInfo &args, const char *message) override
	{
		(void)args;
		Lines << QString::fromUtf8(message);
	}
};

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
	// written a minute ago, as a file is before the change below: written in the same tick of the file times, the change would
	// keep the time the watch starts from, and is not seen (see CDependencyWatcher)
	{
		QFile file(texture);
		ASSERT_TRUE(file.open(QIODevice::ReadWrite));
		ASSERT_TRUE(file.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
	}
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

// The watch alone, started from the files as their reader saw them: a file written since it was read, one gone since and one that
// is there since its reader looked for it and did not find it are taken at their settling, with no notification of the system;
// one as it was read is not, and is watched from then on
TEST(CUTMtledDependencies, theWatcherStartsFromTheFilesAsTheyWereRead)
{
	CScratchDir scratch;
	const QString written = scratch.filePath("sfx/written.ps");
	const QString gone = scratch.filePath("sfx/gone.ps");
	const QString appeared = scratch.filePath("sfx/appeared.ps");
	const QString same = scratch.filePath("sfx/same.ps");
	QDir().mkpath(QFileInfo(written).absolutePath());
	ASSERT_TRUE(writeInPlace(written, QByteArray(100, 'a')));
	ASSERT_TRUE(writeInPlace(gone, QByteArray(100, 'b')));
	ASSERT_TRUE(writeInPlace(same, QByteArray(100, 'c')));
	QMap<QString, NLMTLDOC::SFileStamp> read;
	read.insert(written, NLMTLDOC::SFileStamp::of(written));
	read.insert(gone, NLMTLDOC::SFileStamp::of(gone));
	read.insert(QDir::toNativeSeparators(appeared), NLMTLDOC::SFileStamp());
	read.insert(same, NLMTLDOC::SFileStamp::of(same));
	// after the reads, before the watch
	ASSERT_TRUE(writeInPlace(written, QByteArray(60, 'a')));
	ASSERT_TRUE(QFile::remove(gone));
	ASSERT_TRUE(writeInPlace(appeared, QByteArray(100, 'd')));
	CDependencyWatcher watcher;
	SChanges spy(&watcher);
	watcher.setFiles(QStringList() << written << gone << appeared << same, read);
	ASSERT_TRUE(waitUntil([&spy]() { return spy.count() >= 1; }, 5000)) << "the changes made before the watch started were not taken";
	pump(CDependencyWatcher::SettleMs * 3);
	ASSERT_EQ(1, spy.count());
	QStringList changed = spy.Calls[0].first;
	changed.sort(Qt::CaseInsensitive);
	QStringList expected = QStringList() << QDir::cleanPath(appeared) << QDir::cleanPath(written);
	expected.sort(Qt::CaseInsensitive);
	EXPECT_EQ(expected, changed);
	EXPECT_EQ(QStringList() << QDir::cleanPath(gone), spy.Calls[0].second);
	EXPECT_FALSE(watcher.hasPending());

	ASSERT_TRUE(writeInPlace(same, QByteArray(60, 'c')));
	ASSERT_TRUE(waitUntil([&spy]() { return spy.count() == 2; }, 5000));
	EXPECT_EQ(QStringList() << QDir::cleanPath(same), spy.Calls[1].first);
	EXPECT_TRUE(spy.Calls[1].second.isEmpty());
}

// The watch running on files a model read, the files read again by a new load (a revert, another model that reads them), then
// changed after that read: the watch takes the changes for the model that read them before; when the result of the new load is
// taken, its reads handed to the watch, each file the new load saw otherwise than the watch took it (written, gone, there since)
// is taken again for it, once it has settled, and one it saw as the watch took it is not
TEST(CUTMtledDependencies, aFileWatchedAlreadyIsTakenAgainForAReadThatSawItBeforeItsChange)
{
	CScratchDir scratch;
	const QString written = scratch.filePath("sfx/written.ps");
	const QString gone = scratch.filePath("sfx/gone.ps");
	const QString appeared = scratch.filePath("sfx/appeared.ps");
	const QString same = scratch.filePath("sfx/same.ps");
	QDir().mkpath(QFileInfo(written).absolutePath());
	ASSERT_TRUE(writeInPlace(written, QByteArray(100, 'a')));
	ASSERT_TRUE(writeInPlace(gone, QByteArray(100, 'b')));
	ASSERT_TRUE(writeInPlace(same, QByteArray(100, 'c')));
	const QStringList files = QStringList() << written << gone << appeared << same;
	const auto reads = [&]() {
		QMap<QString, NLMTLDOC::SFileStamp> read;
		for (const QString &file : files)
			read.insert(file, NLMTLDOC::SFileStamp::of(file));
		return read;
	};
	// the watch running, from the files as the first load read them
	CDependencyWatcher watcher;
	SChanges spy(&watcher);
	watcher.setFiles(files, reads());
	ASSERT_TRUE(waitUntil([&watcher]() { return !watcher.hasPending(); }, 5000));
	ASSERT_EQ(0, spy.count());

	// the new load reads the files; then they change, and the watch takes the changes (for the model that read them first)
	const QMap<QString, NLMTLDOC::SFileStamp> again = reads();
	ASSERT_TRUE(writeInPlace(written, QByteArray(60, 'a')));
	ASSERT_TRUE(QFile::remove(gone));
	ASSERT_TRUE(writeInPlace(appeared, QByteArray(100, 'd')));
	const auto filesTaken = [&spy]() {
		int count = 0;
		for (const std::pair<QStringList, QStringList> &call : spy.Calls)
			count += call.first.size() + call.second.size();
		return count;
	};
	ASSERT_TRUE(waitUntil([&]() { return filesTaken() == 3 && !watcher.hasPending(); }, 5000));
	const int taken = spy.count();

	// the result of the new load taken: what it read is handed to the watch
	watcher.setFiles(files, again);
	ASSERT_TRUE(waitUntil([&]() { return spy.count() > taken; }, 5000)) << "the files changed after the new load read them were not taken again for it";
	ASSERT_TRUE(waitUntil([&watcher]() { return !watcher.hasPending(); }, 5000));
	ASSERT_EQ(taken + 1, spy.count());
	QStringList changed = spy.Calls.back().first;
	changed.sort(Qt::CaseInsensitive);
	QStringList expected = QStringList() << QDir::cleanPath(appeared) << QDir::cleanPath(written);
	expected.sort(Qt::CaseInsensitive);
	EXPECT_EQ(expected, changed);
	EXPECT_EQ(QStringList() << QDir::cleanPath(gone), spy.Calls.back().second);

	// the reads of a load that saw the files as the watch took them: nothing to take
	watcher.setFiles(files, reads());
	EXPECT_FALSE(watcher.hasPending());
	EXPECT_EQ(taken + 1, spy.count());
}

// A texture of a material the view shows, changed on disk while the model is open: written in place, replaced by a rename,
// deleted (the material says it is not found, the view shows the magenta checks) and created again; each time the view shows the
// file as it is, the camera and the selection stay, the log says it; a file half written is never shown; a file beside it that
// no material reads changes nothing
TEST(CUTMtledDependencies, aTextureChangedOnDiskIsShownAsItIsNow)
{
	CEditorFixture f;
	f.Project.writeObjModel("models/crate.obj");
	const QString wood = f.Project.file("models/wood.png");
	ASSERT_TRUE(QFileInfo(wood).isFile());
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open("models/crate.obj", error)) << error.toStdString();
	CSceneBinding *binding = f.controller()->scene();
	CDependencyWatcher *watcher = f.controller()->dependencies();
	CViewportCore &core = f.window()->viewport()->core();
	ASSERT_TRUE(waitUntil([&]() { return watcher->files().contains(QDir::cleanPath(wood), Qt::CaseInsensitive); }, 5000))
	    << watcher->files().join(", ").toStdString();
	const TMaterialId woodMaterial = f.material("Wood");
	ASSERT_NE(0u, woodMaterial);
	core.frameAll();
	f.settle(200);
	const NLMISC::CMatrix camera = core.navigation().getViewMatrix();
	f.controller()->selectNodes(f.active()->scene()->topLevel());
	const std::vector<quint32> selected = f.active()->scene()->selectedNodes();
	ASSERT_FALSE(selected.empty());
	// an edit of the material, which stays with its undo step
	IMaterialEditTarget *edited = f.active()->materials()->editTarget(woodMaterial);
	ASSERT_TRUE(edited != nullptr);
	const bool twoSided = !edited->params().bTwoSided;
	edited->requestEdit(NLMTL::CParamKey(NLMTL::P_bTwoSided), NLMTL::CParamValue::fromBool(twoSided), SInteraction());
	const int steps = f.active()->undoStack()->count();
	ASSERT_GT(steps, 0);
	ASSERT_TRUE(f.active()->isDirty());
	f.settle(300);
	const QImage before = f.frame();
	SLogLines log;
	SChanges spy(watcher);
	const int reloads = binding->textureReloads();

	// written in place, in two halves with a pause shorter than the settling between them: never taken half written
	{
		const QByteArray bytes = pngBytes(QColor(20, 200, 40), QColor(240, 240, 240));
		QFile file(wood);
		ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		file.write(bytes.left(bytes.size() / 2));
		file.flush();
		pump(CDependencyWatcher::SettleMs / 2);
		EXPECT_EQ(0, spy.count());
		file.write(bytes.mid(bytes.size() / 2));
		file.close();
	}
	ASSERT_TRUE(waitUntil([&]() { return spy.count() == 1; }, 5000));
	f.settle(200);
	EXPECT_EQ(reloads + 1, binding->textureReloads()) << "read once, whole";
	const QImage green = f.frame();
	EXPECT_GT(differingPixels(before, green), 500) << "the view shows the file as it is now";
	{
		// the camera stays
		const NLMISC::CMatrix now = core.navigation().getViewMatrix();
		EXPECT_LT((now.getPos() - camera.getPos()).norm(), 1e-5f);
		EXPECT_LT((now.getJ() - camera.getJ()).norm(), 1e-5f);
	}
	EXPECT_EQ(selected, f.active()->scene()->selectedNodes()) << "the selection stays";
	EXPECT_EQ(twoSided, f.active()->materials()->editTarget(woodMaterial)->params().bTwoSided) << "the edit stays";
	EXPECT_EQ(steps, f.active()->undoStack()->count()) << "the undo history stays";
	EXPECT_TRUE(f.active()->isDirty());
	bool logged = false;
	for (const QString &line : log.Lines)
		logged = logged || (line.contains("wood.png") && line.contains("changed on disk"));
	EXPECT_TRUE(logged) << log.Lines.join("\n").toStdString();
	EXPECT_TRUE(f.window()->statusBar()->currentMessage().contains("wood.png changed on disk")) << f.window()->statusBar()->currentMessage().toStdString();

	// replaced by a rename, as an image editor saves
	ASSERT_TRUE(writeAndReplace(wood, pngBytes(QColor(30, 40, 220), QColor(250, 250, 30))));
	ASSERT_TRUE(waitUntil([&]() { return spy.count() == 2; }, 5000));
	f.settle(200);
	const QImage blue = f.frame();
	EXPECT_GT(differingPixels(green, blue), 500);

	// deleted: the material says the texture is not found, the view shows the magenta checks in its place
	ASSERT_TRUE(QFile::remove(wood));
	ASSERT_TRUE(waitUntil([&]() { return spy.count() == 3; }, 5000));
	f.settle(200);
	const QImage gone = f.frame();
	EXPECT_GT(differingPixels(blue, gone), 500);
	IMaterialEditTarget *target = f.active()->materials()->editTarget(woodMaterial);
	ASSERT_TRUE(target != nullptr);
	EXPECT_TRUE(target->problems().join(" ").contains("'wood.png' is not found")) << target->problems().join("\n").toStdString();
	bool said = false;
	for (const SLoadMessage &message : f.active()->loadMessages())
		said = said || (message.Material == woodMaterial && message.Text.contains("'wood.png' is not found"));
	EXPECT_TRUE(said) << "the Messages tab lists the texture not found";
	// created again: shown, and no longer a problem
	ASSERT_TRUE(writeInPlace(wood, pngBytes(QColor(30, 40, 220), QColor(250, 250, 30))));
	ASSERT_TRUE(waitUntil([&]() { return spy.count() == 4; }, 5000));
	f.settle(200);
	const QImage back = f.frame();
	EXPECT_LT(differingPixels(blue, back), 50) << "the file as it was before it was deleted";
	EXPECT_FALSE(target->problems().join(" ").contains("is not found")) << target->problems().join("\n").toStdString();
	bool still = false;
	for (const SLoadMessage &message : f.active()->loadMessages())
		still = still || message.Text.contains("is not found");
	EXPECT_FALSE(still) << "the Messages tab follows";

	// a file of the same folder that no material reads
	const int afterwards = binding->textureReloads();
	ASSERT_TRUE(writeInPlace(f.Project.file("models/unused.png"), pngBytes(Qt::red, Qt::red)));
	ASSERT_TRUE(writeAndReplace(f.Project.file("models/unused.png"), pngBytes(Qt::black, Qt::red)));
	pump(CDependencyWatcher::SettleMs * 4);
	EXPECT_EQ(4, spy.count());
	EXPECT_EQ(afterwards, binding->textureReloads());
}

// The particle system of a candle's flame, whose .ps file is replaced on disk by another system (written to another name and
// renamed over it, as a tool saves): the document reads it again, and the view draws the new system in place of the old one.
// Then the file is written broken, and deleted: the view keeps the system it read last, the status bar and the Messages tab
// say so; written again, it is read
TEST(CUTMtledDependencies, aParticleSystemReplacedOnDiskIsTheNewOne)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	CSceneBinding *binding = f.controller()->scene();
	CDependencyWatcher *watcher = f.controller()->dependencies();
	ASSERT_EQ(1u, doc->particleSystems().size());
	const QString ps = doc->particleSystems()[0].Found.File;
	ASSERT_TRUE(ps.startsWith(f.Project.graphics(), Qt::CaseInsensitive)) << ps.toStdString();
	ASSERT_TRUE(waitUntil([&]() { return watcher->files().contains(QDir::cleanPath(ps), Qt::CaseInsensitive); }, 5000));
	const quint32 view = HelperViewNodeBase + doc->particleSystems()[0].SceneNode;
	const uint32 instanceBefore = binding->particleInstance(view);
	ASSERT_NE(0u, instanceBefore);
	const NL3D::IShape *shapeBefore = f.window()->viewport()->core().shape(instanceBefore);

	// another system of the graphics checkout in its place
	QFile other(corpusGraphics() + "/sfx/buildings/brazierc.ps");
	ASSERT_TRUE(other.open(QIODevice::ReadOnly));
	const QByteArray bytes = other.readAll();
	const int reloads = binding->textureReloads();
	ASSERT_TRUE(writeAndReplace(ps, bytes));
	ASSERT_TRUE(waitUntil([&]() { return doc->particleSystems()[0].Revision > 0; }, 5000)) << "the document did not read the file again";
	f.settle(200);
	EXPECT_EQ(reloads, binding->textureReloads()) << "the .ps file was read as a texture";
	// the document holds the shape of the new file, the view an instance of a system made from it
	NLMISC::CSmartPtr<NL3D::IShape> expected;
	ASSERT_TRUE(NLMTLDOC::readParticleShape(ps, expected, error)) << error.toStdString();
	NLMISC::CMemStream a(false), b(false);
	NL3D::CShapeStream sa(doc->particleSystems()[0].Found.Shape), sb(expected);
	sa.serial(a);
	sb.serial(b);
	ASSERT_EQ(a.length(), b.length());
	EXPECT_EQ(0, memcmp(a.buffer(), b.buffer(), a.length())) << "the shape of the new file";
	const uint32 instanceAfter = binding->particleInstance(view);
	ASSERT_NE(0u, instanceAfter);
	EXPECT_NE(shapeBefore, f.window()->viewport()->core().shape(instanceAfter)) << "the view draws a system made from the new file";
	EXPECT_TRUE(binding->isParticleSystemDrawn(view));
	const NL3D::IShape *shapeRead = f.window()->viewport()->core().shape(instanceAfter);
	const auto saidInMessages = [&](const QString &what) {
		for (const SLoadMessage &message : f.active()->loadMessages())
			if (message.Text.contains(what) && message.Text.contains("keeps the particle system it read last"))
				return true;
		return false;
	};

	// written broken: not read, the system read last stays and is said as kept, not as shown as it is now
	SChanges spy(watcher);
	SLogLines log;
	ASSERT_TRUE(writeAndReplace(ps, bytes.left(bytes.size() / 3)));
	ASSERT_TRUE(waitUntil([&]() { return spy.count() == 1; }, 5000));
	f.settle(200);
	EXPECT_EQ(1u, doc->particleSystems()[0].Revision);
	EXPECT_TRUE(doc->particleSystems()[0].Stale.startsWith("does not load")) << doc->particleSystems()[0].Stale.toStdString();
	ASSERT_NE(0u, binding->particleInstance(view));
	EXPECT_EQ(shapeRead, f.window()->viewport()->core().shape(binding->particleInstance(view))) << "the system read last stays";
	EXPECT_TRUE(f.window()->errorText().contains("does not load")) << f.window()->errorText().toStdString();
	EXPECT_TRUE(f.window()->errorText().contains("keeps the particle system it read last")) << f.window()->errorText().toStdString();
	for (const QString &line : log.Lines)
		EXPECT_FALSE(line.contains("the view shows it as it is now")) << line.toStdString();
	EXPECT_TRUE(saidInMessages("does not load")) << "the Messages tab says the file does not load";

	// deleted: the same
	ASSERT_TRUE(QFile::remove(ps));
	ASSERT_TRUE(waitUntil([&]() { return spy.count() == 2; }, 5000));
	f.settle(200);
	EXPECT_EQ(shapeRead, f.window()->viewport()->core().shape(binding->particleInstance(view)));
	EXPECT_TRUE(f.window()->errorText().contains("is no longer on disk")) << f.window()->errorText().toStdString();
	EXPECT_TRUE(f.window()->errorText().contains("keeps the particle system it read last")) << f.window()->errorText().toStdString();
	EXPECT_TRUE(saidInMessages("is no longer on disk")) << "the Messages tab says the file is gone";

	// written again: read, and no longer said
	ASSERT_TRUE(writeInPlace(ps, bytes));
	ASSERT_TRUE(waitUntil([&]() { return doc->particleSystems()[0].Revision == 2; }, 5000)) << "the file that is back was not read";
	f.settle(200);
	EXPECT_TRUE(doc->particleSystems()[0].Stale.isEmpty());
	EXPECT_FALSE(saidInMessages("")) << "the Messages tab follows";
}

// The particle system of a candle's flame whose name two particle folders have, the folder of the table's flame listed first: a load
// draws the file of the first folder when it is there, else the file of the other. The view follows the files as a load finds them,
// without a new load: the file of the first folder, not there at the opening, drawn once it is written in place of the other; gone,
// the other read in its place; back, drawn again
TEST(CUTMtledDependencies, theParticleSystemOfTheFirstFolderWithItsNameIsDrawn)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	const QString first = f.Project.file("sfx/buildings/fy_candle_flame.ps");
	QFile in(first);
	ASSERT_TRUE(in.open(QIODevice::ReadOnly)) << first.toStdString();
	const QByteArray flame = in.readAll();
	in.close();
	// another system of the checkout under the same name in a second particle folder, listed after the first
	QFile brazier(corpusGraphics() + "/sfx/buildings/brazierc.ps");
	ASSERT_TRUE(brazier.open(QIODevice::ReadOnly));
	const QByteArray other = brazier.readAll();
	ASSERT_NE(flame, other);
	const QString second = f.Project.file("sfx/other/fy_candle_flame.ps");
	ASSERT_TRUE(QDir().mkpath(QFileInfo(second).absolutePath()));
	ASSERT_TRUE(writeInPlace(second, other));
	f.Project.writeWorkspaceProject(CIntegrationProject::ParticleWorkspaceProject,
	    "PsSourceDirectories = [ ]\nPsSourceDirectories += [ \"sfx/buildings\" ]\nPsSourceDirectories += [ \"sfx/other\" ]\n");
	// (not in the first folder at the opening)
	ASSERT_TRUE(QFile::remove(first));
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	CSceneBinding *binding = f.controller()->scene();
	CDependencyWatcher *watcher = f.controller()->dependencies();
	ASSERT_EQ(1u, doc->particleSystems().size());
	const auto drawsFile = [&](const QString &path) { return QDir::cleanPath(path).compare(doc->particleSystems()[0].Found.File, Qt::CaseInsensitive) == 0; };
	// the shape the document holds is the one of the file
	const auto readFrom = [&](const QString &path) {
		NLMISC::CSmartPtr<NL3D::IShape> expected;
		QString why;
		if (!doc->particleSystems()[0].Found.Shape || !NLMTLDOC::readParticleShape(path, expected, why))
			return false;
		NLMISC::CMemStream a(false), b(false);
		NL3D::CShapeStream sa(doc->particleSystems()[0].Found.Shape), sb(expected);
		sa.serial(a);
		sb.serial(b);
		return a.length() == b.length() && memcmp(a.buffer(), b.buffer(), a.length()) == 0;
	};
	ASSERT_TRUE(drawsFile(second)) << doc->particleSystems()[0].Found.File.toStdString();
	const quint32 view = HelperViewNodeBase + doc->particleSystems()[0].SceneNode;
	ASSERT_NE(0u, binding->particleInstance(view));
	ASSERT_TRUE(waitUntil([&]() { return watcher->files().contains(QDir::cleanPath(first), Qt::CaseInsensitive); }, 5000))
	    << "the file of its name in the folder listed first is not watched for";

	// written in the first folder: drawn in place of the other
	uint32 revision = doc->particleSystems()[0].Revision;
	ASSERT_TRUE(writeInPlace(first, flame));
	EXPECT_TRUE(waitUntil([&]() { return drawsFile(first); }, 5000)) << "the view stays on " << doc->particleSystems()[0].Found.File.toStdString();
	f.settle(200);
	EXPECT_GT(doc->particleSystems()[0].Revision, revision);
	EXPECT_TRUE(readFrom(first));
	EXPECT_EQ(QStringList() << QDir::cleanPath(second).toLower(), QStringList() << doc->particleSystems()[0].Found.Others.value(0).toLower());
	EXPECT_TRUE(binding->isParticleSystemDrawn(view));
	const NL3D::IShape *firstShape = f.window()->viewport()->core().shape(binding->particleInstance(view));

	// gone: the other read in its place
	revision = doc->particleSystems()[0].Revision;
	ASSERT_TRUE(QFile::remove(first));
	ASSERT_TRUE(waitUntil([&]() { return drawsFile(second); }, 5000)) << "the file of the other folder was not read in place of the one gone";
	f.settle(200);
	EXPECT_GT(doc->particleSystems()[0].Revision, revision);
	EXPECT_TRUE(readFrom(second));
	ASSERT_NE(0u, binding->particleInstance(view));
	EXPECT_NE(firstShape, f.window()->viewport()->core().shape(binding->particleInstance(view)));
	EXPECT_TRUE(binding->isParticleSystemDrawn(view));

	// back: drawn again
	revision = doc->particleSystems()[0].Revision;
	ASSERT_TRUE(writeInPlace(first, flame));
	EXPECT_TRUE(waitUntil([&]() { return drawsFile(first); }, 5000)) << "the view stays on " << doc->particleSystems()[0].Found.File.toStdString();
	f.settle(200);
	EXPECT_GT(doc->particleSystems()[0].Revision, revision);
	EXPECT_TRUE(doc->particleSystems()[0].Stale.isEmpty()) << doc->particleSystems()[0].Stale.toStdString();
	EXPECT_TRUE(readFrom(first));
	EXPECT_TRUE(binding->isParticleSystemDrawn(view));
	EXPECT_TRUE(watcher->files().contains(QDir::cleanPath(first), Qt::CaseInsensitive)) << "the file that is back is not watched";
}

// A particle system written after the load read it and before the watch of the view started (here as the scene becomes open,
// before the view's files are listed for the watch; an endpoint client that writes the file once doc.open answers does the same)
// is taken: the view keeps the system it read and says the file does not load; written whole again, it is read
TEST(CUTMtledDependencies, aParticleSystemWrittenAsTheSceneOpensIsTaken)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	const QString ps = f.Project.file("sfx/buildings/fy_candle_flame.ps");
	QFile in(ps);
	ASSERT_TRUE(in.open(QIODevice::ReadOnly));
	const QByteArray bytes = in.readAll();
	in.close();
	// written broken as the scene becomes open, in the same turn of the event loop
	bool written = false;
	QObject context;
	QObject::connect(f.controller(), &CSessionController::sceneChanged, &context, [&]() {
		if (!written && f.controller()->sceneState() == CSessionController::SceneOpen)
			written = writeAndReplace(ps, bytes.left(bytes.size() / 3));
	});
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	ASSERT_TRUE(written);
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_EQ(1u, doc->particleSystems().size());
	ASSERT_EQ(0, QDir::cleanPath(ps).compare(doc->particleSystems()[0].Found.File, Qt::CaseInsensitive)) << doc->particleSystems()[0].Found.File.toStdString();
	ASSERT_TRUE(doc->particleSystems()[0].Found.Shape) << "the load read the file whole";
	ASSERT_TRUE(waitUntil([&]() { return !doc->particleSystems()[0].Stale.isEmpty(); }, 5000)) << "the file written before the watch started was not taken";
	EXPECT_TRUE(doc->particleSystems()[0].Stale.startsWith("does not load")) << doc->particleSystems()[0].Stale.toStdString();
	EXPECT_TRUE(f.window()->errorText().contains("keeps the particle system it read last")) << f.window()->errorText().toStdString();

	ASSERT_TRUE(writeAndReplace(ps, bytes));
	ASSERT_TRUE(waitUntil([&]() { return doc->particleSystems()[0].Revision == 1; }, 5000)) << "the file written whole again was not read";
	EXPECT_TRUE(doc->particleSystems()[0].Stale.isEmpty());
}

// Files the view looked for and did not find are watched for: the particle system of a candle's flame and a texture of a material,
// missing when the model is opened, are taken when they appear (the .ps file in its particle folder, the texture in its texture
// folder), the system drawn and the material no longer saying its texture is not found
TEST(CUTMtledDependencies, filesNotFoundAtTheOpeningAreTakenWhenTheyAppear)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	// a texture of the table in a texture folder of the project, and the .ps file, gone before the opening
	QFile config(f.Project.workspace() + "/" + CIntegrationProject::TextureWorkspaceProject + "/directories.py");
	ASSERT_TRUE(config.open(QIODevice::ReadOnly));
	const QString configText = QString::fromUtf8(config.readAll());
	config.close();
	QString texture;
	for (const QString &copied : f.Project.copiedFiles())
		if (texture.isEmpty() && (copied.endsWith(".tga", Qt::CaseInsensitive) || copied.endsWith(".png", Qt::CaseInsensitive))
		    && configText.contains("\"" + QFileInfo(copied).path() + "\""))
			texture = f.Project.file(copied);
	ASSERT_FALSE(texture.isEmpty()) << "no texture of the table in a texture folder";
	const QString ps = f.Project.file("sfx/buildings/fy_candle_flame.ps");
	QByteArray psBytes, textureBytes;
	for (const std::pair<QString, QByteArray *> &one : { std::make_pair(ps, &psBytes), std::make_pair(texture, &textureBytes) })
	{
		QFile in(one.first);
		ASSERT_TRUE(in.open(QIODevice::ReadOnly)) << one.first.toStdString();
		*one.second = in.readAll();
		in.close();
		ASSERT_TRUE(QFile::remove(one.first));
	}
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	CSceneBinding *binding = f.controller()->scene();
	CDependencyWatcher *watcher = f.controller()->dependencies();
	ASSERT_EQ(1u, doc->particleSystems().size());
	ASSERT_TRUE(doc->particleSystems()[0].Found.File.isEmpty());
	const quint32 view = HelperViewNodeBase + doc->particleSystems()[0].SceneNode;
	EXPECT_EQ(0u, binding->particleInstance(view));
	const auto notFound = [&]() {
		for (const SLoadMessage &message : f.active()->loadMessages())
			if (message.Text.contains(QFileInfo(texture).fileName(), Qt::CaseInsensitive) && message.Text.contains("not found"))
				return true;
		return false;
	};
	EXPECT_TRUE(notFound());
	ASSERT_TRUE(waitUntil([&]() { return watcher->files().contains(QDir::cleanPath(ps), Qt::CaseInsensitive); }, 5000)) << "the .ps file is not watched for";
	EXPECT_TRUE(watcher->files().contains(QDir::cleanPath(texture), Qt::CaseInsensitive)) << "the texture is not watched for";

	ASSERT_TRUE(writeInPlace(ps, psBytes));
	ASSERT_TRUE(waitUntil([&]() { return doc->particleSystems()[0].Revision > 0; }, 5000)) << "the .ps file that appeared was not read";
	f.settle(200);
	EXPECT_EQ(QDir::cleanPath(ps).toLower(), doc->particleSystems()[0].Found.File.toLower());
	EXPECT_EQ(0u, doc->sceneNode(doc->particleSystems()[0].SceneNode)->HelperProblems & NLMTLDOC::SceneHelperParticles);
	EXPECT_NE(0u, binding->particleInstance(view));

	ASSERT_TRUE(writeInPlace(texture, textureBytes));
	ASSERT_TRUE(waitUntil([&]() { return !notFound(); }, 5000)) << "the texture that appeared was not taken";
}

// The texture folders of the build workspace while a scene is open: a directories.py that comes to list the folder of a texture the
// view did not find is taken when it has settled (the view shows the texture, its material no longer says it, the watch goes on in
// the new folder), and one that no longer lists it takes it away again
TEST(CUTMtledDependencies, aChangeOfTheTextureFoldersOfTheWorkspaceIsTaken)
{
	CEditorFixture f;
	f.Project.writeObjModel("models/crate.obj");
	const QString moved = f.Project.file("stuff/maps/wood.png");
	QDir().mkpath(QFileInfo(moved).absolutePath());
	ASSERT_TRUE(QFile::rename(f.Project.file("models/wood.png"), moved));
	const QString lists = "common/props";
	const QString file = f.Project.workspace() + "/" + lists + "/directories.py";
	f.Project.writeWorkspaceProject(lists, "ShapeSourceDirectories = [ \"models\" ]\nMapSourceDirectories = [ ]\n");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open("models/crate.obj", error)) << error.toStdString();
	CDependencyWatcher *watcher = f.controller()->dependencies();
	ASSERT_TRUE(waitUntil([&]() { return watcher->files().contains(QDir::cleanPath(file), Qt::CaseInsensitive); }, 5000)) << "the directories.py is not watched";
	const auto notFound = [&]() {
		for (const SLoadMessage &message : f.active()->loadMessages())
			if (message.Text.contains("'wood.png' is not found"))
				return true;
		return false;
	};
	EXPECT_TRUE(notFound());
	const QImage without = f.frame();
	const QString said = f.window()->errorText();
	SChanges spy(watcher);
	SLogLines log;

	f.Project.writeWorkspaceProject(lists, "ShapeSourceDirectories = [ \"models\" ]\nMapSourceDirectories = [ \"stuff/maps\" ]\n");
	ASSERT_TRUE(waitUntil([&]() { return !notFound(); }, 5000)) << "the folder the workspace lists now was not taken";
	ASSERT_EQ(1, spy.count());
	EXPECT_EQ(QStringList() << QDir::cleanPath(file), spy.Calls[0].first);
	EXPECT_TRUE(log.Lines.join("\n").contains("the texture folders of the build workspace are read again")) << log.Lines.join("\n").toStdString();
	EXPECT_EQ(said.toStdString(), f.window()->errorText().toStdString()) << "a file of the workspace is no texture that changed";
	f.settle(200);
	const QImage with = f.frame();
	EXPECT_NE(without, with) << "the view shows the placeholder still";
	EXPECT_TRUE(waitUntil([&]() { return watcher->files().contains(QDir::cleanPath(moved), Qt::CaseInsensitive); }, 5000)) << "the texture found is not watched";

	f.Project.writeWorkspaceProject(lists, "ShapeSourceDirectories = [ \"models\" ]\nMapSourceDirectories = [ ] # none\n");
	ASSERT_TRUE(waitUntil([&]() { return notFound(); }, 5000)) << "the folder the workspace no longer lists is looked in still";
	f.settle(200);
	EXPECT_EQ(without, f.frame());
}

// The particle system of a candle's flame whose .ps file is broken when the model is opened, then saved whole (written to another
// name and renamed over it): the view draws none of it at first, which the problem mark of its node, its Export line, the Messages
// tab and the count of View > Show say; once the file is whole, the view draws it, and none of them says anything any more
TEST(CUTMtledDependencies, aParticleSystemFixedOnDiskIsDrawnAndNoLongerSaid)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const QString file = "stuff/fyros/decors/constructions/fy_acc_table_b.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	const QString ps = f.Project.file("sfx/buildings/fy_candle_flame.ps");
	QFile in(ps);
	ASSERT_TRUE(in.open(QIODevice::ReadOnly)) << ps.toStdString();
	const QByteArray good = in.readAll();
	in.close();
	ASSERT_TRUE(writeInPlace(ps, good.left(good.size() / 3)));
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	CSceneBinding *binding = f.controller()->scene();
	ASSERT_EQ(1u, doc->particleSystems().size());
	const quint32 node = doc->particleSystems()[0].SceneNode;
	const quint32 view = HelperViewNodeBase + node;
	const auto said = [&]() {
		for (const SLoadMessage &message : f.active()->loadMessages())
			if (message.Text.contains("fy_candle_flame.ps", Qt::CaseInsensitive) && message.Text.contains("does not load"))
				return true;
		return false;
	};
	EXPECT_NE(0u, doc->sceneNode(node)->HelperProblems & NLMTLDOC::SceneHelperParticles);
	EXPECT_TRUE(doc->sceneNode(node)->ExportText.contains("which does not load (")) << doc->sceneNode(node)->ExportText.toStdString();
	EXPECT_TRUE(said());
	EXPECT_TRUE(f.window()->showAction(ShowParticles)->text().endsWith("(1, 1 not drawn)")) << f.window()->showAction(ShowParticles)->text().toStdString();
	EXPECT_EQ(0u, binding->particleInstance(view));

	ASSERT_TRUE(writeAndReplace(ps, good));
	ASSERT_TRUE(waitUntil([&]() { return doc->particleSystems()[0].Revision > 0; }, 5000)) << "the document did not read the file again";
	f.settle(200);
	EXPECT_EQ(0u, doc->sceneNode(node)->HelperProblems & NLMTLDOC::SceneHelperParticles) << "the problem mark goes";
	EXPECT_TRUE(doc->sceneNode(node)->ExportText.contains("the view shows")) << doc->sceneNode(node)->ExportText.toStdString();
	EXPECT_FALSE(said()) << "the Messages tab follows";
	EXPECT_TRUE(f.window()->showAction(ShowParticles)->text().endsWith("(1)")) << f.window()->showAction(ShowParticles)->text().toStdString();
	EXPECT_NE(0u, binding->particleInstance(view));
	EXPECT_TRUE(binding->isParticleSystemDrawn(view));
}
