/**
 * \file panoply_view.cpp
 * \brief The panoply colors of the view: the textures of the scene in a color variant as the build's panoply
 * makes it, calculated in a thread of their own and kept in memory within a bound.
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

#include "viewport/panoply_view.h"

#include "viewport/preview_material.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/debug.h>

#include <nel/3d/material.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QThread>

#include <algorithm>
#include <cstring>
#include <new>

// ---------------------------------------------------------------------------------------------
// CPanoplyTexture

CPanoplyTexture::CPanoplyTexture()
{
}

CPanoplyTexture::CPanoplyTexture(const std::shared_ptr<const NLMISC::CBitmap> &picture, const std::string &shareName)
    : m_Picture(picture)
    , m_ShareName(shareName)
{
}

void CPanoplyTexture::doGenerate(bool async)
{
	(void)async;
	if (!m_Picture)
	{
		makeDummy();
		return;
	}
	NLMISC::CBitmap &self = *this;
	self = *m_Picture;
}

void CPanoplyTexture::serial(NLMISC::IStream &f)
{
	(void)f;
	// the editor's textures live in memory only
	nlstop;
}

// ---------------------------------------------------------------------------------------------
// CPanoplyView

namespace {

QString slotTitle(const std::string &mask)
{
	// the masks of the game's color slots (the client's skin, user color, hair and eyes)
	if (mask == "skin")
		return "Skin";
	if (mask == "user")
		return "User color";
	if (mask == "hair")
		return "Hair";
	if (mask == "eyes")
		return "Eyes";
	return QString::fromStdString(mask);
}

QString stamp(const QString &file)
{
	const QFileInfo info(file);
	return QString("%1:%2").arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
}

QString cleanFile(const QString &file)
{
	return QDir::cleanPath(QDir::fromNativeSeparators(file));
}

} // namespace

CPanoplyView::CPanoplyView(QObject *parent)
    : QObject(parent)
{
	m_ReadyTimer.setSingleShot(true);
	m_ReadyTimer.setInterval(30);
	connect(&m_ReadyTimer, &QTimer::timeout, this, &CPanoplyView::variantsReady);
	m_Thread = std::thread(&CPanoplyView::run, this);
}

CPanoplyView::~CPanoplyView()
{
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		m_Stop = true;
		m_Queue.clear();
	}
	m_Wake.notify_all();
	// the variant being calculated ends first (a picture of a character takes some milliseconds)
	m_Thread.join();
}

QString CPanoplyView::keyOf(const QString &file)
{
#ifdef Q_OS_WIN
	return cleanFile(file).toLower();
#else
	return cleanFile(file);
#endif
}

QString CPanoplyView::variantKey(const NLMTLDOC::STexturePanoply &texture, const NLMTLDOC::SPanoplyVariantJob &job)
{
	// the files as they are now and the values of the colors: an edited texture, mask or configuration is another key
	QString key = keyOf(job.Texture) + "|" + job.FileName + "|" + stamp(job.Texture) + (job.DividedBy2 ? "|d4" : "");
	for (size_t i = 0; i < job.MaskFiles.size(); ++i)
	{
		const NLPANOPLY::CColorModifier &m = job.Modifiers[i];
		const float values[5] = { m.Hue, m.Lightness, m.Saturation, m.Luminosity, m.Contrast };
		uint32 bits[5];
		memcpy(bits, values, sizeof(bits));
		key += QString("|%1:%2").arg(keyOf(job.MaskFiles[i]), stamp(job.MaskFiles[i]));
		for (uint32 b : bits)
			key += QString(":%1").arg(b, 8, 16, QChar('0'));
	}
	(void)texture;
	return key;
}

void CPanoplyView::setScene(const QStringList &files, const std::shared_ptr<const NLMTLDOC::SPanoplySettings> &settings, bool sceneShown)
{
	QStringList order;
	for (const QString &file : files)
	{
		const QString key = keyOf(file);
		if (!order.contains(key))
			order << key;
	}
	if (settings == m_Settings && sceneShown == m_SceneShown && order == m_Order)
		return;
	if (settings != m_Settings)
	{
		// the settings are read again at every load (a Revert or a Reload too) and when the Select Texture dialog reads the
		// workspace again: the folders are listed again and what failed is tried again
		m_Listings.clear();
		m_Failed.clear();
	}
	m_Settings = settings;
	m_SceneShown = sceneShown;
	m_Textures.clear();
	m_Order.clear();
	if (settings && sceneShown)
	{
		for (const QString &file : files)
		{
			const QString key = keyOf(file);
			if (m_Textures.count(key))
				continue;
			m_Textures[key] = NLMTLDOC::texturePanoply(*settings, cleanFile(file), m_Listings);
			m_Order << key;
		}
	}
	updateSlots();
	rebuildWanted();
}

void CPanoplyView::setChoice(bool enabled, const NLMTLDOC::TPanoplyChoice &colors)
{
	m_Enabled = enabled;
	for (NLMTLDOC::TPanoplyChoice::const_iterator it = colors.begin(); it != colors.end(); ++it)
		m_Colors[it->first] = it->second;
	updateSlots();
	rebuildWanted();
}

void CPanoplyView::updateSlots()
{
	m_Slots.clear();
	m_Reason.clear();
	if (!m_SceneShown)
	{
		m_Reason = "No scene is open.";
		return;
	}
	if (!m_Settings)
	{
		m_Reason = "The scene is in no project: the panoply settings come from the build workspace of a project.";
		return;
	}
	if (m_Settings->Workspace.isEmpty())
	{
		m_Reason = "The project is a graphics folder without a project root: the panoply settings are in the build workspace of a project root "
		           "(leveldesign/workspace).";
		return;
	}
	if (!m_Settings->WorkspaceExists)
	{
		m_Reason = QString("The project has no build workspace (%1), where the panoply settings are.").arg(QDir::toNativeSeparators(m_Settings->Workspace));
		return;
	}
	if (m_Settings->Entries.empty())
	{
		m_Reason = "The build workspace of the project defines no panoply (MapPanoplySourceDirectories of a directories.py).";
		return;
	}
	// the slots in the order of the masks in the configurations
	std::map<std::string, int> rank;
	QString problem;
	int withoutMasks = 0;
	for (const QString &key : m_Order)
	{
		const NLMTLDOC::STexturePanoply &texture = m_Textures[key];
		if (!texture.covered())
		{
			if (problem.isEmpty() && !texture.Problem.isEmpty())
				problem = texture.Problem;
			continue;
		}
		if (texture.Masks.empty())
			++withoutMasks;
		for (const NLMTLDOC::STexturePanoply::SMask &mask : texture.Masks)
		{
			const NLPANOPLY::CColorMask &colors = texture.Entry->Config.Masks[mask.Index];
			std::vector<SSlot>::iterator slot = std::find_if(m_Slots.begin(), m_Slots.end(), [&colors](const SSlot &s) { return s.Mask == colors.MaskExt; });
			if (slot == m_Slots.end())
			{
				SSlot fresh;
				fresh.Mask = colors.MaskExt;
				fresh.Title = slotTitle(colors.MaskExt);
				m_Slots.push_back(fresh);
				slot = m_Slots.end() - 1;
				rank[colors.MaskExt] = mask.Index;
			}
			rank[colors.MaskExt] = std::min(rank[colors.MaskExt], mask.Index);
			for (const NLPANOPLY::CColorModifier &color : colors.CMs)
			{
				if (std::find(slot->Colors.begin(), slot->Colors.end(), color.ColID) == slot->Colors.end())
					slot->Colors.push_back(color.ColID);
			}
		}
	}
	// a mask without colors offers nothing
	m_Slots.erase(std::remove_if(m_Slots.begin(), m_Slots.end(), [](const SSlot &s) { return s.Colors.empty(); }), m_Slots.end());
	std::stable_sort(m_Slots.begin(), m_Slots.end(), [&rank](const SSlot &a, const SSlot &b) { return rank[a.Mask] < rank[b.Mask]; });
	for (SSlot &slot : m_Slots)
	{
		NLMTLDOC::TPanoplyChoice::const_iterator chosen = m_Colors.find(slot.Mask);
		slot.Chosen = chosen != m_Colors.end() && std::find(slot.Colors.begin(), slot.Colors.end(), chosen->second) != slot.Colors.end() ? chosen->second : slot.Colors.front();
	}
	if (!m_Slots.empty())
		return;
	if (!problem.isEmpty())
	{
		m_Reason = QString("The panoply colors of the scene's textures cannot be shown: %1").arg(problem);
		return;
	}
	if (withoutMasks > 0)
	{
		m_Reason = "The textures of the scene that the panoply takes have no masks: the panoply writes them as they are.";
		return;
	}
	QStringList folders;
	QString unusable;
	for (const std::shared_ptr<const NLMTLDOC::SPanoplyEntry> &entry : m_Settings->Entries)
	{
		if (entry->Usable)
			folders << entry->TextureFolderWritten;
		else if (unusable.isEmpty())
			unusable = entry->Reason;
	}
	m_Reason = QString("No texture of the scene is in a folder of the panoply settings of the workspace%1.")
	               .arg(folders.isEmpty() ? QString() : QString(" (%1)").arg(folders.join(", ")));
	if (!unusable.isEmpty())
		m_Reason += " " + unusable;
	else if (!m_Settings->Unknown.isEmpty())
		m_Reason += " " + m_Settings->Unknown.front();
}

NLMTLDOC::TPanoplyChoice CPanoplyView::effectiveChoice() const
{
	NLMTLDOC::TPanoplyChoice choice;
	for (const SSlot &slot : m_Slots)
		choice[slot.Mask] = slot.Chosen;
	return choice;
}

QString CPanoplyView::variantText() const
{
	if (!m_Enabled || m_Slots.empty())
		return "Off";
	QStringList ids;
	for (const SSlot &slot : m_Slots)
		ids << QString::fromStdString(slot.Chosen);
	return ids.join(" ");
}

void CPanoplyView::rebuildWanted()
{
	m_Wanted.clear();
	std::vector<SJob> jobs;
	QString running;
	if (m_Enabled && !m_Slots.empty())
	{
		const NLMTLDOC::TPanoplyChoice choice = effectiveChoice();
		std::set<QString> seen;
		for (const QString &key : m_Order)
		{
			const NLMTLDOC::STexturePanoply &texture = m_Textures[key];
			// a texture without masks too: the build writes it as it writes the variants (at the depth of its source, the
			// first mip level, half its size in the d4 folder)
			if (!texture.covered())
				continue;
			SWanted wanted;
			QString error;
			if (!NLMTLDOC::makePanoplyVariantJob(texture, choice, wanted.Job, error))
			{
				wanted.Error = error;
			}
			else
			{
				wanted.VariantKey = variantKey(texture, wanted.Job);
				std::map<QString, SCached>::iterator cached = m_Cache.find(wanted.VariantKey);
				if (cached != m_Cache.end())
					cached->second.Use = ++m_UseClock;
				else if (!m_Failed.count(wanted.VariantKey) && seen.insert(wanted.VariantKey).second)
				{
					SJob job;
					job.Key = wanted.VariantKey;
					job.Job = wanted.Job;
					jobs.push_back(job);
				}
			}
			m_Wanted[key] = wanted;
		}
	}
	m_Queued.clear();
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		// what the thread calculates now ends and lands in the memory; a job of an earlier choice that is not wanted goes
		m_Queue.clear();
		for (const SJob &job : jobs)
		{
			if (job.Key != m_RunningKey)
				m_Queue.push_back(job);
			m_Queued.insert(job.Key);
		}
	}
	m_Wake.notify_one();
	// what is in memory, the source textures and the placeholders show at once; the calculated variants as they come
	m_ReadyTimer.stop();
	emit variantsReady();
	emit stateChanged();
	if (m_Queued.empty() && m_Enabled && !m_Slots.empty())
		emit finished();
}

void CPanoplyView::run()
{
	for (;;)
	{
		SJob job;
		{
			std::unique_lock<std::mutex> lock(m_Mutex);
			m_Wake.wait(lock, [this]() { return m_Stop || !m_Queue.empty(); });
			if (m_Stop)
				return;
			job = m_Queue.front();
			m_Queue.pop_front();
			m_RunningKey = job.Key;
		}
		std::shared_ptr<NLMISC::CBitmap> picture(new NLMISC::CBitmap());
		QString error;
		bool ok = false;
		try
		{
			ok = NLMTLDOC::computePanoplyVariant(job.Job, *picture, error);
		}
		catch (const std::bad_alloc &)
		{
			error = QString("There is not enough memory to calculate the colors of '%1'.").arg(QDir::toNativeSeparators(job.Job.Texture));
		}
		catch (const std::exception &e)
		{
			error = QString("The colors of '%1' cannot be calculated: %2").arg(QDir::toNativeSeparators(job.Job.Texture), QString::fromUtf8(e.what()));
		}
		std::shared_ptr<const NLMISC::CBitmap> result;
		if (ok)
			result = picture;
		const QString key = job.Key;
		QMetaObject::invokeMethod(
		    this, [this, key, result, error]() { onResult(key, result, error); }, Qt::QueuedConnection);
		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			m_RunningKey.clear();
		}
	}
}

void CPanoplyView::onResult(const QString &key, const std::shared_ptr<const NLMISC::CBitmap> &picture, const QString &error)
{
	const bool wanted = m_Queued.erase(key) > 0;
	if (picture)
	{
		SCached cached;
		cached.Picture = picture;
		cached.Bytes = (qint64)picture->getWidth() * picture->getHeight() * 4;
		cached.Use = ++m_UseClock;
		std::map<QString, SCached>::iterator existing = m_Cache.find(key);
		if (existing != m_Cache.end())
			m_CacheBytes -= existing->second.Bytes;
		m_Cache[key] = cached;
		m_CacheBytes += cached.Bytes;
		trimCache();
	}
	else
	{
		m_Failed[key] = error;
	}
	if (!wanted)
		return;
	signalReady();
	emit stateChanged();
	if (m_Queued.empty())
		emit finished();
}

void CPanoplyView::trimCache()
{
	std::set<QString> wanted;
	for (std::map<QString, SWanted>::const_iterator it = m_Wanted.begin(); it != m_Wanted.end(); ++it)
		wanted.insert(it->second.VariantKey);
	while (m_CacheBytes > CacheBytes)
	{
		// the least recently wanted that the scene does not show now
		std::map<QString, SCached>::iterator oldest = m_Cache.end();
		for (std::map<QString, SCached>::iterator it = m_Cache.begin(); it != m_Cache.end(); ++it)
		{
			if (!wanted.count(it->first) && (oldest == m_Cache.end() || it->second.Use < oldest->second.Use))
				oldest = it;
		}
		if (oldest == m_Cache.end())
			break;
		m_CacheBytes -= oldest->second.Bytes;
		m_Cache.erase(oldest);
	}
}

void CPanoplyView::signalReady()
{
	if (!m_ReadyTimer.isActive())
		m_ReadyTimer.start();
}

int CPanoplyView::failed() const
{
	int count = 0;
	for (std::map<QString, SWanted>::const_iterator it = m_Wanted.begin(); it != m_Wanted.end(); ++it)
		count += !it->second.Error.isEmpty() || m_Failed.count(it->second.VariantKey) ? 1 : 0;
	return count;
}

std::vector<CPanoplyView::STexture> CPanoplyView::textures() const
{
	std::vector<STexture> result;
	for (const QString &key : m_Order)
	{
		const NLMTLDOC::STexturePanoply &texture = m_Textures.at(key);
		if (!texture.covered() && texture.Problem.isEmpty())
			continue;
		STexture t;
		t.File = texture.Texture;
		t.Note = texture.Note;
		if (!texture.covered())
		{
			t.Reason = texture.Problem;
			t.Unusable = true;
			result.push_back(t);
			continue;
		}
		t.Panoply = texture.Entry->Source;
		for (const NLMTLDOC::STexturePanoply::SMask &mask : texture.Masks)
			t.Masks << QString::fromStdString(texture.Entry->Config.Masks[mask.Index].MaskExt);
		std::map<QString, SWanted>::const_iterator wanted = m_Wanted.find(key);
		if (wanted == m_Wanted.end())
			t.Reason = "The panoply colors are off.";
		else if (!wanted->second.Error.isEmpty())
		{
			t.State = STexture::Failed;
			t.Reason = wanted->second.Error;
		}
		else
		{
			t.Variant = wanted->second.Job.FileName;
			std::map<QString, QString>::const_iterator failure = m_Failed.find(wanted->second.VariantKey);
			if (failure != m_Failed.end())
			{
				t.State = STexture::Failed;
				t.Reason = failure->second;
			}
			else if (m_Cache.count(wanted->second.VariantKey))
				t.State = STexture::Shown;
			else
				t.State = STexture::Calculating;
		}
		result.push_back(t);
	}
	return result;
}

QString CPanoplyView::stateText() const
{
	if (m_Slots.empty())
		return m_Reason;
	if (!m_Enabled)
		return QString("Off: the textures as they are.");
	int shown = 0, waiting = 0, failures = 0, unusable = 0;
	QString firstFailure, firstUnusable;
	for (const STexture &t : textures())
	{
		shown += t.State == STexture::Shown ? 1 : 0;
		waiting += t.State == STexture::Calculating ? 1 : 0;
		if (t.State == STexture::Failed)
		{
			++failures;
			if (firstFailure.isEmpty())
				firstFailure = t.Reason;
		}
		if (t.Unusable)
		{
			++unusable;
			if (firstUnusable.isEmpty())
				firstUnusable = t.Reason;
		}
	}
	QString text = QString("%1: %2 %3 in these colors").arg(variantText()).arg(shown).arg(shown == 1 ? "texture" : "textures");
	if (waiting > 0)
		text += QString(", %1 being calculated").arg(waiting);
	text += ".";
	if (failures > 0)
		text += QString(" %1 %2 no such colors in the game (magenta checks): %3").arg(failures).arg(failures == 1 ? "has" : "have").arg(firstFailure);
	if (unusable > 0)
		text += QString(" %1 %2 shown as %3: %4").arg(unusable).arg(unusable == 1 ? "texture is" : "textures are").arg(unusable == 1 ? "it is" : "they are").arg(firstUnusable);
	return text;
}

QString CPanoplyView::textureNote(const QString &file) const
{
	if (!m_Enabled || m_Slots.empty())
		return QString();
	const QString key = keyOf(file);
	std::map<QString, NLMTLDOC::STexturePanoply>::const_iterator found = m_Textures.find(key);
	if (found == m_Textures.end())
		return QString();
	const NLMTLDOC::STexturePanoply &texture = found->second;
	QString note;
	if (!texture.covered())
		note = texture.Problem.isEmpty() ? QString() : QString("Panoply colors: shown as it is. %1").arg(texture.Problem);
	else
	{
		std::map<QString, SWanted>::const_iterator wanted = m_Wanted.find(key);
		if (wanted == m_Wanted.end())
			return QString();
		std::map<QString, QString>::const_iterator failure = m_Failed.find(wanted->second.VariantKey);
		if (!wanted->second.Error.isEmpty())
			note = QString("Panoply colors: magenta checks. %1").arg(wanted->second.Error);
		else if (failure != m_Failed.end())
			note = QString("Panoply colors: magenta checks. %1").arg(failure->second);
		else if (m_Cache.count(wanted->second.VariantKey) && texture.Masks.empty())
			note = QString("Panoply colors: it has no masks; shown as %1, as the build writes it in every color.").arg(wanted->second.Job.FileName);
		else if (m_Cache.count(wanted->second.VariantKey))
			note = QString("Panoply colors: shown as %1, as the build writes it.").arg(wanted->second.Job.FileName);
		else
			note = QString("Panoply colors: %1 is being calculated; the texture is shown as it is until then.").arg(wanted->second.Job.FileName);
	}
	if (!note.isEmpty() && !texture.Note.isEmpty())
		note += " " + texture.Note;
	return note;
}

void CPanoplyView::apply(NL3D::CMaterial &material) const
{
	if (!m_Enabled || m_Wanted.empty())
		return;
	for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
	{
		CPreviewTextureFile *file = dynamic_cast<CPreviewTextureFile *>(material.getTexture((uint8)stage));
		if (!file)
			continue;
		std::map<QString, SWanted>::const_iterator wanted = m_Wanted.find(keyOf(QString::fromUtf8(file->path().c_str())));
		if (wanted == m_Wanted.end())
			continue;
		NL3D::ITexture *shown = nullptr;
		std::map<QString, SCached>::const_iterator cached = m_Cache.find(wanted->second.VariantKey);
		if (!wanted->second.Error.isEmpty() || m_Failed.count(wanted->second.VariantKey))
			shown = new CPlaceholderTexture();
		else if (cached != m_Cache.end())
			shown = new CPanoplyTexture(cached->second.Picture, std::string("nl_material_editor:panoply:") + wanted->second.VariantKey.toUtf8().constData());
		else
			continue;
		// the wrap and filter modes of the material's texture
		(NL3D::ITexture &)*shown = (NL3D::ITexture &)*file;
		material.setTexture((uint8)stage, shown);
	}
}

bool CPanoplyView::waitIdle(int msecs)
{
	QElapsedTimer timer;
	timer.start();
	while (!m_Queued.empty() || m_ReadyTimer.isActive())
	{
		if (timer.elapsed() > msecs)
			return false;
		QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
		QThread::msleep(2);
	}
	return true;
}
