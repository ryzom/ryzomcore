/**
 * \file zone_light_preview.h
 * \brief The lightmap preview of the landscape zones: their lumels calculated by the zone lighter's library code.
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

#ifndef NL_MATERIAL_EDITOR_VIEWPORT_ZONE_LIGHT_PREVIEW_H
#define NL_MATERIAL_EDITOR_VIEWPORT_ZONE_LIGHT_PREVIEW_H

#include <nel/misc/vector.h>
#include <nel/3d/zone.h>

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <vector>

class CLightingController;
class CSceneBinding;
class CViewportCore;
class IEditorDocument;

/**
 * With the Lightmaps switch on, the zones of the shown model are lit as the zone_light process lights them, with
 * NL3D::CZoneLighter in a child process of the editor (runZoneLightChild; the landscape of NeL keeps process-wide
 * state, CLandscapeGlobals, so a second landscape cannot be lit in a thread beside the view's), zone after zone,
 * each shown when it is done, the request and the results in the cache of the per-user folder: the sun of the view
 * (the scene's directional light) in place of the continent's, shadows and the sky as a final build has them (the
 * library's settings otherwise), the zones of the file as the landscape and as shadow casters, and the meshes the
 * file's instance groups place that cast shadows (IEditorDocument::zoneCasters). The view shows the lumels through
 * the sun's colours (CViewportCore::setLandscapeStaticLighting); off, it shows the zones as the export writes them,
 * lit dynamically. What the tools have and one file lacks (the neighbour zones, the placement on a continent, its
 * heightmaps, the plants of the world editor, the village groups) is said in the status. The shape lightmaps of the
 * meshes are CLightmapPreview's: the tools calculate them without the landscape.
 */
class CZoneLightPreview : public QObject
{
	Q_OBJECT

public:
	struct SStatus
	{
		/// "off", "none" (no zone), "waiting", "calculating", "done", "failed".
		QString State = "off";
		uint Done = 0;
		uint Total = 0;
		uint Casters = 0;
		/// The zones that failed, each with its reason.
		QStringList Failures;
		double Seconds = 0.0;
		/// The state in one line for the Lighting panel.
		QString Text;
	};

	CZoneLightPreview(CLightingController *lighting, CSceneBinding *scene, CViewportCore *core, QObject *parent = nullptr);
	/// Stops the calculation.
	~CZoneLightPreview() override;
	/// The program the child process runs (the editor itself by default: --zone-light).
	void setExecutable(const QString &executable) { m_Executable = executable; }

	/// The model the view shows (CSceneBinding::documentShown).
	void setDocument(IEditorDocument *document);
	/// The time the changes settle in before a calculation starts, in milliseconds (250 by default).
	void setSettleDelay(int msecs) { m_Settle.setInterval(msecs); }
	const SStatus &status() const { return m_Status; }
	/// Stops the child process; shutdown also removes its files.
	void cancel();
	void shutdown();

signals:
	void changed();
	/// A calculation of the shown model ended: "done" or "failed".
	void finished(const QString &state);

private:
	void onLightingChanged();
	void start();
	/// The zones as the export writes them, lit dynamically.
	void restore();
	/// The results the child wrote since the last look, and its end.
	void poll();
	void takeEnd();
	void removeFolder();
	void setText();

	CLightingController *m_Lighting;
	CSceneBinding *m_Scene;
	CViewportCore *m_Core;
	QPointer<IEditorDocument> m_Document;
	QTimer m_Settle;
	SStatus m_Status;
	quint64 m_Generation = 0;
	/// What the running calculation was made with, so that only a change of it starts another.
	bool m_On = false;
	NLMISC::CVector m_SunDirection;
	/// The light the sun of the calculation is, in words.
	QString m_SunName;
	QString m_Executable;
	QProcess *m_Process = nullptr;
	/// The folder of the request and the results; the next zone looked for.
	QString m_Folder;
	uint m_Next = 0;
	QTimer m_Poll;
	qint64 m_Started = 0;
};

/// The child process of the zone lighting (--zone-light <request>): lights the zones of the request one after
/// the other with NL3D::CZoneLighter and writes each into the request's folder (zone<n>.zone, or zone<n>.error with the
/// reason), then "done". Returns the exit code.
int runZoneLightChild(const QString &request);

#endif // NL_MATERIAL_EDITOR_VIEWPORT_ZONE_LIGHT_PREVIEW_H
