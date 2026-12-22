/**
 * \file lighting_controller.h
 * \brief The lighting of the view as the window holds it: one state for the Lighting panel, the
 * View > Lighting menu and the control endpoint, applied to the view and kept in the settings.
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

#ifndef NL_MATERIAL_EDITOR_LIGHTING_CONTROLLER_H
#define NL_MATERIAL_EDITOR_LIGHTING_CONTROLLER_H

#include "viewport/lighting.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include <string>
#include <vector>

class CEditorSettings;
class CLightmapPreview;
class CViewportCore;
class CZoneLightPreview;
class IEditorDocument;
struct SNote;

/**
 * Every change goes through here: the lights are given to the view at once (the next frame shows
 * them; nothing is rebuilt), the built-in lights, the ambient and the per-model limit are written
 * to the settings, and lightingChanged() lets the panel and the menu follow. The lights of the
 * shown model (the File set) are those of the load its document shows (createFileLights), read when
 * it is first shown, again when an edit of the NeL properties of a light changes them, and when it is
 * loaded again (a revert, a reload), and are all on the first time a model is shown in a run; switched
 * off ones stay off while the editor runs, never longer.
 */
class CLightingController : public QObject
{
	Q_OBJECT

public:
	CLightingController(CEditorSettings *settings, CViewportCore *core, QObject *parent = nullptr);

	const SLighting &lighting() const { return m_Lighting; }
	/// The role of each light now (lightRoles), in the order of lighting().Lights.
	std::vector<TLightRole> roles() const { return lightRoles(m_Lighting); }
	/// What the engine made of the lights in the last frame (CViewportCore::lightingReport).
	const SLightingReport &report() const;
	/// The preset the lighting matches; -1 when none.
	int preset() const { return matchingLightingPreset(m_Lighting); }

	/// The whole lighting (the File set must be the shown model's: its lights are not added or taken
	/// away here, only changed).
	void setLighting(const SLighting &lighting);
	/// False for an unknown id, or a light of the file that could not be decoded.
	bool setLightEnabled(const std::string &id, bool enabled);
	void setSetEnabled(TLightSet set, bool enabled);
	/// Replaces the light of the same id (its set, kind and id stay); false for an unknown id.
	bool updateLight(const SLight &light);
	void setAmbient(const NLMISC::CRGBA &ambient);
	void setLightsPerModel(uint count);
	/// The Lightmaps switch (SLighting::Lightmaps; the settings keep it).
	void setLightmaps(bool enabled);
	/// The settings of its calculation (SLighting::LightmapSettings; the settings keep them).
	void setLightmapSettings(TLightmapSettings settings);
	void applyPreset(TLightingPreset preset);
	/// Reset Lighting.
	void reset();

	/// The model shown, whose lights become the File set; null for none. They are read again when an edit of the NeL
	/// properties of a light changes them (IEditorDocument::fileLightsChanged).
	void setDocument(IEditorDocument *document);
	/// About the File set when it has no lights: no scene is open, the file has none, or
	/// why they cannot be read; empty when it has lights.
	const QString &fileMessage() const { return m_FileMessage; }
	/// The same in a few words, for a line of the panel and the entry of the menu.
	const QString &fileLabel() const { return m_FileLabel.isEmpty() ? m_FileMessage : m_FileLabel; }
	/// The file has none because its lights cannot be read: something is wrong, where a file without lights is as it is.
	bool fileLightsFailed() const { return m_FileFailed; }
	/// What the decode of the shown model's lights does not see (IFileLights::limits).
	const QString &fileLimits() const { return m_FileLimits; }

	/// The lightmap preview of the view (the session controller's), which the Lightmaps switch drives;
	/// null while there is none.
	void setLightmapPreview(CLightmapPreview *preview);
	CLightmapPreview *lightmapPreview() const { return m_Preview; }
	/// The lighting of the landscape zones (the session controller's), which the same switch drives; null while there is none.
	void setZoneLightPreview(CZoneLightPreview *preview);
	CZoneLightPreview *zoneLightPreview() const { return m_ZonePreview; }
	/// Whether the Lightmaps switch has something to light in the shown model: a lightmap receiver
	/// (CLightmapPreview::available) or landscape zones with their tile bank (CZoneLightPreview::available). False with
	/// what is missing of each; true while there is no lightmap preview.
	bool lightmapsAvailable(QString *reason = nullptr) const;
	/// The calculations of the switch in full, a paragraph each, the shapes' lightmaps then the landscape's lumels: the tooltip
	/// of the status bar's line. The shapes' goes while the switch is off, and for a scene whose landscape alone is lit.
	QStringList lightmapStatusLines() const;
	/// The same in a few words, on one line for the status bar ("Lightmaps: 4 of 4 receivers lit in 0.8 s").
	QString lightmapStatusLabel() const;
	/// A calculation of the lightmaps or of the landscape runs, or waits to start; and one has ended (not: there is none to make).
	bool lightmapsRunning() const;
	bool lightmapsCalculated() const;
	/// What the switch does now in a word or two, for the title bar of the panel's rollout: "off", the progress while a calculation
	/// runs ("reading", "2 of 4"), what came of it ("4 of 4 lit"), "none" for a scene without lightmaps.
	QString lightmapRemark() const;
	/// What the Lighting panel says of the switch, a line each with the text behind it: the state of each calculation, that
	/// the project's settings are not known, what is wrong with the scene, the receivers and the zones that failed with their
	/// reasons, the shadow textures that are not found. None while the switch is off.
	QVector<SNote> lightmapNotes() const;

signals:
	void lightingChanged();
	/// The lightmap preview's state, progress or layers changed (CLightmapPreview::changed), or the landscape
	/// lighting's (CZoneLightPreview::changed).
	void lightmapsChanged();
	/// A calculation of the shown model ended: "done" or "failed" (CLightmapPreview::finished).
	void lightmapsFinished(const QString &state);
	/// The File set was replaced (another model, or the same one read again).
	void fileLightsChanged();

private:
	void commit(const SLighting &next);
	/// Remembers the switches of the shown model's lights for this run.
	void rememberFileSwitches();

	CEditorSettings *m_Settings;
	CViewportCore *m_Core;
	/// Set and cleared by the session controller that owns them.
	CLightmapPreview *m_Preview = nullptr;
	CZoneLightPreview *m_ZonePreview = nullptr;
	SLighting m_Lighting;
	QString m_FileMessage;
	/// Its few words where it is a sentence with a reason; empty where it is short.
	QString m_FileLabel;
	bool m_FileFailed = false;
	QString m_FileLimits;
	QString m_DocumentPath;
	/// Per model of this run: the lights switched off, by "node <id>" (the light of a node), else by "<index>|<name>".
	QHash<QString, QSet<QString>> m_FileOff;
	/// The lights read per open model, kept while its document shows the same load (showing another open
	/// model and coming back reads nothing again; a revert or a reload reads the new load's lights).
	struct SFileRead
	{
		/// IEditorDocument::contentRevision of the load they were read from.
		quint64 Content = 0;
		std::vector<SLight> Lights;
		QString Limits;
	};
	QHash<IEditorDocument *, SFileRead> m_FileReads;
	/// The models whose end takes their read out of m_FileReads: one connection each, whatever the reads
	QSet<IEditorDocument *> m_Watched;
	/// The model shown, and the connection that reads its lights again when they change
	QPointer<IEditorDocument> m_Document;
	QMetaObject::Connection m_FileLightsChanged;
};

#endif // NL_MATERIAL_EDITOR_LIGHTING_CONTROLLER_H
