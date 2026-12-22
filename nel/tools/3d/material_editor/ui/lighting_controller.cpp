/**
 * \file lighting_controller.cpp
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

// before the NeL headers, which bring the X11 ones on Linux
#include <QFileInfo>

#include "ui/lighting_controller.h"
#include "editor_settings.h"
#include "ui/edit_interfaces.h"
#include "viewport/file_lights.h"
#include "viewport/lightmap_preview.h"
#include "viewport/viewport_core.h"
#include "viewport/zone_light_preview.h"

#include <nel/misc/debug.h>

namespace {

/// What the switch of a light of the file is kept by for its model, through the reads of its lights (a rename of a light and an
/// edit of the properties of a light read them again, the reload of the file too): the node of the light, which keeps its id
/// through a rename, its undo and its redo; for a light the decode names no node of, its place among the lights and its name
QString switchKey(const SLight &light)
{
	if (light.SceneNode != 0)
		return QString("node %1").arg(light.SceneNode);
	return QString("%1|%2").arg(QString::fromStdString(light.Id), QString::fromStdString(light.Name));
}

/// The built-in part, as the settings keep it.
bool sameBuiltin(const SLighting &a, const SLighting &b)
{
	if (a.LightsPerModel != b.LightsPerModel || a.Ambient.R != b.Ambient.R || a.Ambient.G != b.Ambient.G || a.Ambient.B != b.Ambient.B
	    || a.Lightmaps != b.Lightmaps || a.LightmapSettings != b.LightmapSettings)
		return false;
	for (const SLight &light : a.Lights)
	{
		if (!light.builtin())
			continue;
		const SLight *other = b.find(light.Id);
		if (!other || *other != light)
			return false;
	}
	return true;
}

} // namespace

CLightingController::CLightingController(CEditorSettings *settings, CViewportCore *core, QObject *parent)
    : QObject(parent)
    , m_Settings(settings)
    , m_Core(core)
    , m_Lighting(settings->lighting())
{
	m_FileMessage = "No scene is open.";
	m_Core->setLighting(m_Lighting);
}

const SLightingReport &CLightingController::report() const
{
	return m_Core->lightingReport();
}

void CLightingController::commit(const SLighting &next)
{
	if (next == m_Lighting)
		return;
	const bool builtinChanged = !sameBuiltin(next, m_Lighting);
	m_Lighting = next;
	m_Core->setLighting(m_Lighting);
	if (builtinChanged)
		m_Settings->setLighting(m_Lighting);
	rememberFileSwitches();
	emit lightingChanged();
}

void CLightingController::rememberFileSwitches()
{
	if (m_DocumentPath.isEmpty())
		return;
	QSet<QString> off;
	for (const SLight &light : m_Lighting.Lights)
	{
		if (light.Set == LightSetFile && light.Decoded && !light.Enabled)
			off.insert(switchKey(light));
	}
	m_FileOff[m_DocumentPath] = off;
}

void CLightingController::setLighting(const SLighting &lighting)
{
	SLighting next = lighting;
	next.LightsPerModel = std::max(1u, std::min(next.LightsPerModel, SLighting::MostLightsPerModel));
	commit(next);
}

bool CLightingController::setLightEnabled(const std::string &id, bool enabled)
{
	SLighting next = m_Lighting;
	SLight *light = next.find(id);
	if (!light || !light->Decoded)
		return false;
	light->Enabled = enabled;
	commit(next);
	return true;
}

void CLightingController::setSetEnabled(TLightSet set, bool enabled)
{
	SLighting next = m_Lighting;
	next.setSetEnabled(set, enabled);
	commit(next);
}

bool CLightingController::updateLight(const SLight &light)
{
	SLighting next = m_Lighting;
	SLight *current = next.find(light.Id);
	if (!current)
		return false;
	SLight changed = light;
	// what the light is stays: its set, kind and place in the view, the decode of the file
	changed.Set = current->Set;
	changed.Kind = current->Kind;
	changed.Decoded = current->Decoded;
	changed.AtCamera = current->AtCamera;
	changed.InfluencesLightmaps = current->InfluencesLightmaps;
	changed.Static = current->Static;
	if (changed.AtCamera)
	{
		changed.AttenuationBegin = std::max(0.f, std::min(changed.AttenuationBegin, MaxCameraLightRadius));
		changed.AttenuationEnd = std::max(changed.AttenuationBegin, std::min(changed.AttenuationEnd, MaxCameraLightRadius));
	}
	if (!changed.Decoded)
		changed.Enabled = false;
	*current = changed;
	commit(next);
	return true;
}

void CLightingController::setAmbient(const NLMISC::CRGBA &ambient)
{
	SLighting next = m_Lighting;
	next.Ambient = ambient;
	commit(next);
}

void CLightingController::setLightsPerModel(uint count)
{
	SLighting next = m_Lighting;
	next.LightsPerModel = std::max(1u, std::min(count, SLighting::MostLightsPerModel));
	commit(next);
}

void CLightingController::setLightmaps(bool enabled)
{
	SLighting next = m_Lighting;
	next.Lightmaps = enabled;
	commit(next);
}

void CLightingController::setLightmapSettings(TLightmapSettings settings)
{
	SLighting next = m_Lighting;
	next.LightmapSettings = settings;
	commit(next);
}

void CLightingController::applyPreset(TLightingPreset preset)
{
	SLighting next = m_Lighting;
	applyLightingPreset(next, preset);
	commit(next);
}

void CLightingController::reset()
{
	SLighting next = m_Lighting;
	resetLighting(next);
	commit(next);
}

void CLightingController::setLightmapPreview(CLightmapPreview *preview)
{
	if (m_Preview)
		disconnect(m_Preview, nullptr, this, nullptr);
	m_Preview = preview;
	if (preview)
	{
		connect(preview, &CLightmapPreview::changed, this, &CLightingController::lightmapsChanged);
		connect(preview, &CLightmapPreview::finished, this, &CLightingController::lightmapsFinished);
	}
	emit lightmapsChanged();
}

void CLightingController::setZoneLightPreview(CZoneLightPreview *preview)
{
	if (m_ZonePreview)
		disconnect(m_ZonePreview, nullptr, this, nullptr);
	m_ZonePreview = preview;
	if (preview)
		connect(preview, &CZoneLightPreview::changed, this, &CLightingController::lightmapsChanged);
	emit lightmapsChanged();
}

bool CLightingController::lightmapsAvailable(QString *reason) const
{
	QString shapes;
	if (!m_Preview || m_Preview->available(&shapes))
	{
		if (reason)
			reason->clear();
		return true;
	}
	QString landscape;
	if (m_ZonePreview && m_ZonePreview->available(&landscape))
	{
		if (reason)
			reason->clear();
		return true;
	}
	// what each of the two calculations misses
	if (reason)
		*reason = m_ZonePreview ? QString("Lightmaps has nothing to light in this scene. Shapes: %1 Landscape: %2").arg(shapes, landscape) : shapes;
	return false;
}

QStringList CLightingController::lightmapStatusLines() const
{
	QStringList lines;
	const bool shapes = m_Preview && m_Preview->available();
	const bool landscape = m_ZonePreview && m_ZonePreview->available();
	// a scene whose landscape alone is lit: "none for this scene" of the shapes says nothing then
	if (m_Preview && m_Preview->enabled() && !m_Preview->status().Text.isEmpty() && (shapes || !landscape))
		lines << m_Preview->status().Text;
	if (m_ZonePreview && !m_ZonePreview->status().Text.isEmpty())
		lines << m_ZonePreview->status().Text;
	return lines;
}

QString CLightingController::lightmapStatusLabel() const
{
	QStringList labels;
	const bool landscape = m_ZonePreview && m_ZonePreview->available();
	if (m_Preview && m_Preview->enabled() && !m_Preview->status().Label.isEmpty() && (m_Preview->available() || !landscape))
	{
		const QString &label = m_Preview->status().Label;
		labels << "Lightmaps: " + label.left(1).toLower() + label.mid(1);
	}
	if (m_ZonePreview && !m_ZonePreview->status().Label.isEmpty())
		labels << m_ZonePreview->status().Label;
	return labels.join(". ");
}

bool CLightingController::lightmapsRunning() const
{
	const TLightmapState state = m_Preview && m_Preview->enabled() ? m_Preview->status().State : LightmapOff;
	const QString zones = m_ZonePreview ? m_ZonePreview->status().State : QString();
	return (state >= LightmapWaiting && state <= LightmapCalculating) || zones == "waiting" || zones == "calculating";
}

bool CLightingController::lightmapsCalculated() const
{
	const TLightmapState state = m_Preview && m_Preview->enabled() ? m_Preview->status().State : LightmapOff;
	const QString zones = m_ZonePreview ? m_ZonePreview->status().State : QString();
	return !lightmapsRunning() && (state == LightmapDone || state == LightmapFailed || zones == "done" || zones == "failed");
}

QString CLightingController::lightmapRemark() const
{
	if (!m_Preview || !m_Preview->enabled())
		return "off";
	const SLightmapStatus &shapes = m_Preview->status();
	const CZoneLightPreview::SStatus zones = m_ZonePreview ? m_ZonePreview->status() : CZoneLightPreview::SStatus();
	// what runs before what is done, the shapes before the landscape
	switch (shapes.State)
	{
	// (switched on, before the preview takes it up)
	case LightmapOff:
	case LightmapWaiting:
		return "waiting";
	case LightmapCollecting:
		return "reading";
	case LightmapPreparing:
		return "preparing";
	case LightmapCalculating:
		return QString("%1 of %2").arg(qMin(shapes.Done + 1, shapes.Total)).arg(shapes.Total);
	default:
		break;
	}
	if (zones.State == "waiting")
		return "waiting";
	if (zones.State == "calculating")
		return QString("zone %1 of %2").arg(qMin(zones.Done + 1, zones.Total)).arg(zones.Total);
	if (shapes.State == LightmapFailed)
		return "failed";
	if (shapes.State == LightmapDone)
		return QString("%1 of %2 lit").arg(shapes.Lit).arg(shapes.Total);
	if (zones.State == "done" || zones.State == "failed")
		return QString("%1 of %2 lit").arg(zones.Done - (uint)zones.Failures.size()).arg(zones.Total);
	return shapes.State == LightmapNoModel ? QString() : QString("none");
}

QVector<SNote> CLightingController::lightmapNotes() const
{
	QVector<SNote> notes;
	if (!m_Preview || !m_Preview->enabled())
		return notes;
	const bool landscape = m_ZonePreview && m_ZonePreview->available();
	const SLightmapStatus &status = m_Preview->status();
	// (a scene whose landscape alone is lit: "none for this scene" of the shapes says nothing then)
	if (!status.Label.isEmpty() && (m_Preview->available() || !landscape))
	{
		QStringList texts(status.Text);
		const bool calculation = status.State != LightmapUnavailable;
		if (calculation)
			texts << m_Preview->layerRule();
		const QString limits = m_Preview->limits();
		if (!limits.isEmpty())
			texts << limits;
		// the settings of one of several projects that export the folder of the file
		const SLightmapSettingsUse &settings = status.Settings;
		if (settings.FromProject && !settings.OtherProjects.isEmpty())
			texts << QString("The projects %1 export the folder too: the settings of '%2' are used.").arg(settings.OtherProjects.join(", "), settings.Project);
		notes << SNote(status.State == LightmapFailed ? ProblemError : ProblemInformation, calculation ? status.Label : QString("No lightmaps for this scene"), texts.join("\n\n"));
		if (calculation && !settings.Problems.isEmpty())
			notes << SNote(ProblemWarning, "Project settings not known",
			    "The settings of Fast are used. " + settings.Problems.join(" ") + " Choose Fast to calculate with these settings without this note.");
		if (!status.Notes.isEmpty())
			notes << SNote(ProblemWarning, status.Notes.size() == 1 ? QString("A problem of the scene") : QString("%1 problems of the scene").arg(status.Notes.size()),
			    status.Notes.join("\n"));
		// the receivers whose calculation failed, each with its reason
		QStringList failed;
		for (const SLightmapReceiverState &receiver : m_Preview->receivers())
		{
			if (receiver.Status == "failed")
				failed << QString("%1: %2").arg(receiver.Node, receiver.Reason.isEmpty() ? QString("the lightmapper gave no reason") : receiver.Reason);
		}
		if (!failed.isEmpty())
			notes << SNote(ProblemError, failed.size() == 1 ? QString("1 receiver failed") : QString("%1 receivers failed").arg(failed.size()),
			    "Receivers that failed:\n" + failed.join("\n"));
	}
	if (m_ZonePreview && !m_ZonePreview->status().Label.isEmpty())
	{
		const CZoneLightPreview::SStatus &zones = m_ZonePreview->status();
		notes << SNote(zones.State == "none" ? ProblemWarning : ProblemInformation, zones.Label, zones.Text);
		if (!zones.MissingTextures.isEmpty())
			notes << SNote(ProblemWarning, zones.MissingTextures.size() == 1 ? QString("Landscape: 1 shadow texture is not found") : QString("Landscape: %1 shadow textures are not found").arg(zones.MissingTextures.size()),
			    "Not found, so their shadows differ from the export's:\n" + zones.MissingTextures.join("\n"));
		if (!zones.Failures.isEmpty())
			notes << SNote(ProblemError, "Landscape: the lighting failed", zones.Failures.join("\n"));
	}
	return notes;
}

namespace {

/// What the File lights say of a file the lighting read no light of: that it has none, or, for a kind of file whose
/// light nodes do not carry their lights, why the lighting reads none (IEditorScene::showCategoryNotShown, as the Show
/// menu says it), with a few words for that in label
QString noFileLightsMessage(IEditorDocument *document, QString &label)
{
	const QString notShown = document && document->scene() ? document->scene()->showCategoryNotShown(ShowLights) : QString();
	label = notShown.isEmpty() ? QString() : QString("Not shown for this kind of file");
	return notShown.isEmpty() ? QString("This file has no lights.") : notShown;
}

} // namespace

void CLightingController::setDocument(IEditorDocument *document)
{
	if (document != m_Document)
	{
		disconnect(m_FileLightsChanged);
		m_Document = document;
		// an edit of the properties of a light: its lights as they are now
		if (document)
			m_FileLightsChanged = connect(document, &IEditorDocument::fileLightsChanged, this, [this, document]() {
				m_FileReads.remove(document);
				if (m_Document == document)
					setDocument(document);
			});
	}
	std::vector<SLight> lights;
	m_FileLimits.clear();
	m_FileLabel.clear();
	m_FileFailed = false;
	m_DocumentPath.clear();
	if (!document)
	{
		m_FileMessage = "No scene is open.";
	}
	else
	{
		const QString path = document->path();
		QHash<IEditorDocument *, SFileRead>::const_iterator cached = m_FileReads.constFind(document);
		if (cached != m_FileReads.constEnd() && cached->Content == document->contentRevision())
		{
			lights = cached->Lights;
			m_FileLimits = cached->Limits;
			m_FileMessage = lights.empty() ? noFileLightsMessage(document, m_FileLabel) : QString();
		}
		else if (std::unique_ptr<IFileLights> provider = createFileLights(document))
		{
			m_FileLimits = QString::fromUtf8(provider->limits().c_str());
			std::string error;
			if (!provider->readLights(lights, error))
			{
				m_FileMessage = QString("The lights of this file cannot be read: %1.").arg(QString::fromUtf8(error.c_str()));
				m_FileLabel = "The lights cannot be read";
				m_FileFailed = true;
				nlwarning("Material editor: %s", m_FileMessage.toUtf8().constData());
				lights.clear();
			}
			else
			{
				m_FileMessage = lights.empty() ? noFileLightsMessage(document, m_FileLabel) : QString();
				// the lights of this load of the model, until it is loaded again or closed (a read again after an edit of a light
				// keeps the connection the first read made)
				if (!m_Watched.contains(document))
				{
					m_Watched.insert(document);
					connect(document, &QObject::destroyed, this, [this, document]() {
						m_FileReads.remove(document);
						m_Watched.remove(document);
					});
				}
				SFileRead &read = m_FileReads[document];
				read.Content = document->contentRevision();
				read.Lights = lights;
				read.Limits = m_FileLimits;
			}
		}
		else
		{
			m_FileMessage = "The lights of this kind of model are not read.";
		}
		m_DocumentPath = path;
	}
	SLighting next = m_Lighting;
	next.setFileLights(lights);
	// the switches of this run for the model, matched by node (switchKey)
	const QSet<QString> off = m_FileOff.value(m_DocumentPath);
	for (SLight &light : next.Lights)
	{
		if (light.Set == LightSetFile && off.contains(switchKey(light)))
			light.Enabled = false;
	}
	commit(next);
	emit fileLightsChanged();
}
