/**
 * \file lightmap_preview.h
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

#ifndef NL_MATERIAL_EDITOR_LIGHTMAP_PREVIEW_H
#define NL_MATERIAL_EDITOR_LIGHTMAP_PREVIEW_H

#include "ui/edit_interfaces.h"
#include "viewport/lighting.h"
#include "viewport/lightmap_job.h"
#include "viewport/lightmap_source.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <nel/misc/rgba.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace NL3D {
class CMaterial;
}

class CLightingController;
class CSceneBinding;
class CViewportCore;
class IEditorDocument;

/// What the preview of the shown model does.
enum TLightmapState
{
	/// The Lightmaps switch is off.
	LightmapOff = 0,
	/// No scene is open.
	LightmapNoModel,
	/// The model gives no lightmap scene (SLightmapStatus::Reason says why).
	LightmapUnavailable,
	/// A change asks for a calculation: it starts when the changes settle.
	LightmapWaiting,
	/// The scene is read from the model (the shared shape build of a .max file).
	LightmapCollecting,
	/// The scene-wide data of the calculation (CLightmapContext::prepare).
	LightmapPreparing,
	/// The receivers, Done of Total.
	LightmapCalculating,
	/// Every receiver has its result.
	LightmapDone,
	/// The calculation failed (Reason).
	LightmapFailed
};

/// "off", "no_model", "unavailable", "waiting", "collecting", "preparing", "calculating", "done",
/// "failed".
const char *lightmapStateName(TLightmapState state);

/// The options a calculation of the preview runs with, and where they come from (SLighting::LightmapSettings).
struct SLightmapSettingsUse
{
	/// The setting of the view.
	TLightmapSettings Asked = LightmapSettingsProject;
	/// The options are the project's (asked for, and read whole); false: the lightmapper's defaults.
	bool FromProject = false;
	NL3D::CMeshLightmapper::COptions Options;
	/// Asked for the project's: the project, its process.py and the other projects that export the folder, as far as known.
	QString Project;
	QString File;
	QStringList OtherProjects;
	/// Asked for the project's: the project exports the file without lighting, so its export has no lightmaps (none is
	/// calculated).
	bool NoLighting = false;
	/// Asked for the project's, and they are not known: why, each with its remedy (the calculation runs with the defaults).
	QStringList Problems;
};

/// The options in words: "shadows, lumels of 0.25 m, no oversampling, lighting limit 0".
QString lightmapOptionsText(const NL3D::CMeshLightmapper::COptions &options);

struct SLightmapStatus
{
	TLightmapState State = LightmapOff;
	QString Reason;
	uint32 Done = 0;
	uint32 Total = 0;
	/// The done part of the phase, 0 to 1.
	float Fraction = 0.f;
	/// The receivers lit (a multi-LOD one: when a level is), those without lightmaps (no LightMap face, no
	/// lightmap UVs), and those that failed.
	uint32 Lit = 0;
	uint32 Unlit = 0;
	uint32 Failed = 0;
	/// From the start of the calculation: to the first receiver shown, to the last; -1 before.
	double FirstSeconds = -1.0;
	double DoneSeconds = -1.0;
	/// The settings of the calculation, those the results shown are of.
	SLightmapSettingsUse Settings;
	/// The state in full: the settings of the calculation, and why they are not the project's where they are not known.
	QString Text;
	/// The same in a few words, for the panel and the status bar, which have the text behind it ("4 of 4 receivers lit in 0.8 s");
	/// empty while the switch is off and without a scene.
	QString Label;
	/// What the collection of the scene found wrong with it (ILightmapSceneSource::notes), one line each.
	QStringList Notes;
};

/// One layer of the shown model's lightmaps.
struct SLightmapLayerState
{
	/// "group.<g>" or "group.<g>.<animated light>" for a layer of the file; "scene.sun", "scene.fill",
	/// "scene.back" for the Scene lights in layers of their own, "scene" for their shared layer.
	std::string Id;
	QString Name;
	/// The light group of the layer's lights in the scene (for the editor's: the number it gave them).
	uint32 Group = 0;
	std::string AnimatedLight;
	/// A layer of the editor's Scene lights.
	bool Editor = false;
	/// The lights of the layer (ids of the Lighting panel, empty for a light of the scene the File set
	/// does not list) and their names.
	std::vector<std::string> LightIds;
	std::vector<std::string> LightNames;
	/// The layer's switch and colour (a Scene light in its own layer: the light's check and diffuse).
	bool Enabled = true;
	NLMISC::CRGBA Colour = NLMISC::CRGBA::White;
	/// The light group of the layer in the view (CScene::setLightGroupColor).
	uint32 ViewGroup = 0;
	/// What the layer is multiplied with now (black when it is off or none of its lights is on).
	NLMISC::CRGBA Factor = NLMISC::CRGBA::White;
	/// The receivers that kept the layer.
	uint32 Receivers = 0;
};

/// What a light does with the Lightmaps switch on.
enum TLightmapUse
{
	/// Off: it lights nothing.
	LightmapUseOff = 0,
	/// Baked into a layer of the lightmaps (SLightmapLightUse::Layer); it also lights what has no
	/// lightmaps dynamically when the game does (a realtime light).
	LightmapUseBaked,
	/// Switched on, it comes into the lightmaps with the calculation that runs or waits.
	LightmapUseBakedNext,
	/// It lights only what has no lightmaps: the engine lets one light reach lightmapped surfaces.
	LightmapUseDynamic,
	/// The one point light that reaches lightmapped surfaces (with their lightmaps), and lights the rest.
	LightmapUseReaches,
	/// It lights nothing in this mode (a light of the file that is neither a lightmap nor a realtime light,
	/// one not decoded).
	LightmapUseNotUsed,
	/// A Scene light that the lightmaps have no room for (SLightmapStatus, the layer rule): it lights
	/// only what has no lightmaps.
	LightmapUseNoRoom
};

/// "off", "baked", "baked_next", "dynamic", "reaches_lightmaps", "not_used", "no_room".
const char *lightmapUseName(TLightmapUse use);

struct SLightmapLightUse
{
	TLightmapUse Use = LightmapUseOff;
	/// The layer it is baked into (SLightmapLayerState::Id).
	std::string Layer;
	/// A few words for the panel ("layer group 2", "dynamic", "reaches LM") and the explanation.
	QString Label;
	QString Tip;
};

/// How the editor's Scene lights enter the lightmaps (the layer rule).
enum TLightmapSceneMode
{
	/// Not decided yet (before the scene of the model is known).
	SceneModeUnknown = 0,
	/// Each Scene light switched on has a layer of its own: its check and its colour switch and tint it.
	SceneModeSeparate,
	/// The Scene lights switched on share one layer, baked with their colours: their checks and colours
	/// calculate it again.
	SceneModeShared,
	/// No room for them: they light only what has no lightmaps.
	SceneModeNone
};

/// One receiver of the shown model, for the tests and the endpoint.
struct SLightmapReceiverState
{
	QString Node;
	/// The node of the view showing it; 0 when none was found.
	quint32 ViewNode = 0;
	/// "pending", "lit", "no-lightmap-faces", "no-mapping", "failed"...
	QString Status;
	QString Reason;
	bool Shown = false;
	uint32 Faces = 0;
	double Seconds = 0.0;
	/// The lightmaps the view holds, by stage (of a multi-LOD receiver, those of each level, a level after the other).
	std::vector<const NLMISC::CBitmap *> Bitmaps;
	std::vector<uint32> Layers;
};

/**
 * The Lightmaps switch of the lighting (SLighting::Lightmaps) is the preview's. On, the shown model's
 * lightmaps are calculated in the background (lightmap_job.h) from the lightmap scene its document
 * gives (lightmap_source.h), and each receiver shows its lightmapped shape when its result lands
 * (CSceneBinding::setLightmappedShape). Off, the view shows the stand-ins again, exactly as before.
 *
 * Settings (SLighting::LightmapSettings): as the project builds them, the options the shape process gives
 * the lightmapper for the workspace project that exports the file (lightmapProjectSettings: shadows,
 * lumel size, oversampling, lighting limit), read when the switch goes on, when the setting changes to
 * them and when the model is loaded again; or fast, the options of the standalone lightmapper without
 * options (shadows on, 0.25 m lumels, no oversampling, normal lighting). A node's lumel size multiplier
 * and compression settings are in the scene. Where the project's are asked for and not known (a file in
 * no project, a process.py that is not read), the fast ones are used and the status says so, with why and
 * the remedy; where the project exports the file without lighting, nothing is calculated and the status
 * says so. The results of one set of options are never shown for another: a change of the options
 * calculates every receiver again (a change of the setting that gives the same options keeps them).
 *
 * Layers: the lightmapper makes a layer per light group and animated light; the view gives each layer
 * a light group of its own and switches and tints it with the scene's group colours, without a
 * calculation. The lights of the file the lightmapper takes (its lightmap lights) are baked in their
 * groups; a light alone in its layer switches with the layer, one that shares it calculates again the
 * receivers it reaches (the lightmapper recalculates them whole; the others keep their results, as a
 * result depends only on the lights that reach its receiver). The Scene lights enter the bake when switched
 * on, each with a light group of its own (above the file's) when the layers fit the lightmaps a
 * material of the view's driver draws (CViewportCore::lightmapsPerMaterial; the file's layers count
 * fully), in one shared layer when only one more fits, not at all when none does. A Scene light in a
 * layer of its own is baked white and tinted by its diffuse colour; its ambient and specular colours do
 * not reach lightmaps. Its direction or distance calculates again. The View lights are never baked: the
 * camera light is the one light that reaches lightmapped surfaces (its flag), the others light what has
 * no lightmaps.
 *
 * Recalculation: a material edit that changes what the lightmapper reads of it (shader, blend, alpha
 * test, opacity, diffuse, double sided, stained glass, the texture of stage 0) or the shapes, a revert
 * or a reload collect the scene again; a change of the baked lights prepares it again and calculates
 * the receivers the change reaches (with the same layers; a change of the layers, every receiver), the
 * others keeping their results shown. Edits that only
 * change how a lightmapped material is drawn (its other textures, its texture matrices) show at once
 * (the binding builds the material again). A calculation starts when the changes settle; one that runs
 * is cancelled first, and every run has a generation: a result of another generation is never applied.
 * One scene at a time: the model that is no longer shown (closed or replaced) takes its calculation
 * and its results with it, a run that goes on ending unseen. One work for the shown model
 * (CLightmapWork), on about as many threads as the machine has cores but one.
 */
