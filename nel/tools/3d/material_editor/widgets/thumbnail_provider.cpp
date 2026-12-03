/**
 * \file thumbnail_provider.cpp
 * \brief Makes thumbnails on worker threads and delivers them to the GUI thread, cancelling what is no longer shown.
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

#include "widgets/thumbnail_provider.h"

#include <algorithm>
#include <exception>

#include <QMetaObject>
#include <QRunnable>
#include <QThread>

namespace NLMTLUI {

/// One thumbnail to make. It holds the provider, the generation it was asked for and the file; the provider waits for
/// its tasks before it goes away.
class CThumbnailTask : public QRunnable
{
public:
	CThumbnailTask(CThumbnailProvider *provider, quint64 generation, const QString &file)
	    : m_Provider(provider)
	    , m_Generation(generation)
	    , m_File(file)
	{
		setAutoDelete(true);
	}

	void run() override
	{
		// the folder may have changed while the task waited in the queue
		if (m_Provider->generation() != m_Generation)
			return;

		SThumbnail result;
		try
		{
			result = m_Provider->m_Loader(m_File);
		}
		catch (const std::exception &e)
		{
			result.Broken = true;
			result.Error = QObject::tr("The thumbnail could not be made: %1").arg(QString::fromLocal8Bit(e.what()));
			result.Image = CThumbnailCache::brokenImage(CThumbnailCache::DefaultSize);
		}
		catch (...)
		{
			result.Broken = true;
			result.Error = QObject::tr("The thumbnail could not be made: unknown error");
			result.Image = CThumbnailCache::brokenImage(CThumbnailCache::DefaultSize);
		}

		if (m_Provider->generation() != m_Generation)
			return;
		m_Provider->deliver(m_Generation, m_File, result);
	}

private:
	CThumbnailProvider *m_Provider;
	quint64 m_Generation;
	QString m_File;
};

namespace {

int chooseThreads(int requested)
{
	if (requested > 0)
		return requested;
	return std::max(1, std::min(4, QThread::idealThreadCount() - 1));
}

} // namespace

CThumbnailProvider::CThumbnailProvider(CThumbnailCache *cache, int threads, QObject *parent)
    : QObject(parent)
    , m_Loader([cache](const QString &file) { return cache->thumbnail(file); })
    , m_Generation(0)
    , m_Priority(0)
{
	m_Pool.setMaxThreadCount(chooseThreads(threads));
}

CThumbnailProvider::CThumbnailProvider(const TLoader &loader, int threads, QObject *parent)
    : QObject(parent)
    , m_Loader(loader)
    , m_Generation(0)
    , m_Priority(0)
{
	m_Pool.setMaxThreadCount(chooseThreads(threads));
}

CThumbnailProvider::~CThumbnailProvider()
{
	// no task starts after this, and the running ones are waited for: they hold this object
	m_Generation.fetch_add(1);
	m_Pool.clear();
	m_Pool.waitForDone();
}

quint64 CThumbnailProvider::newGeneration()
{
	const quint64 generation = m_Generation.fetch_add(1) + 1;
	m_Priority.store(0);
	m_Pool.clear();
	return generation;
}

void CThumbnailProvider::request(quint64 generation, const QString &file)
{
	if (generation != m_Generation.load())
		return;
	// a later request has the higher priority: the pool serves the newest first
	m_Pool.start(new CThumbnailTask(this, generation, file), m_Priority.fetch_add(1));
}

bool CThumbnailProvider::waitForIdle(int timeoutMs)
{
	return m_Pool.waitForDone(timeoutMs);
}

void CThumbnailProvider::deliver(quint64 generation, const QString &file, const SThumbnail &thumbnail)
{
	// back to the thread of the provider; the generation is checked again there, the folder may have changed since
	QMetaObject::invokeMethod(
	    this,
	    [this, generation, file, thumbnail]() {
		    if (generation == m_Generation.load())
			    emit thumbnailReady(generation, file, thumbnail);
	    },
	    Qt::QueuedConnection);
}

} // namespace NLMTLUI
