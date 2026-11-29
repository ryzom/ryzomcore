/**
 * \file sample_cache.h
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

#ifndef NL_MATERIAL_EDITOR_SAMPLE_CACHE_H
#define NL_MATERIAL_EDITOR_SAMPLE_CACHE_H

#include "ui/edit_interfaces.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPair>
#include <QTimer>

#include <functional>

/**
 * The samples of the Materials grid and the Multi/Sub-Object slots. A sample is asked for with the
 * material's revision and a size; the answer is at once: the image of that revision when it is
 * drawn, else the last image of the material (or the neutral placeholder) while the drawing is
 * scheduled. Requests are coalesced (one drawing per material and size, whatever the number of
 * requests) and drawn a few per turn of the event loop; a material that was just edited is drawn
 * after a short delay, so a spinner drag draws its sample once it rests. Without a renderer (no
 * graphics driver) every sample is the placeholder.
 */
class CSampleCache : public QObject
{
	Q_OBJECT

public:
	/// Draws one sample; false with the reason.
	typedef std::function<bool(TMaterialId id, int size, QImage &image, QString &error)> TRenderer;

	explicit CSampleCache(QObject *parent = nullptr);

	/// Null draws nothing: the placeholders stay.
	void setRenderer(const TRenderer &renderer);
	bool hasRenderer() const { return (bool)m_Renderer; }
	/// The rest after an edit before the sample of the material is drawn again, in milliseconds.
	void setEditDelay(int milliseconds) { m_EditDelay = milliseconds; }
	int editDelay() const { return m_EditDelay; }

	/// The sample of a material (see the class). size is in device pixels.
	QImage sample(TMaterialId id, quint64 revision, int size);
	/// The image of this revision and size is drawn.
	bool isCurrent(TMaterialId id, quint64 revision, int size) const;
	/// The material was edited: its next drawing waits for the edit delay.
	void noteEdited(TMaterialId id);
	/// Forgets every sample (another document).
	void clear();
	/// Draws again the samples that could not be drawn (the driver came).
	void retryFailed();
	/// Draws every scheduled sample now, ignoring the delays (tests).
	void flush();
	bool hasPending() const { return !m_Pending.isEmpty(); }
	/// How many samples were drawn (tests).
	int drawCount() const { return m_DrawCount; }
	/// Why the last drawing of a material failed; empty when it did not.
	QString error(TMaterialId id) const;

	/// The neutral picture shown until a sample is drawn: a grey ball on the sample background.
	static QImage placeholder(int size);

signals:
	/// A sample of the material was drawn.
	void sampleReady(TMaterialId id);

private:
	/// A material and a size.
	typedef QPair<TMaterialId, int> SKey;

	struct SEntry
	{
		quint64 Revision = 0;
		QImage Image;
		bool Drawn = false;
		bool Failed = false;
		QString Error;
	};

	struct SRequest
	{
		quint64 Revision = 0;
		qint64 NotBefore = 0;
	};

	void schedule();
	void process(bool all);
	bool drawOne(const SKey &key, quint64 revision);

	TRenderer m_Renderer;
	QHash<SKey, SEntry> m_Entries;
	QHash<SKey, SRequest> m_Pending;
	QHash<TMaterialId, qint64> m_EditedAt;
	QTimer m_Timer;
	QElapsedTimer m_Clock;
	int m_EditDelay = 250;
	int m_DrawCount = 0;
};

#endif // NL_MATERIAL_EDITOR_SAMPLE_CACHE_H