class CLightmapPreview : public QObject, public ILightmapListener
{
	Q_OBJECT

public:
	typedef std::function<SLightmapSource(IEditorDocument *document)> TSourceFactory;
	typedef std::function<SLightmapProjectSettings(IEditorDocument *document)> TSettingsFactory;

	CLightmapPreview(CLightingController *lighting, CSceneBinding *scene, CViewportCore *core, QObject *parent = nullptr);
	/// Cancels every calculation and waits for their threads.
	~CLightmapPreview() override;

	/// What the lightmapper reads of a material as the preview builds it: of a receiver its shader, diffuse and double side, of an
	/// occluder its blend, alpha test, opacity, diffuse, stained glass and the texture of stage 0, with the size and time of its file
	/// when the occluder blends or is alpha tested (the alpha of the texture makes its shadow): a material whose fingerprint
	/// changed is collected again (onMaterialChanged), also when the texture file changed on disk.
	static QByteArray materialFingerprint(const NL3D::CMaterial &built);

	/// The model the view shows (CSceneBinding::documentShown).
	void setDocument(IEditorDocument *document);
	/// The sources of the models (createLightmapSceneSource by default; the tests give their own).
	void setSourceFactory(const TSourceFactory &factory) { m_Factory = factory; }
	/// The settings the build gives the models (lightmapProjectSettings by default; the tests give their own).
	void setSettingsFactory(const TSettingsFactory &factory) { m_SettingsFactory = factory; }
	/// The time the changes settle in before a calculation starts, in milliseconds (250 by default).
	void setSettleDelay(int msecs) { m_Settle.setInterval(msecs); }
	/// The threads of a calculation (0: as many as the machine has cores but one).
	void setThreadCount(uint threads) { m_Threads = threads; }
	uint threadCount() const;
	/// For the tests: the calculation of a receiver of the runs from now on throws (CLightmapContext::setTestFailure);
	/// TestFailNone for none.
	void setTestReceiverFailure(uint32 receiver, NL3D::CLightmapContext::TTestFailure failure)
	{
		m_TestFailReceiver = receiver;
		m_TestFailure = failure;
	}

