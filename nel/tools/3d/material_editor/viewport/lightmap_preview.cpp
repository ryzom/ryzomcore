/**
 * \file lightmap_preview.cpp
 * \brief The lightmap preview of the view (the Lightmaps switch): the lightmaps of the shown model
 * calculated in the background, the layers switched and tinted as the engine switches light groups,
 * the receivers shown with their lightmaps as their results come.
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
#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>

#include "viewport/lightmap_preview.h"
#include "ui/edit_interfaces.h"
#include "ui/lighting_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_core.h"

#include "doc/backend.h"

#include <nel/misc/common.h>
#include <nel/misc/debug.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_file.h>

#include <algorithm>
#include <thread>

namespace {

QString fromStd(const std::string &text)
{
	return QString::fromUtf8(text.c_str());
}

bool sameColour(const NLMISC::CRGBA &a, const NLMISC::CRGBA &b)
{
	return a.R == b.R && a.G == b.G && a.B == b.B;
}

/// The light of the editor a name of the scene is (its id), empty for a light of the file.
std::string editorIdOf(const std::string &name)
{
	const std::string prefix = LightmapEditorPrefix;
	return name.compare(0, prefix.size(), prefix) == 0 ? name.substr(prefix.size()) : std::string();
}

const char *s_SceneIds[3] = { "scene.sun", "scene.fill", "scene.back" };

/// The fast settings, the build options of the standalone lightmapper (shape_lightmapper without options):
/// shadows on, 0.25 m lumels, no oversampling, normal lighting.
NL3D::CMeshLightmapper::COptions toolOptions()
{
	NL3D::CMeshLightmapper::COptions options;
	options.bShadow = true;
	options.rLumelSize = 0.25f;
	options.nOverSampling = 1;
	options.nExportLighting = 0;
	return options;
}

QString statusOf(NL3D::CMeshLightmapper::TStatus status)
{
	return QString::fromLatin1(NL3D::CMeshLightmapper::statusName(status));
}

/// Two sets of options give the same lightmaps.
bool sameOptions(const NL3D::CMeshLightmapper::COptions &a, const NL3D::CMeshLightmapper::COptions &b)
{
	return a.bShadow == b.bShadow && a.rLumelSize == b.rLumelSize && a.nOverSampling == b.nOverSampling && a.nExportLighting == b.nExportLighting
	    && a.bShowLumel == b.bShowLumel;
}

/// The settings in a few words, for the status: "as the project builds them", "fast".
QString settingsLabel(const SLightmapSettingsUse &settings)
{
	if (settings.FromProject)
		return "as the project builds them";
	return settings.Asked == LightmapSettingsFast ? QString("fast") : QString("fast: the project's settings are not known");
}

} // namespace

QString lightmapOptionsText(const NL3D::CMeshLightmapper::COptions &options)
{
	return QString("%1, lumels of %2 m, %3, lighting limit %4")
	    .arg(options.bShadow ? "shadows" : "no shadows")
	    .arg((double)options.rLumelSize, 0, 'g', 4)
	    .arg(options.nOverSampling > 1 ? QString("oversampling %1").arg(options.nOverSampling) : QString("no oversampling"))
	    .arg(options.nExportLighting);
}

const char *lightmapStateName(TLightmapState state)
{
	switch (state)
	{
	case LightmapNoModel:
		return "no_model";
	case LightmapUnavailable:
		return "unavailable";
	case LightmapWaiting:
		return "waiting";
	case LightmapCollecting:
		return "collecting";
	case LightmapPreparing:
		return "preparing";
	case LightmapCalculating:
		return "calculating";
	case LightmapDone:
		return "done";
	case LightmapFailed:
		return "failed";
	default:
		return "off";
	}
}

const char *lightmapUseName(TLightmapUse use)
{
	switch (use)
	{
	case LightmapUseBaked:
		return "baked";
	case LightmapUseBakedNext:
		return "baked_next";
	case LightmapUseDynamic:
		return "dynamic";
	case LightmapUseReaches:
		return "reaches_lightmaps";
	case LightmapUseNotUsed:
		return "not_used";
	case LightmapUseNoRoom:
		return "no_room";
	default:
		return "off";
	}
}

bool CLightmapPreview::SBake::operator==(const SBake &other) const
{
	if (Excluded != other.Excluded || Editor.size() != other.Editor.size())
		return false;
	for (size_t i = 0; i < Editor.size(); ++i)
	{
		const NL3D::CLightmapLight &a = Editor[i].Light;
		const NL3D::CLightmapLight &b = other.Editor[i].Light;
		if (Editor[i].Id != other.Editor[i].Id || a.Type != b.Type || a.Position != b.Position || a.Direction != b.Direction
		    || a.rRadiusMin != b.rRadiusMin || a.rRadiusMax != b.rRadiusMax)
			return false;
		// the colours are the view's in layers of their own, baked in the shared one
		if (Mode != SceneModeSeparate && !sameColour(a.Diffuse, b.Diffuse))
			return false;
	}
	return true;
}

CLightmapPreview::CLightmapPreview(CLightingController *lighting, CSceneBinding *scene, CViewportCore *core, QObject *parent)
    : QObject(parent)
    , m_Lighting(lighting)
    , m_Scene(scene)
    , m_Core(core)
    , m_Factory(createLightmapSceneSource)
    , m_SettingsFactory(lightmapProjectSettings)
{
	m_Update.setSingleShot(true);
	m_Update.setInterval(0);
	connect(&m_Update, &QTimer::timeout, this, &CLightmapPreview::update);
	m_Settle.setSingleShot(true);
	m_Settle.setInterval(250);
	connect(&m_Settle, &QTimer::timeout, this, &CLightmapPreview::startPending);
	connect(m_Lighting, &CLightingController::lightingChanged, this, &CLightmapPreview::schedule);
	connect(m_Lighting, &CLightingController::fileLightsChanged, this, &CLightmapPreview::schedule);
	m_Status.Text = "Lightmaps off: LightMap materials are drawn as their Normal stand-ins.";
	schedule();
}

CLightmapPreview::~CLightmapPreview()
{
	shutdown();
}

void CLightmapPreview::cancelAll()
{
	m_ShuttingDown = true;
	m_Update.stop();
	m_Settle.stop();
	for (std::unique_ptr<SDoc> &doc : m_Docs)
	{
		if (doc->Work)
			doc->Work->cancel();
	}
	for (SOrphan &orphan : m_Orphans)
		orphan.Work->cancel();
}

void CLightmapPreview::shutdown()
{
	cancelAll();
	for (std::unique_ptr<SDoc> &doc : m_Docs)
	{
		if (doc->Work)
			doc->Work->join();
		doc->Running = false;
	}
	for (SOrphan &orphan : m_Orphans)
		orphan.Work->join();
}

uint CLightmapPreview::threadCount() const
{
	if (m_Threads)
		return m_Threads;
	const uint cores = std::thread::hardware_concurrency();
	// the thread of the window stays free
	return cores > 1 ? cores - 1 : 1;
}

bool CLightmapPreview::enabled() const
{
	return m_Lighting->lighting().Lightmaps;
}

uint CLightmapPreview::runningWorks() const
{
	uint running = 0;
	for (const std::unique_ptr<SDoc> &doc : m_Docs)
		running += doc->Running ? 1 : 0;
	return running + (uint)m_Orphans.size();
}

CLightmapPreview::SDoc *CLightmapPreview::docOf(IEditorDocument *document)
{
	for (std::unique_ptr<SDoc> &doc : m_Docs)
	{
		if (doc->Document == document)
			return doc.get();
	}
	return nullptr;
}

CLightmapPreview::SDoc *CLightmapPreview::docOfWork(uint64 work)
{
	for (std::unique_ptr<SDoc> &doc : m_Docs)
	{
		if (doc->Work && doc->Work->id() == work)
			return doc.get();
	}
	return nullptr;
}

CLightmapPreview::SDoc &CLightmapPreview::track(IEditorDocument *document)
{
	if (SDoc *known = docOf(document))
		return *known;
	m_Docs.push_back(std::unique_ptr<SDoc>(new SDoc()));
	SDoc &doc = *m_Docs.back();
	doc.Document = document;
	doc.ContentRevision = document->contentRevision();
	connect(document->materials(), &IMaterialList::materialChanged, this,
	    [this, document](TMaterialId id, bool shapesAffected) { onMaterialChanged(document, id, shapesAffected); });
	connect(document, &IEditorDocument::contentReplaced, this, [this, document]() {
		if (SDoc *changed = docOf(document))
		{
			changed->NeedsCollect = true;
			changed->Fingerprints.clear();
			changed->Unavailable.clear();
			changed->Probed = false;
			// (the settings of its project are read again with the new load)
			changed->ProjectRead = false;
			invalidate(*changed, true);
		}
		schedule();
	});
	connect(document, &QObject::destroyed, this, [this, document]() { forget(document); });
	return doc;
}

void CLightmapPreview::forget(IEditorDocument *document)
{
	for (size_t i = 0; i < m_Docs.size(); ++i)
	{
		SDoc &doc = *m_Docs[i];
		// a QPointer is cleared before destroyed() reaches here: the document of the entry is gone
		if (doc.Document && doc.Document != document)
			continue;
		if (doc.Work && doc.Running)
		{
			// its run ends on its own; nothing of it is applied
			doc.Work->cancel();
			SOrphan orphan;
			orphan.Work = std::move(doc.Work);
			orphan.SharedBuildReleased = doc.SharedBuildReleased;
			m_Orphans.push_back(std::move(orphan));
		}
		m_Docs.erase(m_Docs.begin() + i);
		--i;
	}
	if (!m_Shown)
		schedule();
}

void CLightmapPreview::setDocument(IEditorDocument *document)
{
	// one scene at a time: the model that is no longer shown is closed or replaced, and its calculation and its results
	// go with it (a run that goes on ends unseen)
	if (m_Shown && m_Shown != document)
	{
		m_Shown->disconnect(this);
		m_Shown->materials()->disconnect(this);
		forget(m_Shown);
	}
	m_Shown = document;
	if (document)
	{
		SDoc &doc = track(document);
		// the binding showed the model's stand-ins again
		for (std::map<uint32, SResultView>::iterator it = doc.Results.begin(); it != doc.Results.end(); ++it)
			it->second.Applied = false;
	}
	schedule();
}

void CLightmapPreview::schedule()
{
	if (!m_ShuttingDown)
		m_Update.start();
}

const SLight *CLightmapPreview::fileLightOf(const std::string &name, uint32 occurrence) const
{
	uint32 seen = 0;
	for (const SLight &light : m_Lighting->lighting().Lights)
	{
		if (light.Set != LightSetFile || !light.Decoded || light.Name != name)
			continue;
		if (seen++ == occurrence)
			return &light;
	}
	return nullptr;
}

NL3D::CLightmapLight CLightmapPreview::editorLight(const SLight &light, uint32 group, bool white) const
{
	const SLightingSpace space = m_Core->lightingSpace();
	const float radius = std::max(space.SceneRadius, 0.001f);
	const NLMISC::CVector toward = sceneLightToward(light.Azimuth, light.Elevation);
	NL3D::CLightmapLight out;
	out.LightGroup = group;
	if (light.Kind == LightDirectional)
	{
		out.Type = NL3D::CLightmapLight::LightDir;
		out.Direction = -toward;
	}
	else
	{
		// the Scene set's point lights have no attenuation: full light over the whole scene
		out.Type = NL3D::CLightmapLight::LightPoint;
		out.Position = space.SceneCentre + toward * (light.Distance * radius);
		out.Direction = -toward;
		const float reach = (light.Distance + 2.f) * radius * 2.f;
		out.rRadiusMin = reach;
		out.rRadiusMax = reach * 1.01f;
	}
	out.Diffuse = white ? NLMISC::CRGBA::White : light.Diffuse;
	out.Diffuse.A = 255;
	out.Specular = out.Diffuse;
	out.Ambient = NLMISC::CRGBA(0, 0, 0, 255);
	out.bCastShadow = true;
	out.bAmbientOnly = false;
	out.rMult = 1.f;
	return out;
}

CLightmapPreview::SBake CLightmapPreview::wantedBake(const SDoc &doc) const
{
	SBake bake;
	bake.Mode = doc.Bake.Mode;
	// a light of the current state alone in its layer stays in it when switched off: the layer's
	// factor switches it
	std::vector<sint32> alone;
	std::vector<std::string> aloneEditor;
	for (const SLightmapLayerInfo &layer : doc.LayerTable)
	{
		if (layer.Indices.size() != 1)
			continue;
		if (layer.Indices[0] >= 0)
			alone.push_back(layer.Indices[0]);
		else
			aloneEditor.push_back(editorIdOf(layer.Lights[0]));
	}
	if (doc.SceneKnown)
	{
		std::map<std::string, uint32> seen;
		for (size_t i = 0; i < doc.SceneLights.size(); ++i)
		{
			const std::string &name = doc.SceneLights[i].first;
			const uint32 occurrence = seen[name]++;
			const SLight *light = fileLightOf(name, occurrence);
			// a light of the scene the File set does not list is always baked
			if (!light || light->Enabled)
				continue;
			if (std::find(alone.begin(), alone.end(), (sint32)i) != alone.end())
				continue;
			bake.Excluded.push_back(std::make_pair(name, occurrence));
		}
	}
	else
	{
		std::map<std::string, uint32> seen;
		for (const SLight &light : m_Lighting->lighting().Lights)
		{
			if (light.Set != LightSetFile || !light.Decoded)
				continue;
			const uint32 occurrence = seen[light.Name]++;
			if (!light.Enabled)
				bake.Excluded.push_back(std::make_pair(light.Name, occurrence));
		}
	}
	for (uint slot = 0; slot < 3; ++slot)
	{
		const SLight *light = m_Lighting->lighting().find(s_SceneIds[slot]);
		if (!light)
			continue;
		const bool kept = doc.Bake.Mode == SceneModeSeparate && std::find(aloneEditor.begin(), aloneEditor.end(), light->Id) != aloneEditor.end();
		if (!light->Enabled && !kept)
			continue;
		SEditorLight editor;
		editor.Id = light->Id;
		editor.Light = editorLight(*light, 0, doc.Bake.Mode == SceneModeSeparate);
		bake.Editor.push_back(editor);
	}
	return bake;
}

SLightmapSettingsUse CLightmapPreview::wantedSettings(SDoc &doc)
{
	SLightmapSettingsUse settings;
	settings.Asked = m_Lighting->lighting().LightmapSettings;
	settings.Options = toolOptions();
	if (settings.Asked == LightmapSettingsFast || !doc.Document)
		return settings;
	if (!doc.ProjectRead)
	{
		doc.Project = m_SettingsFactory ? m_SettingsFactory(doc.Document) : SLightmapProjectSettings();
		doc.ProjectRead = true;
	}
	const SLightmapProjectSettings &project = doc.Project;
	settings.Project = project.Project;
	settings.File = project.File;
	settings.OtherProjects = project.OtherProjects;
	if (!project.Known)
	{
		// the fast ones, said with why
		settings.Problems = project.Problems;
		if (settings.Problems.isEmpty())
			settings.Problems << QString("The settings of the project of this file cannot be read.");
		return settings;
	}
	if (!project.ExportLighting)
	{
		settings.NoLighting = true;
		return settings;
	}
	settings.FromProject = true;
	settings.Options = project.Options;
	return settings;
}

void CLightmapPreview::invalidateSettings(SDoc &doc)
{
	// the scene and the lights the work holds stay prepared when they are of this state: the options do not change what is prepared
	const bool workCurrent = !doc.Running && doc.WorkGeneration == doc.Generation;
	++doc.Generation;
	if (workCurrent)
		doc.WorkGeneration = doc.Generation;
	if (doc.Running)
		doc.Work->cancel();
	dropResults(doc);
	doc.Pending = true;
	doc.Status = SLightmapStatus();
	doc.Status.State = LightmapWaiting;
	if (doc.Document == m_Shown)
		m_Settle.start();
}

void CLightmapPreview::invalidate(SDoc &doc, bool collect)
{
	++doc.Generation;
	doc.Bake = wantedBake(doc);
	if (collect)
	{
		doc.NeedsCollect = true;
		doc.Results.clear();
		if (doc.Document == m_Shown)
			restoreStandIns();
	}
	// a change of the lights: the results stay shown until the next run says which of them it leaves as
	// they are (SLightmapMessage::Kept)
	if (doc.Running)
		doc.Work->cancel();
	doc.Pending = true;
	doc.Status = SLightmapStatus();
	doc.Status.State = LightmapWaiting;
	// a drag of a direction asks again and again: the calculation starts when it stops
	if (doc.Document == m_Shown)
		m_Settle.start();
}

bool CLightmapPreview::available(QString *reason) const
{
	for (const std::unique_ptr<SDoc> &doc : m_Docs)
	{
		if (doc->Document && doc->Document == m_Shown)
		{
			if (reason)
				*reason = doc->Unavailable;
			return doc->Unavailable.isEmpty();
		}
	}
	if (reason)
		reason->clear();
	return true;
}

void CLightmapPreview::probe(SDoc &doc)
{
	if (doc.Probed && doc.ContentRevision == doc.Document->contentRevision())
		return;
	doc.Probed = true;
	doc.ContentRevision = doc.Document->contentRevision();
	const SLightmapSource source = m_Factory(doc.Document);
	doc.Unavailable = source.Source ? QString() : (source.Reason.isEmpty() ? QString("Nothing in this scene can be lightmapped.") : source.Reason);
	doc.Limits = source.Source ? fromStd(source.Source->limits()) : QString();
}

void CLightmapPreview::update()
{
	if (m_ShuttingDown)
		return;
	const SLighting &lighting = m_Lighting->lighting();
	// whether the shown model gives a lightmap scene, for the switch: also while it is off
	if (m_Shown)
		probe(track(m_Shown));
	if (!lighting.Lightmaps)
	{
		// off: nothing calculates, nothing of a calculation is kept for later
		m_Settle.stop();
		for (std::unique_ptr<SDoc> &doc : m_Docs)
		{
			if (doc->Running)
				doc->Work->cancel();
			if (doc->Pending || doc->Running || !doc->Results.empty() || doc->Status.State != LightmapOff)
			{
				++doc->Generation;
				doc->Results.clear();
			}
			doc->Pending = false;
			doc->Status = SLightmapStatus();
			// the settings of the project are read again when the switch goes on
			doc->ProjectRead = false;
			doc->SettingsSet = false;
		}
		restoreStandIns();
		m_Core->setLightGroupColors(std::vector<NLMISC::CRGBA>());
		m_Status = SLightmapStatus();
		m_Status.Text = "Lightmaps off: LightMap materials are drawn as their Normal stand-ins.";
		emit changed();
		return;
	}
	if (!m_Shown)
	{
		m_Status = SLightmapStatus();
		m_Status.State = LightmapNoModel;
		m_Status.Text = "Lightmaps: no scene is open.";
		emit changed();
		return;
	}
	SDoc &doc = track(m_Shown);
	if (!doc.Unavailable.isEmpty())
	{
		restoreStandIns();
		doc.Status = SLightmapStatus();
		doc.Status.State = LightmapUnavailable;
		doc.Status.Reason = doc.Unavailable;
		updateStatus(doc);
		m_Status = doc.Status;
		emit changed();
		return;
	}
	// the settings: the project's are read again when the setting changes to them, and other options than those of the results
	// calculate every receiver again
	if (lighting.LightmapSettings != doc.Asked)
	{
		doc.Asked = lighting.LightmapSettings;
		doc.ProjectRead = false;
	}
	const SLightmapSettingsUse settings = wantedSettings(doc);
	if (settings.NoLighting)
	{
		// the build of the project gives the file no lightmaps: none is calculated, and what was is not shown
		if (doc.Running || doc.Pending || !doc.Results.empty())
		{
			++doc.Generation;
			if (doc.Running)
				doc.Work->cancel();
			dropResults(doc);
		}
		restoreStandIns();
		doc.Pending = false;
		doc.Settings = settings;
		doc.SettingsSet = true;
		doc.Status = SLightmapStatus();
		doc.Status.State = LightmapUnavailable;
		doc.Status.Reason = QString("The project '%1' exports this file without lighting (ShapeExportOptExportLighting of '%2'), so its build gives it no "
		                            "lightmaps: choose Fast to see the lightmaps the file would have.")
		                        .arg(settings.Project, QDir::toNativeSeparators(settings.File));
		updateStatus(doc);
		m_Status = doc.Status;
		emit changed();
		return;
	}
	if (doc.SettingsSet && !sameOptions(settings.Options, doc.Settings.Options))
		invalidateSettings(doc);
	doc.Settings = settings;
	doc.SettingsSet = true;
	const SBake wanted = wantedBake(doc);
	if (doc.NeedsCollect && !doc.Pending && (doc.Running || !doc.Results.empty() || doc.WorkGeneration == doc.Generation))
		invalidate(doc, true);
	else if (wanted != doc.Bake)
		invalidate(doc, false);
	// a calculation to start
	const bool missing = !doc.SceneKnown || doc.Results.size() < doc.Receivers.size() || doc.NeedsCollect || doc.WorkGeneration != doc.Generation;
	if (missing && doc.Status.State != LightmapFailed)
	{
		// a run that still ends (cancelled by the switch) starts the next one when it does
		doc.Pending = true;
		if (doc.Status.State == LightmapOff)
			doc.Status.State = LightmapWaiting;
		if (!doc.Running && !m_Settle.isActive())
			startRun(doc);
	}
	applyResults(doc);
	applyFactors(doc);
	updateStatus(doc);
	m_Status = doc.Status;
	emit changed();
}

void CLightmapPreview::startPending()
{
	if (m_ShuttingDown || !enabled() || !m_Shown)
		return;
	SDoc *doc = docOf(m_Shown);
	if (doc && doc->Pending && !doc->Running)
		startRun(*doc);
	schedule();
}

void CLightmapPreview::startRun(SDoc &doc)
{
	if (!doc.Document)
		return;
	SLightmapRun run;
	run.Generation = doc.Generation;
	if (!doc.Work)
		doc.Work.reset(new CLightmapWork(this, this, m_NextWork++));
	const bool collect = doc.NeedsCollect || !doc.Work->hasScene() || !doc.SceneKnown;
	if (collect)
	{
		SLightmapSource source = m_Factory(doc.Document);
		if (!source.Source)
		{
			doc.Unavailable = source.Reason.isEmpty() ? QString("Nothing in this scene can be lightmapped.") : source.Reason;
			doc.Pending = false;
			schedule();
			return;
		}
		run.Source = source.Source;
		doc.SharedBuildReleased = source.SharedBuildReleased;
		doc.NeedsCollect = false;
		computeFingerprints(doc);
		// a new scene: nothing calculated before is of it
		doc.Results.clear();
		if (doc.Document == m_Shown)
			restoreStandIns();
	}
	run.SetLights = collect || doc.WorkGeneration != doc.Generation;
	if (run.SetLights && !collect)
	{
		// the results it may keep: those of the work's last state (a failed one is tried again)
		for (std::map<uint32, SResultView>::const_iterator it = doc.Results.begin(); it != doc.Results.end(); ++it)
		{
			if (it->second.Result && it->second.Result->Status != NL3D::CMeshLightmapper::StatusFailed)
				run.Held.push_back(it->first);
		}
	}
	doc.Bake = wantedBake(doc);
	run.ExcludedFileLights = doc.Bake.Excluded;
	for (const SEditorLight &editor : doc.Bake.Editor)
	{
		const SLight *light = m_Lighting->lighting().find(editor.Id);
		if (!light)
			continue;
		SLightmapEditorLight candidate;
		candidate.Id = editor.Id;
		for (uint slot = 0; slot < 3; ++slot)
		{
			if (editor.Id == s_SceneIds[slot])
				candidate.Slot = slot;
		}
		candidate.Own = editorLight(*light, 0, true);
		candidate.Shared = editorLight(*light, 0, false);
		run.EditorLights.push_back(candidate);
	}
	run.Limit = m_Core->lightmapsPerMaterial();
	// the options of the setting (update() sets them, and calculates again when they change)
	if (!doc.SettingsSet)
	{
		doc.Settings = wantedSettings(doc);
		doc.SettingsSet = true;
	}
	run.Options = doc.Settings.Options;
	run.Threads = threadCount();
	run.TestFailReceiver = m_TestFailReceiver;
	run.TestFailure = m_TestFailure;
	if (!run.SetLights)
	{
		// the receivers that have no result yet
		for (uint32 i = 0; i < (uint32)doc.Receivers.size(); ++i)
		{
			if (!doc.Results.count(i))
				run.Receivers.push_back(i);
		}
	}
	run.Camera = m_Core->lightingSpace().Camera;
	run.Frustum = m_Core->frustum();
	if (!run.SetLights && run.Receivers.empty() && doc.SceneKnown)
	{
		doc.Pending = false;
		return;
	}
	doc.Pending = false;
	doc.Running = true;
	doc.Clock.start();
	doc.Status.State = collect ? LightmapCollecting : (run.SetLights ? LightmapPreparing : LightmapCalculating);
	doc.Status.Fraction = 0.f;
	doc.Status.FirstSeconds = -1.0;
	doc.Status.DoneSeconds = -1.0;
	doc.Status.Reason.clear();
	++m_Counters.Runs;
	doc.Work->start(run);
}

void CLightmapPreview::lightmapMessage(uint64 work, const std::shared_ptr<SLightmapMessage> &message)
{
	if (m_ShuttingDown)
	{
		// nothing is applied any more, but what waited for the shared build may run
		if (message->Kind == SLightmapMessage::KindCollected && message->Source && message->Source->holdsSharedBuild())
		{
			if (SDoc *owner = docOfWork(work))
			{
				if (owner->SharedBuildReleased)
					owner->SharedBuildReleased();
			}
			for (SOrphan &orphan : m_Orphans)
			{
				if (orphan.Work->id() == work && orphan.SharedBuildReleased)
					orphan.SharedBuildReleased();
			}
		}
		return;
	}
	SDoc *doc = docOfWork(work);
	if (!doc)
	{
		// the run of a closed model: it ends, and nothing of it is applied
		for (size_t i = 0; i < m_Orphans.size(); ++i)
		{
			if (m_Orphans[i].Work->id() != work)
				continue;
			// the shared build is free again: what a load or a rebuild queued for it may run
			if (message->Kind == SLightmapMessage::KindCollected && message->Source && message->Source->holdsSharedBuild() && m_Orphans[i].SharedBuildReleased)
				m_Orphans[i].SharedBuildReleased();
			if (message->Kind == SLightmapMessage::KindFinished)
			{
				m_Orphans[i].Work->join();
				m_Orphans.erase(m_Orphans.begin() + i);
			}
			break;
		}
		emit changed();
		return;
	}
	const bool current = message->Generation == doc->Generation;
	const bool shown = doc->Document == m_Shown;
	switch (message->Kind)
	{
	case SLightmapMessage::KindCollected:
		++m_Counters.Collections;
		if (message->Source && message->Source->holdsSharedBuild() && doc->SharedBuildReleased)
			doc->SharedBuildReleased();
		// a collection cancelled or failed: the next run collects again
		if (!message->Ok)
			doc->NeedsCollect = true;
		if (message->Ok)
		{
			doc->SceneLights = message->SceneLights;
			doc->SceneKnown = true;
			doc->Notes.clear();
			if (message->Source)
			{
				for (const std::string &note : message->Source->notes())
					doc->Notes << fromStd(note);
			}
			for (const std::string &note : message->SceneNotes)
				doc->Notes << fromStd(note);
		}
		if (current && !message->Ok && !message->Cancelled)
		{
			doc->Status.State = LightmapFailed;
			doc->Status.Reason = fromStd(message->Error);
		}
		else if (current && message->Ok)
		{
			doc->Status.State = LightmapPreparing;
			doc->Status.Fraction = 0.f;
		}
		break;
	case SLightmapMessage::KindLayers:
		// what the work's scene holds now, whatever generation asked for it: the results the change of the
		// lights left as they are stay, the others are of an older state
		dropResults(*doc, message->Kept);
		m_Counters.Kept += (uint)message->Kept.size();
		doc->LayerTable = message->LayerTable;
		doc->Receivers = message->Receivers;
		doc->FileKeys = message->FileKeys;
		doc->Bake.Mode = message->EditorMode == EditorLayersSeparate ? SceneModeSeparate
		                                                             : (message->EditorMode == EditorLayersShared ? SceneModeShared : SceneModeNone);
		if (current)
		{
			doc->Status.Total = (uint32)doc->Receivers.size();
			if (shown)
				applyFactors(*doc);
		}
		break;
	case SLightmapMessage::KindProgress:
		if (current && doc->Running)
		{
			doc->Status.State = message->Phase == 0 ? LightmapCollecting : (message->Phase == 1 ? LightmapPreparing : LightmapCalculating);
			doc->Status.Fraction = message->Fraction;
		}
		break;
	case SLightmapMessage::KindResult: {
		++m_Counters.Results;
		const std::shared_ptr<SLightmapResult> &result = message->Result;
		if (!current || !result || result->Status == NL3D::CMeshLightmapper::StatusCancelled)
		{
			++m_Counters.Dropped;
			return;
		}
		SResultView &view = doc->Results[result->Receiver];
		view = SResultView();
		view.Result = result;
		doc->Status.State = LightmapCalculating;
		if (shown && enabled())
			applyResults(*doc);
		if (doc->Status.FirstSeconds < 0.0 && view.Applied)
			doc->Status.FirstSeconds = (double)doc->Clock.elapsed() / 1000.0;
		break;
	}
	case SLightmapMessage::KindFinished: {
		doc->Work->join();
		doc->Running = false;
		if (doc->Work->hasScene())
			doc->WorkGeneration = message->Generation;
		if (message->Prepared)
			++m_Counters.Prepares;
		if (current)
		{
			if (message->Ok)
			{
				doc->Status.State = LightmapDone;
				doc->Status.DoneSeconds = (double)doc->Clock.elapsed() / 1000.0;
			}
			else if (!message->Cancelled || !message->Error.empty())
			{
				doc->Status.State = LightmapFailed;
				if (!message->Error.empty())
					doc->Status.Reason = fromStd(message->Error);
			}
			else if (!doc->Pending && doc->Status.State != LightmapFailed)
			{
				// the runs of the shown model are cancelled by a change (which asks for the next) or by the switch
				// (which makes them of another generation): one that ends so is said, not left as if it ran
				doc->Status.State = LightmapFailed;
				doc->Status.Reason = "the calculation was cancelled; switch Lightmaps off and on to calculate again";
			}
		}
		if (doc->Pending && shown && enabled() && !m_Settle.isActive())
			startRun(*doc);
		updateStatus(*doc);
		if (shown)
		{
			m_Status = doc->Status;
			if (current && !doc->Running && !doc->Pending)
				emit finished(QString::fromLatin1(lightmapStateName(doc->Status.State)));
		}
		// what changed while it ran is looked at again
		schedule();
		break;
	}
	}
	if (shown)
	{
		updateStatus(*doc);
		m_Status = doc->Status;
		emit changed();
	}
}

void CLightmapPreview::applyResults(SDoc &doc)
{
	if (!m_Scene || doc.Document != m_Shown || !enabled())
		return;
	// the receivers' nodes: the k-th receiver of a name is the k-th node of the view of that name
	std::map<std::string, std::vector<quint32>> nodesByName;
	for (const std::pair<quint32, QString> &node : m_Scene->shownNodes())
		nodesByName[node.second.toStdString()].push_back(node.first);
	std::map<std::string, uint32> seen;
	std::vector<quint32> nodeOfReceiver(doc.Receivers.size(), 0);
	for (size_t i = 0; i < doc.Receivers.size(); ++i)
	{
		const std::vector<quint32> &nodes = nodesByName[doc.Receivers[i].Name];
		const uint32 occurrence = seen[doc.Receivers[i].Name]++;
		nodeOfReceiver[i] = occurrence < nodes.size() ? nodes[occurrence] : 0;
	}
	for (std::map<uint32, SResultView>::iterator it = doc.Results.begin(); it != doc.Results.end(); ++it)
	{
		SResultView &view = it->second;
		if (view.Applied || !view.Result)
			continue;
		const SLightmapResult &result = *view.Result;
		view.Node = it->first < nodeOfReceiver.size() ? nodeOfReceiver[it->first] : 0;
		if (!result.Shape)
		{
			view.Applied = true;
			view.Problem = result.Error.empty() ? statusOf(result.Status) : fromStd(result.Error);
			continue;
		}
		if (!view.Node)
		{
			view.Applied = true;
			view.Problem = QString("no node of the view is named '%1'").arg(fromStd(result.Node));
			continue;
		}
		// the lightmap textures, made and given to the shape's LightMap materials here, on the thread of
		// the view: each layer's to the materials of its geometry (of a multi-LOD shape, those of its level)
		if (view.Textures.empty())
		{
			NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>((NL3D::IShape *)result.Shape);
			for (SLightmapResultLayer &layer : view.Result->Layers)
			{
				NLMISC::CSmartPtr<NL3D::ITexture> texture = new CLightmapTexture(layer.Bitmap, layer.Compressed);
				view.Textures.push_back(texture);
				// the texture keeps the pixels
				layer.Bitmap.reset();
				if (!mesh)
					continue;
				const uint end = layer.NumMaterials ? std::min((uint)mesh->getNbMaterial(), (uint)(layer.FirstMaterial + layer.NumMaterials)) : (uint)mesh->getNbMaterial();
				for (uint m = layer.FirstMaterial; m < end; ++m)
				{
					NL3D::CMaterial &material = mesh->getMaterial(m);
					if (material.getShader() == NL3D::CMaterial::LightMap && layer.Stage < material._LightMaps.size())
						material.setLightMap(layer.Stage, texture);
				}
			}
		}
		QString error;
		if (!m_Scene->setLightmappedShape(view.Node, result.Shape, &error))
		{
			view.Applied = true;
			view.Problem = error;
			continue;
		}
		view.Applied = true;
		if (result.Status == NL3D::CMeshLightmapper::StatusNoLightmapFaces)
			view.Problem = "no face has a LightMap material: drawn without lightmaps, as the shape the lightmapper builds";
		else if (result.Status == NL3D::CMeshLightmapper::StatusNoMapping)
			view.Problem = "its lightmap UVs are missing or out of range: drawn without lightmaps (black but for the camera light), as in the game";
		else if (!result.Note.empty())
			view.Problem = fromStd(result.Note);
		++m_Counters.Applied;
	}
}

void CLightmapPreview::dropResults(SDoc &doc, const std::vector<uint32> &kept)
{
	for (std::map<uint32, SResultView>::iterator it = doc.Results.begin(); it != doc.Results.end();)
	{
		if (std::find(kept.begin(), kept.end(), it->first) != kept.end())
		{
			++it;
			continue;
		}
		// the node shows its stand-in again
		if (doc.Document == m_Shown && m_Scene && it->second.Applied && it->second.Node && m_Scene->isLightmapped(it->second.Node))
			m_Scene->setLightmappedShape(it->second.Node, nullptr);
		it = doc.Results.erase(it);
	}
}

void CLightmapPreview::restoreStandIns()
{
	if (m_Scene)
		m_Scene->clearLightmappedShapes();
	if (SDoc *doc = m_Shown ? docOf(m_Shown) : nullptr)
	{
		for (std::map<uint32, SResultView>::iterator it = doc->Results.begin(); it != doc->Results.end(); ++it)
			it->second.Applied = false;
	}
}

std::string CLightmapPreview::layerIdOf(const SDoc &doc, const SLightmapLayerKey &key) const
{
	(void)doc;
	return NLMISC::toString("group.%u", key.Group) + (key.AnimatedLight.empty() ? std::string() : "." + key.AnimatedLight);
}

std::vector<SLightmapLayerState> CLightmapPreview::layersOf(const SDoc &doc) const
{
	std::vector<SLightmapLayerState> layers;
	const SLighting &lighting = m_Lighting->lighting();
	for (size_t i = 0; i < doc.LayerTable.size(); ++i)
	{
		const SLightmapLayerInfo &info = doc.LayerTable[i];
		SLightmapLayerState layer;
		layer.Group = info.Key.Group;
		layer.AnimatedLight = info.Key.AnimatedLight;
		layer.ViewGroup = (uint32)i;
		bool anyOn = false;
		std::map<std::string, uint32> seen;
		for (size_t k = 0; k < info.Lights.size(); ++k)
		{
			const std::string editor = editorIdOf(info.Lights[k]);
			if (!editor.empty())
			{
				layer.Editor = true;
				layer.LightIds.push_back(editor);
				const SLight *light = lighting.find(editor);
				layer.LightNames.push_back(light ? std::string(lightSetLabel(light->Set)) + " " + light->Name : editor);
				anyOn = anyOn || (light && light->Enabled);
				continue;
			}
			// the occurrence of the name among the lights of the collected scene
			const sint32 index = k < info.Indices.size() ? info.Indices[k] : -1;
			uint32 occurrence = 0;
			for (sint32 j = 0; j < index && j < (sint32)doc.SceneLights.size(); ++j)
				occurrence += doc.SceneLights[j].first == info.Lights[k] ? 1 : 0;
			const SLight *light = fileLightOf(info.Lights[k], occurrence);
			layer.LightIds.push_back(light ? light->Id : std::string());
			layer.LightNames.push_back(info.Lights[k]);
			anyOn = anyOn || !light || light->Enabled;
		}
		if (layer.Editor && doc.Bake.Mode == SceneModeShared)
		{
			layer.Id = "scene";
			layer.Name = "Scene lights";
			layer.Enabled = anyOn;
			layer.Colour = NLMISC::CRGBA::White;
		}
		else if (layer.Editor)
		{
			const SLight *light = lighting.find(layer.LightIds.front());
			layer.Id = layer.LightIds.front();
			layer.Name = light ? QString("%1 %2").arg(lightSetLabel(light->Set), fromStd(light->Name)) : fromStd(layer.Id);
			layer.Enabled = light && light->Enabled;
			layer.Colour = light ? light->Diffuse : NLMISC::CRGBA::White;
		}
		else
		{
			layer.Id = layerIdOf(doc, info.Key);
			layer.Name = info.Key.AnimatedLight.empty() ? QString("Group %1").arg(info.Key.Group)
			                                            : QString("Group %1, %2").arg(info.Key.Group).arg(fromStd(info.Key.AnimatedLight));
			std::map<std::string, bool>::const_iterator off = doc.LayerOff.find(layer.Id);
			layer.Enabled = off == doc.LayerOff.end() || !off->second;
			std::map<std::string, NLMISC::CRGBA>::const_iterator colour = doc.LayerColour.find(layer.Id);
			layer.Colour = colour != doc.LayerColour.end() ? colour->second : NLMISC::CRGBA::White;
		}
		layer.Colour.A = 255;
		layer.Factor = layer.Enabled && anyOn ? layer.Colour : NLMISC::CRGBA(0, 0, 0, 255);
		for (std::map<uint32, SResultView>::const_iterator it = doc.Results.begin(); it != doc.Results.end(); ++it)
		{
			for (const SLightmapResultLayer &kept : it->second.Result->Layers)
			{
				if (kept.Layer == i)
				{
					++layer.Receivers;
					break;
				}
			}
		}
		layers.push_back(layer);
	}
	return layers;
}

std::vector<SLightmapLayerState> CLightmapPreview::layers() const
{
	const SDoc *doc = nullptr;
	for (const std::unique_ptr<SDoc> &candidate : m_Docs)
	{
		if (candidate->Document && candidate->Document == m_Shown)
			doc = candidate.get();
	}
	return doc ? layersOf(*doc) : std::vector<SLightmapLayerState>();
}

void CLightmapPreview::applyFactors(const SDoc &doc)
{
	if (doc.Document != m_Shown)
		return;
	const std::vector<SLightmapLayerState> layers = layersOf(doc);
	std::vector<NLMISC::CRGBA> colours(layers.size(), NLMISC::CRGBA::White);
	for (const SLightmapLayerState &layer : layers)
		colours[layer.ViewGroup] = layer.Factor;
	m_Core->setLightGroupColors(colours);
}

bool CLightmapPreview::setLayer(const std::string &id, const bool *enabled, const NLMISC::CRGBA *colour, QString &error)
{
	SDoc *doc = m_Shown ? docOf(m_Shown) : nullptr;
	if (!doc)
	{
		error = "no scene is open";
		return false;
	}
	const std::vector<SLightmapLayerState> layers = layersOf(*doc);
	const SLightmapLayerState *layer = nullptr;
	QStringList known;
	for (const SLightmapLayerState &candidate : layers)
	{
		known << fromStd(candidate.Id);
		if (candidate.Id == id)
			layer = &candidate;
	}
	if (!layer)
	{
		error = known.isEmpty() ? QString("the shown model has no lightmap layer (yet)")
		                        : QString("there is no layer '%1'; the layers are %2").arg(fromStd(id), known.join(", "));
		return false;
	}
	if (layer->Editor)
	{
		if (layer->Id == "scene")
		{
			error = "the Scene lights share one layer here, baked with their colors: switch or tint the Scene lights themselves (that calculates it again)";
			return false;
		}
		// a Scene light's layer is the light: its check and its diffuse colour
		const SLight *current = m_Lighting->lighting().find(layer->Id);
		if (!current)
		{
			error = "the light of the layer is gone";
			return false;
		}
		SLight light = *current;
		if (enabled)
			light.Enabled = *enabled;
		if (colour)
			light.Diffuse = *colour;
		m_Lighting->updateLight(light);
		return true;
	}
	if (enabled)
		doc->LayerOff[layer->Id] = !*enabled;
	if (colour)
		doc->LayerColour[layer->Id] = *colour;
	applyFactors(*doc);
	emit changed();
	return true;
}

SLightmapLightUse CLightmapPreview::lightUse(const SLight &light) const
{
	SLightmapLightUse use;
	const SDoc *doc = nullptr;
	for (const std::unique_ptr<SDoc> &candidate : m_Docs)
	{
		if (candidate->Document && candidate->Document == m_Shown)
			doc = candidate.get();
	}
	const std::vector<SLightmapLayerState> layers = doc ? layersOf(*doc) : std::vector<SLightmapLayerState>();
	const SLightmapLayerState *layer = nullptr;
	for (const SLightmapLayerState &candidate : layers)
	{
		if (std::find(candidate.LightIds.begin(), candidate.LightIds.end(), light.Id) != candidate.LightIds.end())
			layer = &candidate;
	}
	if (layer)
	{
		use.Use = LightmapUseBaked;
		use.Layer = layer->Id;
		use.Label = layer->Editor ? QString("baked") : QString("group %1").arg(layer->Group);
		use.Tip = QString("Baked into the lightmap layer %1 (%2 light%3).").arg(layer->Name, QString::number(layer->LightIds.size()), layer->LightIds.size() == 1 ? QString() : QString("s"));
		if (!light.Enabled)
			use.Tip += " Switched off, alone in its layer: the layer is not drawn, without a calculation.";
		else if (layer->LightIds.size() > 1 && !layer->Editor)
			use.Tip += " It shares the layer: its check calculates again the receivers it reaches.";
		else if (layer->Editor && layer->Id != "scene")
			use.Tip += " Its check switches the layer and its diffuse color tints it without calculating again; its ambient and specular "
			           "colors do not reach lightmaps, and a change of its direction or distance calculates again.";
		if (light.Set == LightSetFile && light.Realtime && light.Enabled)
			use.Tip += " As a realtime light it also lights dynamically what has no lightmaps.";
		else if (light.Set == LightSetScene && light.Enabled)
			use.Tip += " It also lights dynamically what has no lightmaps.";
		return use;
	}
	if (light.Set == LightSetView)
	{
		if (!light.Enabled)
			return use;
		if (light.InfluencesLightmaps && (light.Kind == LightPoint || light.Kind == LightSpot))
		{
			use.Use = LightmapUseReaches;
			use.Label = "reaches LM";
			use.Tip = "The one dynamic light the engine lets reach lightmapped surfaces, on top of their lightmaps (the player's light in the game); it "
			          "lights the rest too. Lights attached to the view are never baked.";
		}
		else
		{
			use.Use = LightmapUseDynamic;
			use.Label = "dynamic";
			use.Tip = "Attached to the view, so never baked: it lights only what has no lightmaps (a lightmapped surface takes the camera light alone).";
		}
		return use;
	}
	if (light.Set == LightSetScene)
	{
		if (doc && doc->Bake.Mode == SceneModeNone)
		{
			use.Use = light.Enabled ? LightmapUseNoRoom : LightmapUseOff;
			use.Label = light.Enabled ? QString("no room") : QString();
			use.Tip = QString("The lightmaps have no layer left for the Scene lights: it lights only what has no lightmaps. %1").arg(layerRule());
			return use;
		}
		if (light.Enabled)
		{
			use.Use = LightmapUseBakedNext;
			use.Label = "baking";
			use.Tip = "Switched on: it comes into the lightmaps with the calculation that runs or waits.";
		}
		return use;
	}
	// the File set
	if (!light.Decoded)
	{
		use.Use = LightmapUseNotUsed;
		use.Label = "not used";
		use.Tip = "The lighting of the view does not read this light: it takes part neither in the lightmaps nor in the dynamic lighting of the view.";
		return use;
	}
	bool inScene = false;
	if (doc && doc->SceneKnown)
	{
		for (const std::pair<std::string, SLightmapLayerKey> &scene : doc->SceneLights)
			inScene = inScene || scene.first == light.Name;
	}
	if (doc && doc->SceneKnown && !inScene)
	{
		if (light.Realtime && light.Enabled)
		{
			use.Use = LightmapUseDynamic;
			use.Label = "dynamic";
			use.Tip = "Not a lightmap light of the file: as a realtime light it lights only what has no lightmaps.";
		}
		else
		{
			use.Use = LightmapUseNotUsed;
			use.Label = "not used";
			use.Tip = "Neither a lightmap light of the file nor a realtime one: it lights nothing in this mode.";
		}
		return use;
	}
	if (light.Enabled)
	{
		use.Use = LightmapUseBakedNext;
		use.Label = "baking";
		use.Tip = "A lightmap light of the file: it comes into the lightmaps with the calculation that runs or waits.";
	}
	return use;
}

TLightmapSceneMode CLightmapPreview::sceneMode() const
{
	for (const std::unique_ptr<SDoc> &doc : m_Docs)
	{
		if (doc->Document && doc->Document == m_Shown)
			return doc->Bake.Mode;
	}
	return SceneModeUnknown;
}

QString CLightmapPreview::layerRule() const
{
	const uint limit = m_Core->lightmapsPerMaterial();
	const QString draws = limit <= 4 ? QString("Direct3D draws at most %1 lightmaps of a material at once").arg(limit)
	                                 : QString("This driver draws up to %1 lightmaps of a material (Direct3D: 4)").arg(limit);
	uint32 keys = 0;
	for (const std::unique_ptr<SDoc> &doc : m_Docs)
	{
		if (doc->Document && doc->Document == m_Shown)
			keys = doc->FileKeys;
	}
	switch (sceneMode())
	{
	case SceneModeSeparate:
		return QString("%1; the file has %2 layer%3, so each Scene light switched on gets a layer of its own.").arg(draws).arg(keys).arg(keys == 1 ? "" : "s");
	case SceneModeShared:
		return QString("%1; the file has %2 layers, so the Scene lights switched on share one layer, baked with their colors (their checks and colors "
		               "calculate it again).")
		    .arg(draws)
		    .arg(keys);
	case SceneModeNone:
		return QString("%1; the file has %2 layers, so none is left for the Scene lights.").arg(draws).arg(keys);
	default:
		return QString("%1: the Scene lights get layers of their own when the file's layers leave room for three, one shared layer when they leave room "
		               "for one.")
		    .arg(draws);
	}
}

QString CLightmapPreview::limits() const
{
	for (const std::unique_ptr<SDoc> &doc : m_Docs)
	{
		if (doc->Document && doc->Document == m_Shown)
			return doc->Limits.trimmed();
	}
	return QString();
}

std::vector<SLightmapReceiverState> CLightmapPreview::receivers() const
{
	std::vector<SLightmapReceiverState> states;
	const SDoc *doc = nullptr;
	for (const std::unique_ptr<SDoc> &candidate : m_Docs)
	{
		if (candidate->Document && candidate->Document == m_Shown)
			doc = candidate.get();
	}
	if (!doc)
		return states;
	for (size_t i = 0; i < doc->Receivers.size(); ++i)
	{
		SLightmapReceiverState state;
		state.Node = fromStd(doc->Receivers[i].Name);
		state.Faces = doc->Receivers[i].Faces;
		std::map<uint32, SResultView>::const_iterator it = doc->Results.find((uint32)i);
		if (it == doc->Results.end())
		{
			state.Status = "pending";
			states.push_back(state);
			continue;
		}
		const SResultView &view = it->second;
		state.ViewNode = view.Node;
		state.Status = statusOf(view.Result->Status);
		state.Reason = view.Problem;
		state.Shown = view.Applied && view.Result->Shape && m_Scene && m_Scene->isLightmapped(view.Node);
		state.Seconds = view.Result->Stats.Total;
		for (size_t l = 0; l < view.Result->Layers.size(); ++l)
		{
			const SLightmapResultLayer &layer = view.Result->Layers[l];
			const CLightmapTexture *texture = l < view.Textures.size() ? dynamic_cast<const CLightmapTexture *>((const NL3D::ITexture *)view.Textures[l]) : nullptr;
			state.Bitmaps.push_back(texture ? &texture->source() : &layer.Bitmap);
			state.Layers.push_back(layer.Layer);
		}
		states.push_back(state);
	}
	return states;
}

void CLightmapPreview::updateStatus(SDoc &doc)
{
	SLightmapStatus &s = doc.Status;
	s.Notes = doc.Notes;
	s.Lit = s.Unlit = s.Failed = 0;
	for (std::map<uint32, SResultView>::const_iterator it = doc.Results.begin(); it != doc.Results.end(); ++it)
	{
		switch (it->second.Result->Status)
		{
		case NL3D::CMeshLightmapper::StatusLit:
			++s.Lit;
			break;
		case NL3D::CMeshLightmapper::StatusNoLightmapFaces:
		case NL3D::CMeshLightmapper::StatusNoMapping:
		case NL3D::CMeshLightmapper::StatusNoGeometry:
			++s.Unlit;
			break;
		default:
			++s.Failed;
			break;
		}
	}
	s.Done = (uint32)doc.Results.size();
	s.Total = (uint32)doc.Receivers.size();
	s.Settings = doc.Settings;
	const int percent = (int)(s.Fraction * 100.f + 0.5f);
	QString others;
	if (s.Unlit)
		others += QString(", %1 without lightmaps").arg(s.Unlit);
	if (s.Failed)
		others += QString(", %1 failed").arg(s.Failed);
	// the settings of the calculation, in the line of each of its states
	const QString lead = QString("Lightmaps (%1)").arg(settingsLabel(doc.Settings));
	const QString with = doc.Settings.FromProject
	    ? QString("the settings of %1: %2").arg(doc.Settings.Project, lightmapOptionsText(doc.Settings.Options))
	    : QString("the lightmapper's defaults: %1").arg(lightmapOptionsText(doc.Settings.Options));
	bool calculation = true;
	s.Label.clear();
	switch (s.State)
	{
	case LightmapOff:
		s.Text = "Lightmaps off: LightMap materials are drawn as their Normal stand-ins.";
		calculation = false;
		break;
	case LightmapUnavailable:
		s.Text = QString("Lightmaps: none for this scene. %1").arg(s.Reason);
		s.Label = "None for this scene";
		calculation = false;
		break;
	case LightmapWaiting:
		s.Text = "Lightmaps: calculating again when the changes settle.";
		s.Label = "Waiting for the changes to settle";
		break;
	case LightmapCollecting:
		s.Text = QString("%1: reading the scene (%2%).").arg(lead).arg(percent);
		s.Label = QString("Reading the scene (%1%)").arg(percent);
		break;
	case LightmapPreparing:
		s.Text = QString("%1: preparing the scene (%2%).").arg(lead).arg(percent);
		s.Label = QString("Preparing the scene (%1%)").arg(percent);
		break;
	case LightmapCalculating:
		s.Text = QString("%1: %2 of %3 receivers (%4%).").arg(lead).arg(s.Done).arg(s.Total).arg(percent);
		s.Label = QString("Calculating receiver %1 of %2").arg(qMin(s.Done + 1, s.Total)).arg(s.Total);
		break;
	case LightmapDone:
		s.Text = QString("%1: %2 of %3 receivers lit%4, in %5 s, with %6.").arg(lead).arg(s.Lit).arg(s.Total).arg(others).arg(s.DoneSeconds, 0, 'f', 1).arg(with);
		s.Label = QString("%1 of %2 receivers lit in %3 s").arg(s.Lit).arg(s.Total).arg(s.DoneSeconds, 0, 'f', 1);
		break;
	case LightmapFailed:
		s.Text = QString("Lightmaps failed: %1").arg(s.Reason);
		s.Label = "The calculation failed";
		break;
	default:
		s.Text = "Lightmaps: no scene is open.";
		calculation = false;
		break;
	}
	// the project's settings asked for and not known: the fast ones run, said with why and the remedy
	if (calculation && !doc.Settings.Problems.isEmpty())
		s.Text += " " + doc.Settings.Problems.join(" ") + " Choose Fast to calculate with these settings without this note.";
}

QByteArray CLightmapPreview::fingerprint(IEditorDocument *document, quint64 material) const
{
	// what the lightmapper reads of a material: of a receiver its shader, diffuse and double side, of an
	// occluder its blend, alpha test, opacity, diffuse, stained glass and the texture of stage 0
	NL3D::CMaterial built;
	QString error;
	if (!document->materials()->previewLightmapMaterial(material, built, error))
		return QByteArray("error:") + error.toUtf8();
	return materialFingerprint(built);
}

QByteArray CLightmapPreview::materialFingerprint(const NL3D::CMaterial &built)
{
	const NLMISC::CRGBA diffuse = built.getDiffuse();
	NL3D::ITexture *texture = built.getTexture(0);
	std::string text = NLMISC::toString("%d|%d|%d|%g|%u,%u,%u,%u|%d|%d|%s", (int)built.getShader(), built.getBlend() ? 1 : 0, built.getAlphaTest() ? 1 : 0,
	    built.getAlphaTestThreshold(), (uint)diffuse.R, (uint)diffuse.G, (uint)diffuse.B, (uint)diffuse.A, built.getDoubleSided() ? 1 : 0,
	    built.getStainedGlassWindow() ? 1 : 0, texture ? texture->getShareName().c_str() : "");
	// the alpha of the texture of a blended or alpha tested occluder makes its shadow: its file as it is on disk now (the collection
	// reads the file again, and the ray tracer the textures of the new scene)
	const NL3D::CTextureFile *file = dynamic_cast<const NL3D::CTextureFile *>(texture);
	if (file && (built.getBlend() || built.getAlphaTest()))
	{
		const QFileInfo info(QString::fromUtf8(file->getFileName().c_str()));
		text += NLMISC::toString("|%lld|%lld", info.isFile() ? (long long)info.size() : -1LL, info.isFile() ? (long long)info.lastModified().toMSecsSinceEpoch() : -1LL);
	}
	return QByteArray(text.c_str());
}

void CLightmapPreview::computeFingerprints(SDoc &doc)
{
	doc.Fingerprints.clear();
	if (!doc.Document)
		return;
	IMaterialList *list = doc.Document->materials();
	QVector<TMaterialId> ids = list->topLevel();
	for (int i = 0; i < ids.size(); ++i)
	{
		for (const SSubMaterialSlot &slot : list->subMaterials(ids[i]))
		{
			if (slot.Material != 0 && !ids.contains(slot.Material))
				ids.append(slot.Material);
		}
	}
	for (TMaterialId id : ids)
		doc.Fingerprints.insert(id, fingerprint(doc.Document, id));
}

void CLightmapPreview::onMaterialChanged(IEditorDocument *document, quint64 material, bool shapesAffected)
{
	SDoc *doc = docOf(document);
	if (!doc)
		return;
	if (!doc->Unavailable.isEmpty())
	{
		// a LightMap shader may have come: the model is asked again
		doc->Probed = false;
		doc->Unavailable.clear();
		schedule();
		return;
	}
	if (doc->Fingerprints.isEmpty())
		return;
	// the shapes built again (their UVs, their vertex format): the scene too
	if (shapesAffected || doc->Fingerprints.value(material) != fingerprint(document, material))
	{
		doc->NeedsCollect = true;
		doc->Fingerprints.clear();
		if (enabled())
			invalidate(*doc, true);
		schedule();
	}
}
