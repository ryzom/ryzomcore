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

namespace {

/// What the File lights say of a file the lighting read no light of: that it has none, or, for a kind of file whose
/// light nodes do not carry their lights, why the lighting reads none (IEditorScene::showCategoryNotShown, as the Show
/// menu says it)
QString noFileLightsMessage(IEditorDocument *document)
{
	const QString notShown = document && document->scene() ? document->scene()->showCategoryNotShown(ShowLights) : QString();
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
			m_FileMessage = lights.empty() ? noFileLightsMessage(document) : QString();
		}
		else if (std::unique_ptr<IFileLights> provider = createFileLights(document))
		{
			m_FileLimits = QString::fromUtf8(provider->limits().c_str());
			std::string error;
			if (!provider->readLights(lights, error))
			{
				m_FileMessage = QString("The lights of this file cannot be read: %1.").arg(QString::fromUtf8(error.c_str()));
				nlwarning("Material editor: %s", m_FileMessage.toUtf8().constData());
				lights.clear();
			}
			else
			{
				m_FileMessage = lights.empty() ? noFileLightsMessage(document) : QString();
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