	bool enabled() const;
	/// Whether the shown model gives a lightmap scene (asked whether the switch is on or not); false with
	/// the reason, which the switch shows disabled.
	bool available(QString *reason = nullptr) const;
	const SLightmapStatus &status() const { return m_Status; }
	/// The layers of the shown model's lightmaps, in the order of the lightmapper.
	std::vector<SLightmapLayerState> layers() const;
	/// Switches or tints a layer (a Scene light's layer: its light's check and diffuse colour, through the
	/// lighting). False with the reason for an unknown layer.
	bool setLayer(const std::string &id, const bool *enabled, const NLMISC::CRGBA *colour, QString &error);
	/// What a light of the lighting does with the switch on.
	SLightmapLightUse lightUse(const SLight &light) const;
	/// How the Scene lights enter the lightmaps, and the rule in one line.
	TLightmapSceneMode sceneMode() const;
	QString layerRule() const;
	/// What the scene of the model leaves out or assumes (ILightmapSceneSource::limits).
	QString limits() const;
	/// The receivers of the shown model.
	std::vector<SLightmapReceiverState> receivers() const;

	/// Counters for the tests: runs started, scenes collected, contexts prepared, results received,
	/// results dropped (another generation), receivers shown with their lightmaps, results kept through a
	/// change of the lights (receivers it does not reach).
	struct SCounters
	{
		uint Runs = 0;
		uint Collections = 0;
		uint Prepares = 0;
		uint Results = 0;
		uint Dropped = 0;
		uint Applied = 0;
		uint Kept = 0;
	};
	const SCounters &counters() const { return m_Counters; }
	/// The runs whose threads are running (also those of closed models).
	uint runningWorks() const;

