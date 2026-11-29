/**
 * \file sample_cache.cpp
 * \brief The sample images of the materials, drawn lazily off the interaction path and kept by
 * material and revision.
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

#include "ui/sample_cache.h"

#include <QPainter>
#include <QRadialGradient>

namespace {

/// Samples drawn in one turn of the event loop: the rest waits for the next turn.
const int s_DrawsPerTurn = 2;

} // namespace

CSampleCache::CSampleCache(QObject *parent)
    : QObject(parent)
{
	m_Clock.start();
	m_Timer.setSingleShot(true);
	connect(&m_Timer, &QTimer::timeout, this, [this]() { process(false); });
}

void CSampleCache::setRenderer(const TRenderer &renderer)
{
	m_Renderer = renderer;
	retryFailed();
}

QImage CSampleCache::placeholder(int size)
{
	// the plain background of the samples (CSampleRenderer::Background) and a neutral ball
	QImage image(size, size, QImage::Format_RGB32);
	image.fill(QColor(64, 64, 64));
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	const qreal radius = size * 0.42;
	const QPointF centre(size * 0.5, size * 0.5);
	QRadialGradient shading(centre - QPointF(radius * 0.35, radius * 0.35), radius * 1.4);
	shading.setColorAt(0.0, QColor(150, 150, 150));
	shading.setColorAt(0.6, QColor(105, 105, 105));
	shading.setColorAt(1.0, QColor(72, 72, 72));
	painter.setBrush(shading);
	painter.drawEllipse(centre, radius, radius);
	return image;
}

QImage CSampleCache::sample(TMaterialId id, quint64 revision, int size)
{
	if (size <= 0)
		return QImage();
	const SKey key(id, size);
	const QHash<SKey, SEntry>::const_iterator it = m_Entries.constFind(key);
	const bool current = it != m_Entries.constEnd() && it->Revision == revision && (it->Drawn || it->Failed);
	if (!current && m_Renderer)
	{
		SRequest &request = m_Pending[key];
		request.Revision = revision;
		const qint64 edited = m_EditedAt.value(id, -1);
		request.NotBefore = edited >= 0 ? edited + m_EditDelay : 0;
		schedule();
	}
	// the last picture of the material while the new one waits
	if (it != m_Entries.constEnd() && it->Drawn)
		return it->Image;
	return placeholder(size);
}

bool CSampleCache::isCurrent(TMaterialId id, quint64 revision, int size) const
{
	const QHash<SKey, SEntry>::const_iterator it = m_Entries.constFind(SKey(id, size));
	return it != m_Entries.constEnd() && it->Revision == revision && it->Drawn;
}

void CSampleCache::noteEdited(TMaterialId id)
{
	m_EditedAt[id] = m_Clock.elapsed();
	// a request already waiting waits for the rest too
	for (QHash<SKey, SRequest>::iterator it = m_Pending.begin(); it != m_Pending.end(); ++it)
	{
		if (it.key().first == id)
			it->NotBefore = m_Clock.elapsed() + m_EditDelay;
	}
}

void CSampleCache::clear()
{
	m_Entries.clear();
	m_Pending.clear();
	m_EditedAt.clear();
	m_Timer.stop();
}

void CSampleCache::retryFailed()
{
	for (QHash<SKey, SEntry>::iterator it = m_Entries.begin(); it != m_Entries.end(); ++it)
	{
		if (it->Failed)
		{
			it->Failed = false;
			// the next request draws it; the views ask again on the signal
			emit sampleReady(it.key().first);
		}
	}
}

QString CSampleCache::error(TMaterialId id) const
{
	for (QHash<SKey, SEntry>::const_iterator it = m_Entries.constBegin(); it != m_Entries.constEnd(); ++it)
	{
		if (it.key().first == id && it->Failed)
			return it->Error;
	}
	return QString();
}

void CSampleCache::schedule()
{
	if (m_Pending.isEmpty())
		return;
	qint64 next = -1;
	const qint64 now = m_Clock.elapsed();
	for (const SRequest &request : m_Pending)
	{
		const qint64 due = std::max<qint64>(0, request.NotBefore - now);
		if (next < 0 || due < next)
			next = due;
	}
	if (!m_Timer.isActive() || m_Timer.remainingTime() > next)
		m_Timer.start((int)next);
}

bool CSampleCache::drawOne(const SKey &key, quint64 revision)
{
	SEntry &entry = m_Entries[key];
	QImage image;
	QString error;
	if (m_Renderer && m_Renderer(key.first, key.second, image, error) && !image.isNull())
	{
		entry.Image = image;
		entry.Drawn = true;
		entry.Failed = false;
		entry.Error.clear();
	}
	else
	{
		// the old picture, or the placeholder, stays; no new attempt until the revision changes
		entry.Failed = true;
		entry.Error = error;
	}
	entry.Revision = revision;
	++m_DrawCount;
	return entry.Drawn;
}

void CSampleCache::process(bool all)
{
	const qint64 now = m_Clock.elapsed();
	int drawn = 0;
	QList<SKey> ready;
	for (QHash<SKey, SRequest>::const_iterator it = m_Pending.constBegin(); it != m_Pending.constEnd(); ++it)
	{
		if (all || it->NotBefore <= now)
			ready.append(it.key());
	}
	for (const SKey &key : ready)
	{
		if (!all && drawn >= s_DrawsPerTurn)
			break;
		const quint64 revision = m_Pending.value(key).Revision;
		m_Pending.remove(key);
		drawOne(key, revision);
		++drawn;
		emit sampleReady(key.first);
	}
	schedule();
}

void CSampleCache::flush()
{
	while (!m_Pending.isEmpty())
		process(true);
}
