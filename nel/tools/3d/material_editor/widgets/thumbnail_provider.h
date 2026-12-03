/**
 * \file thumbnail_provider.h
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

#ifndef MTLED_THUMBNAIL_PROVIDER_H
#define MTLED_THUMBNAIL_PROVIDER_H

#include <atomic>
#include <functional>

#include <QObject>
#include <QThreadPool>

#include "widgets/thumbnail_cache.h"

namespace NLMTLUI {

/// A pool of worker threads that make thumbnails. Work is identified by a generation: the owner starts a new
/// generation when the folder shown changes, and what was requested for the earlier one is dropped: tasks that are
/// still queued are removed, a task that is already running finishes but its result is not delivered. The results
/// carry the file path and the generation, never a pointer into a view, so nothing a worker holds can dangle.
///
/// The most recent request is served first: the items a view asks for after a scroll are the ones on the screen.
class CThumbnailProvider : public QObject
{
	Q_OBJECT

public:
	typedef std::function<SThumbnail(const QString &)> TLoader;

	/// \param cache makes the thumbnails; it must outlive the provider
	/// \param threads the number of worker threads; 0 chooses from the number of processors (at most four)
	explicit CThumbnailProvider(CThumbnailCache *cache, int threads = 0, QObject *parent = nullptr);
	/// A provider that makes its thumbnails with the given function (tests); it runs on the worker threads
	CThumbnailProvider(const TLoader &loader, int threads, QObject *parent = nullptr);
	~CThumbnailProvider() override;

	/// Cancels everything requested so far and starts a new generation
	/// \return the new generation
	quint64 newGeneration();
	quint64 generation() const { return m_Generation.load(); }

	/// Asks for the thumbnail of a file for a generation; a request for an older generation is ignored
	void request(quint64 generation, const QString &file);

	/// Waits until the running tasks are done (the queue is empty after newGeneration())
	bool waitForIdle(int timeoutMs = -1);

	int threadCount() const { return m_Pool.maxThreadCount(); }

signals:
	/// A thumbnail is ready. Emitted on the thread of the provider, only for the generation that is current.
	void thumbnailReady(quint64 generation, const QString &file, const NLMTLUI::SThumbnail &thumbnail);

private:
	friend class CThumbnailTask;

	void deliver(quint64 generation, const QString &file, const SThumbnail &thumbnail);

	TLoader m_Loader;
	QThreadPool m_Pool;
	std::atomic<quint64> m_Generation;
	std::atomic<int> m_Priority;
};

} // namespace NLMTLUI

#endif // MTLED_THUMBNAIL_PROVIDER_H
