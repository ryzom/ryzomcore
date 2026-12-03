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
#include <QPen>

#include <algorithm>

namespace {

/// The time one turn of the event loop spends drawing samples (at least one sample): the rest waits for the next
/// turn, so input and painting go on while a large file fills its panel.
const qint64 s_TurnBudget = 12;

/// The well of a sample that is not drawn: darker than the background of a drawn sample (64, 64, 64).
const QColor s_Well(36, 36, 36);

/// The well and the outline of the ball, in dashes, where the sample will be.
void drawEmptyBall(QPainter &painter, int size)
{
	painter.fillRect(QRect(0, 0, size, size), s_Well);
	painter.setRenderHint(QPainter::Antialiasing);
	QPen pen(QColor(150, 150, 150, 110), qMax(1.0, size / 48.0));
	pen.setDashPattern(QVector<qreal>() << 3 << 3);
	painter.setPen(pen);
	painter.setBrush(Qt::NoBrush);
	const qreal radius = size * 0.42;
	painter.drawEllipse(QPointF(size * 0.5, size * 0.5), radius, radius);
}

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
	if (m_Renderer)
		m_Unavailable.clear();
	retryFailed();
	schedule();
}

void CSampleCache::setUnavailable(const QString &reason)
{
	m_Unavailable = reason;
	if (m_Renderer || reason.isEmpty())
		return;
	// the samples that waited for a driver fail with the reason
	const QList<SKey> waiting = m_Pending.keys();
	for (const SKey &key : waiting)
	{
		SEntry &entry = m_Entries[key];
		entry.Revision = m_Pending.value(key).Revision;
		entry.Failed = true;
		entry.Error = reason;
	}
	m_Pending.clear();
	for (const SKey &key : waiting)
		emit sampleReady(key.first);
}

QImage CSampleCache::pendingPicture(int size)
{
	QImage image(size, size, QImage::Format_RGB32);
	QPainter painter(&image);
	drawEmptyBall(painter, size);
	// three small dots in the middle: drawing
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(170, 170, 170, 150));
	const qreal dot = qMax(1.0, size / 32.0);
	const qreal step = dot * 3.5;
	for (int i = -1; i <= 1; ++i)
		painter.drawEllipse(QPointF(size * 0.5 + i * step, size * 0.5), dot, dot);
	return image;
}

QImage CSampleCache::failedPicture(int size)
{
	QImage image(size, size, QImage::Format_RGB32);
	QPainter painter(&image);
	drawEmptyBall(painter, size);
	// an exclamation mark in the middle: the reason is in the tooltip
	QFont font = painter.font();
	font.setBold(true);
	font.setPixelSize(qMax(6, size / 3));
	painter.setFont(font);
	painter.setPen(QColor(235, 170, 60));
	painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter, QString("!"));
	return image;
}

void CSampleCache::request(TMaterialId id, quint64 revision, int size, bool shown)
{
	const SKey key(id, size);
	if (state(id, revision, size) != StatePending)
		return;
	if (!m_Renderer && !m_Unavailable.isEmpty())
		return;
	QHash<SKey, SRequest>::iterator it = m_Pending.find(key);
	if (it == m_Pending.end())
	{
		it = m_Pending.insert(key, SRequest());
		it->Order = m_NextOrder++;
	}
	else if (shown && !it->Shown)
	{
		// shown now: after the others shown before it, before every sample not shown
		it->Order = m_NextOrder++;
	}
	it->Revision = revision;
	it->Shown = it->Shown || shown;
	const qint64 edited = m_EditedAt.value(id, -1);
	it->NotBefore = edited >= 0 ? edited + m_EditDelay : 0;
	schedule();
}

QImage CSampleCache::sample(TMaterialId id, quint64 revision, int size)
{
	if (size <= 0)
		return QImage();
	request(id, revision, size, true);
	// the last picture of the material while the new one waits
	const QHash<SKey, SEntry>::const_iterator it = m_Entries.constFind(SKey(id, size));
	if (it != m_Entries.constEnd() && it->Drawn)
		return it->Image;
	return state(id, revision, size) == StateFailed ? failedPicture(size) : pendingPicture(size);
}

void CSampleCache::prefetch(TMaterialId id, quint64 revision, int size)
{
	if (size > 0)
		request(id, revision, size, false);
}

CSampleCache::TState CSampleCache::state(TMaterialId id, quint64 revision, int size) const
{
	const QHash<SKey, SEntry>::const_iterator it = m_Entries.constFind(SKey(id, size));
	if (it != m_Entries.constEnd() && it->Revision == revision)
	{
		if (it->Failed)
			return StateFailed;
		if (it->Drawn)
			return StateDrawn;
	}
	if (!m_Renderer && !m_Unavailable.isEmpty())
		return StateFailed;
	return StatePending;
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
			it->Error.clear();
			// the next request draws it; the views ask again on the signal
			emit sampleReady(it.key().first);
		}
	}
}

int CSampleCache::imageCount() const
{
	int count = 0;
	for (const SEntry &entry : m_Entries)
		count += entry.Drawn ? 1 : 0;
	return count;
}

qint64 CSampleCache::imageBytes() const
{
	qint64 bytes = 0;
	for (const SEntry &entry : m_Entries)
		bytes += entry.Drawn ? (qint64)entry.Image.sizeInBytes() : 0;
	return bytes;
}

QString CSampleCache::error(TMaterialId id) const
{
	for (QHash<SKey, SEntry>::const_iterator it = m_Entries.constBegin(); it != m_Entries.constEnd(); ++it)
	{
		if (it.key().first == id && it->Failed)
			return it->Error;
	}
	if (!m_Renderer && !m_Unavailable.isEmpty())
		return m_Unavailable;
	return QString();
}

void CSampleCache::schedule()
{
	if (m_Pending.isEmpty() || !m_Renderer)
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
		// the old picture, if any, stays; no new attempt until the revision changes
		entry.Failed = true;
		entry.Error = error.isEmpty() ? QString("The sample could not be drawn, and the driver gave no reason.") : error;
	}
	entry.Revision = revision;
	++m_DrawCount;
	return entry.Drawn;
}

void CSampleCache::process(bool all)
{
	if (!m_Renderer)
		return;
	QElapsedTimer turn;
	turn.start();
	const qint64 now = m_Clock.elapsed();
	// the samples shown first, each priority in the order asked
	QVector<QPair<QPair<int, quint64>, SKey>> ready;
	for (QHash<SKey, SRequest>::const_iterator it = m_Pending.constBegin(); it != m_Pending.constEnd(); ++it)
	{
		if (all || it->NotBefore <= now)
			ready.append(qMakePair(qMakePair(it->Shown ? 0 : 1, it->Order), it.key()));
	}
	std::sort(ready.begin(), ready.end(), [](const QPair<QPair<int, quint64>, SKey> &a, const QPair<QPair<int, quint64>, SKey> &b) { return a.first < b.first; });
	int drawn = 0;
	for (const QPair<QPair<int, quint64>, SKey> &item : ready)
	{
		if (!all && drawn > 0 && turn.elapsed() >= s_TurnBudget)
			break;
		const SKey key = item.second;
		const quint64 revision = m_Pending.value(key).Revision;
		m_Pending.remove(key);
		drawOne(key, revision);
		++drawn;
		emit sampleReady(key.first);
	}
	if (!all)
		m_LongestTurn = std::max(m_LongestTurn, turn.elapsed());
	schedule();
}

void CSampleCache::flush()
{
	if (!m_Renderer)
		return;
	while (!m_Pending.isEmpty())
		process(true);
}