	/// Tells every calculation to stop and starts no other, without waiting for their threads (the first step of an
	/// exit: a collection that holds the shared shape build lets go of it between two nodes).
	void cancelAll();
	/// cancelAll, then waits for their threads to end (a window that goes).
	void shutdown();

	// ILightmapListener
	void lightmapMessage(uint64 work, const std::shared_ptr<SLightmapMessage> &message) override;

signals:
	/// The state, the progress or the layers changed.
	void changed();
	/// A calculation of the shown model ended: "done" or "failed".
	void finished(const QString &state);

private:
	struct SResultView
	{
		std::shared_ptr<SLightmapResult> Result;
		/// The lightmap texture of each layer of the result, in its order
		std::vector<NLMISC::CSmartPtr<NL3D::ITexture>> Textures;
		quint32 Node = 0;
		bool Applied = false;
		QString Problem;
	};

	/// The editor's lights a state of the bake asks for.
	struct SEditorLight
	{
		std::string Id;
		NL3D::CLightmapLight Light;
	};

	/// What a calculation bakes: the inputs compared to tell whether the lights changed.
	struct SBake
	{
		/// The lights of the file left out (unchecked), by name and occurrence.
		std::vector<std::pair<std::string, uint32>> Excluded;
		std::vector<SEditorLight> Editor;
		TLightmapSceneMode Mode = SceneModeUnknown;
		bool operator==(const SBake &other) const;
		bool operator!=(const SBake &other) const { return !(*this == other); }
	};

	struct SDoc
	{
		QPointer<IEditorDocument> Document;
		std::unique_ptr<CLightmapWork> Work;
		bool Running = false;
		/// A run waits for the running one to end, or for the changes to settle.
		bool Pending = false;
		/// The state the results must be of.
		uint64 Generation = 1;
		/// The state the work's scene holds (set and prepared), 0 for none.
		uint64 WorkGeneration = 0;
		/// The scene must be collected again (first run, an edit, a revert).
		bool NeedsCollect = true;
		quint64 ContentRevision = 0;
		/// Whether the model gives a lightmap scene was asked for this load of it.
		bool Probed = false;
		QString Unavailable;
		QString Limits;
		QStringList Notes;
		std::function<void()> SharedBuildReleased;
		SBake Bake;
		/// The lights of the collected scene (name and layer key, in order) and the file's layer keys.
		std::vector<std::pair<std::string, SLightmapLayerKey>> SceneLights;
		uint32 FileKeys = 0;
		bool SceneKnown = false;
		std::vector<SLightmapLayerInfo> LayerTable;
		std::vector<SLightmapReceiverInfo> Receivers;
		std::map<uint32, SResultView> Results;
		/// What the lightmapper reads of each material, as the scene was collected.
		QHash<quint64, QByteArray> Fingerprints;
		/// The switches and colours of the file's layers, by layer id, for the run of the editor.
		std::map<std::string, bool> LayerOff;
		std::map<std::string, NLMISC::CRGBA> LayerColour;
		/// The settings the project gives the model as last read, whether they were read for this state (the switch on, the setting
		/// asking for them, this load of the model), and the setting they were read for.
		SLightmapProjectSettings Project;
		bool ProjectRead = false;
		TLightmapSettings Asked = LightmapSettingsProject;
		/// The settings the results are of and the next run takes; set once the switch is on.
		SLightmapSettingsUse Settings;
		bool SettingsSet = false;
		SLightmapStatus Status;
		QElapsedTimer Clock;
	};

	SDoc *docOf(IEditorDocument *document);
	SDoc *docOfWork(uint64 work);
	SDoc &track(IEditorDocument *document);
	void forget(IEditorDocument *document);
	void schedule();
	void update();
	/// Asks the shown model's document whether it gives a lightmap scene, once per load of it.
	void probe(SDoc &doc);
	SBake wantedBake(const SDoc &doc) const;
	/// The settings the lighting asks for the model (the project's read when they are not).
	SLightmapSettingsUse wantedSettings(SDoc &doc);
	/// Other options than those of the results: every receiver is calculated again, none of the results is shown.
	void invalidateSettings(SDoc &doc);
	/// The editor's Scene light as the lightmapper takes it.
	NL3D::CLightmapLight editorLight(const SLight &light, uint32 group, bool white) const;
	void invalidate(SDoc &doc, bool collect);
	void startRun(SDoc &doc);
	void startPending();
	void applyResults(SDoc &doc);
	void applyFactors(const SDoc &doc);
	/// The results of a model but those of the kept receivers go; their nodes show their stand-ins again.
	void dropResults(SDoc &doc, const std::vector<uint32> &kept = std::vector<uint32>());
	void restoreStandIns();
	void updateStatus(SDoc &doc);
	QByteArray fingerprint(IEditorDocument *document, quint64 material) const;
	void computeFingerprints(SDoc &doc);
	void onMaterialChanged(IEditorDocument *document, quint64 material, bool shapesAffected);
	/// The UI light of a light of the scene (by name and occurrence among the decoded File lights).
	const SLight *fileLightOf(const std::string &name, uint32 occurrence) const;
	std::vector<SLightmapLayerState> layersOf(const SDoc &doc) const;
	std::string layerIdOf(const SDoc &doc, const SLightmapLayerKey &key) const;

	CLightingController *m_Lighting;
	/// The binding of the view; it outlives the preview (both are the session controller's, which shuts the
	/// preview down first).
	CSceneBinding *m_Scene;
	CViewportCore *m_Core;
	TSourceFactory m_Factory;
	TSettingsFactory m_SettingsFactory;
	QPointer<IEditorDocument> m_Shown;
	std::vector<std::unique_ptr<SDoc>> m_Docs;
	/// The works of closed models whose runs still end, with what their collection releases.
	struct SOrphan
	{
		std::unique_ptr<CLightmapWork> Work;
		std::function<void()> SharedBuildReleased;
	};
	std::vector<SOrphan> m_Orphans;
	uint64 m_NextWork = 1;
	QTimer m_Update;
	QTimer m_Settle;
	uint m_Threads = 0;
	uint32 m_TestFailReceiver = 0;
	NL3D::CLightmapContext::TTestFailure m_TestFailure = NL3D::CLightmapContext::TestFailNone;
	SLightmapStatus m_Status;
	SCounters m_Counters;
	bool m_ShuttingDown = false;
};

#endif // NL_MATERIAL_EDITOR_LIGHTMAP_PREVIEW_H
