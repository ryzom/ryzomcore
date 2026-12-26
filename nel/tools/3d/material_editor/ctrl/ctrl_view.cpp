/**
 * \file ctrl_view.cpp
 * \brief The view methods of the control endpoint: frames of the 3D view, the camera and its
 * navigation through the view's own input, picking, the background, the lighting (every light of
 * the three sets, the presets), the texture set, the animation and the highlight of the selection.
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
#include <QAction>
#include <QComboBox>

#include "ctrl/ctrl_input.h"
#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "doc/document.h"
#include "ui/lighting_controller.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/lightmap_preview.h"
#include "viewport/panoply_view.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "viewport/zone_light_preview.h"

#include <nel/misc/matrix.h>
#include <nel/misc/vector.h>

#include <algorithm>
#include <cmath>

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

namespace {

CJsonValue vectorJson(const NLMISC::CVector &v)
{
	CJsonValue a = CJsonValue::array();
	a.push(CJsonValue(QString::number(v.x, 'g', 7).toDouble()));
	a.push(CJsonValue(QString::number(v.y, 'g', 7).toDouble()));
	a.push(CJsonValue(QString::number(v.z, 'g', 7).toDouble()));
	return a;
}

NLMISC::CVector vectorOf(const CJsonValue &a)
{
	return NLMISC::CVector((float)a.at(0).getNumber(), (float)a.at(1).getNumber(), (float)a.at(2).getNumber());
}

CJsonValue colourJson(const NLMISC::CRGBA &colour)
{
	CJsonValue rgb = CJsonValue::array();
	rgb.push(CJsonValue((uint32)colour.R));
	rgb.push(CJsonValue((uint32)colour.G));
	rgb.push(CJsonValue((uint32)colour.B));
	return rgb;
}

NLMISC::CRGBA colourOf(const CJsonValue &a)
{
	return NLMISC::CRGBA((uint8)a.at(0).getInt(0), (uint8)a.at(1).getInt(0), (uint8)a.at(2).getInt(0));
}

double rounded(float value)
{
	return QString::number(value, 'g', 6).toDouble();
}

/// The kinds of animation of the scene that flags name (NL3D::UScene::TAnimateFlag), by name
CJsonValue animateKindsJson(uint32 flags)
{
	struct SKind
	{
		NL3D::UScene::TAnimateFlag Flag;
		const char *Name;
	};
	static const SKind kinds[] = { { NL3D::UScene::AnimateFlares, "flares" }, { NL3D::UScene::AnimateShadowFades, "shadow_fades" },
		{ NL3D::UScene::AnimateParticles, "particles" }, { NL3D::UScene::AnimateWater, "water" }, { NL3D::UScene::AnimateWind, "wind" },
		{ NL3D::UScene::AnimateAutoAnimations, "auto_animations" }, { NL3D::UScene::AnimateLightmaps, "lightmaps" },
		{ NL3D::UScene::AnimateTrails, "trails" } };
	CJsonValue names = CJsonValue::array();
	for (const SKind &kind : kinds)
	{
		if (flags & kind.Flag)
			names.push(CJsonValue(kind.Name));
	}
	return names;
}

const char *setStateName(TLightSetState state)
{
	switch (state)
	{
	case SetOn:
		return "on";
	case SetOff:
		return "off";
	case SetPartial:
		return "partial";
	default:
		return "empty";
	}
}

/// The lightmap preview as the Lighting panel shows it: the switch, the state of the calculation, the
/// layers and the receivers
CJsonValue lightmapPreviewJson(CEditorCtrl &ctrl, CJsonValue &lightmaps)
{
	CLightmapPreview *preview = ctrl.window()->lighting()->lightmapPreview();
	lightmaps.set("enabled", ctrl.window()->lighting()->lighting().Lightmaps);
	lightmaps.set("settings", lightmapSettingsName(ctrl.window()->lighting()->lighting().LightmapSettings));
	// whether the switch has something to light: a lightmap receiver, or landscape zones with their tile bank
	QString unavailable;
	lightmaps.set("available", ctrl.window()->lighting()->lightmapsAvailable(&unavailable));
	if (!unavailable.isEmpty())
		lightmaps.set("unavailable", windowJson(ctrl, unavailable));
	if (!preview)
	{
		lightmaps.set("state", "unavailable");
		lightmaps.set("reason", "the view has no lightmap preview (no model session)");
		return lightmaps;
	}
	const SLightmapStatus &status = preview->status();
	lightmaps.set("state", lightmapStateName(status.State));
	lightmaps.set("text", windowJson(ctrl, status.Text));
	if (!status.Reason.isEmpty())
		lightmaps.set("reason", windowJson(ctrl, status.Reason));
	lightmaps.set("receivers_done", (uint32)status.Done);
	lightmaps.set("receivers_total", (uint32)status.Total);
	lightmaps.set("fraction", rounded(status.Fraction));
	lightmaps.set("lit", (uint32)status.Lit);
	lightmaps.set("without_lightmaps", (uint32)status.Unlit);
	lightmaps.set("failed", (uint32)status.Failed);
	if (status.FirstSeconds >= 0.0)
		lightmaps.set("first_receiver_seconds", QString::number(status.FirstSeconds, 'f', 3).toDouble());
	if (status.DoneSeconds >= 0.0)
		lightmaps.set("done_seconds", QString::number(status.DoneSeconds, 'f', 3).toDouble());
	// the options of the calculation, those of the lightmaps shown, and where they come from (none before a calculation of the shown model)
	if ((status.State != LightmapOff && status.State != LightmapNoModel && status.State != LightmapUnavailable) || status.Settings.NoLighting)
	{
		const SLightmapSettingsUse &settings = status.Settings;
		CJsonValue options = CJsonValue::object();
		options.set("settings", lightmapSettingsName(settings.Asked));
		options.set("from_project", settings.FromProject);
		options.set("project", settings.Project.isEmpty() ? CJsonValue() : toJson(settings.Project));
		options.set("process_py", settings.File.isEmpty() ? CJsonValue() : windowJson(ctrl, settings.File));
		if (!settings.OtherProjects.isEmpty())
			options.set("other_projects", toJson(settings.OtherProjects));
		options.set("export_lighting", !settings.NoLighting);
		options.set("shadows", settings.Options.bShadow);
		options.set("lumel_size", (double)settings.Options.rLumelSize);
		options.set("oversampling", (sint32)settings.Options.nOverSampling);
		options.set("lighting_limit", (sint32)settings.Options.nExportLighting);
		if (!settings.Problems.isEmpty())
			options.set("not_from_project", windowJson(ctrl, settings.Problems.join(" ")));
		lightmaps.set("options", options);
	}
	const char *modes[] = { "unknown", "separate", "shared", "none" };
	lightmaps.set("scene_lights", modes[(int)preview->sceneMode()]);
	lightmaps.set("layer_rule", windowJson(ctrl, preview->layerRule()));
	lightmaps.set("lightmaps_per_material", (uint32)ctrl.window()->viewport()->core().lightmapsPerMaterial());
	lightmaps.set("threads", (uint32)preview->threadCount());
	if (!preview->limits().isEmpty())
		lightmaps.set("limits", windowJson(ctrl, preview->limits()));
	CJsonValue layers = CJsonValue::array();
	for (const SLightmapLayerState &layer : preview->layers())
	{
		CJsonValue l = CJsonValue::object();
		l.set("id", layer.Id);
		l.set("name", toJson(layer.Name));
		l.set("group", (uint32)layer.Group);
		l.set("animated_light", layer.AnimatedLight);
		l.set("editor", layer.Editor);
		CJsonValue lights = CJsonValue::array();
		for (size_t i = 0; i < layer.LightNames.size(); ++i)
		{
			CJsonValue light = CJsonValue::object();
			light.set("id", i < layer.LightIds.size() && !layer.LightIds[i].empty() ? CJsonValue(layer.LightIds[i]) : CJsonValue());
			light.set("name", layer.LightNames[i]);
			lights.push(light);
		}
		l.set("lights", lights);
		l.set("enabled", layer.Enabled);
		l.set("color", colourJson(layer.Colour));
		l.set("factor", colourJson(layer.Factor));
		l.set("view_group", (uint32)layer.ViewGroup);
		l.set("receivers", (uint32)layer.Receivers);
		layers.push(l);
	}
	lightmaps.set("layers", layers);
	uint32 shown = 0;
	CJsonValue unlit = CJsonValue::array();
	for (const SLightmapReceiverState &receiver : preview->receivers())
	{
		shown += receiver.Shown ? 1 : 0;
		if (!receiver.Reason.isEmpty() && unlit.size() < 64)
			unlit.push(CJsonValue::object().set("node", toJson(receiver.Node)).set("status", toJson(receiver.Status)).set("reason", windowJson(ctrl, receiver.Reason)));
	}
	lightmaps.set("receivers_shown", shown);
	lightmaps.set("receiver_notes", unlit);
	return lightmaps;
}

/// The lighting as the Lighting panel shows it, with what the engine made of it in the last frame
CJsonValue lightingJson(CEditorCtrl &ctrl)
{
	CLightingController *controller = ctrl.window()->lighting();
	const SLighting &lighting = controller->lighting();
	const std::vector<TLightRole> roles = controller->roles();
	const SLightingReport &report = controller->report();
	const SLightingFrame &frame = ctrl.window()->viewport()->core().lightingFrame();
	const bool reportUsable = report.Valid && report.Reached.size() == lighting.Lights.size() && report.InReach.size() == lighting.Lights.size();
	CJsonValue r = CJsonValue::object();
	r.set("ambient", colourJson(lighting.Ambient));
	r.set("lights_per_model", (uint32)lighting.LightsPerModel);
	const int preset = controller->preset();
	r.set("preset", preset >= 0 ? lightingPresetName((TLightingPreset)preset) : "custom");
	CJsonValue sets = CJsonValue::object();
	for (int s = 0; s < LightSetCount; ++s)
		sets.set(lightSetName((TLightSet)s), setStateName(lighting.setState((TLightSet)s)));
	r.set("sets", sets);
	std::string sun;
	std::string lightmapLight;
	std::string lightmapNote;
	CJsonValue lights = CJsonValue::array();
	for (size_t i = 0; i < lighting.Lights.size(); ++i)
	{
		const SLight &light = lighting.Lights[i];
		if (roles[i] == RoleSun)
			sun = light.Id;
		if (light.InfluencesLightmaps && lightmapLight.empty())
		{
			lightmapLight = light.Id;
			lightmapNote = lightmapLightNote(light);
		}
		CJsonValue l = CJsonValue::object();
		l.set("id", light.Id);
		l.set("set", lightSetName(light.Set));
		l.set("name", light.Name);
		l.set("kind", lightKindName(light.Kind));
		l.set("enabled", light.Enabled);
		l.set("role", lightRoleName(roles[i]));
		l.set("ambient", colourJson(light.Ambient));
		l.set("diffuse", colourJson(light.Diffuse));
		l.set("specular", colourJson(light.Specular));
		if (light.AtCamera)
		{
			l.set("at_camera", true);
		}
		else if (light.builtin())
		{
			l.set("azimuth", rounded(light.Azimuth));
			l.set("elevation", rounded(light.Elevation));
			if (light.Kind != LightDirectional)
				l.set("distance", rounded(light.Distance));
		}
		else
		{
			l.set("position", vectorJson(light.Position));
			l.set("direction", vectorJson(light.Direction));
			l.set("decoded", light.Decoded);
			l.set("realtime", light.Realtime);
			l.set("sun", light.Sun);
		}
		if (light.AttenuationEnd > 0.f)
		{
			CJsonValue attenuation = CJsonValue::array();
			attenuation.push(CJsonValue(rounded(light.AttenuationBegin)));
			attenuation.push(CJsonValue(rounded(light.AttenuationEnd)));
			l.set("attenuation", attenuation);
		}
		if (light.Kind == LightSpot)
		{
			CJsonValue spot = CJsonValue::array();
			spot.push(CJsonValue(rounded(light.SpotAngleBegin)));
			spot.push(CJsonValue(rounded(light.SpotAngleEnd)));
			l.set("spot_radians", spot);
		}
		l.set("light_group", (uint32)light.LightGroup);
		l.set("animated_light", light.AnimatedLight);
		l.set("multiplier", rounded(light.Multiplier));
		l.set("static", light.Static);
		l.set("influences_lightmaps", light.InfluencesLightmaps);
		if (!light.Note.empty())
			l.set("note", light.Note);
		// where the last frame placed it
		if (i < frame.Lights.size() && frame.Lights[i].Id == light.Id && frame.Lights[i].isPointLightModel())
			l.set("world_position", vectorJson(frame.Lights[i].Position));
		if (roles[i] == RoleSun && frame.SunId == light.Id)
			l.set("world_direction", vectorJson(frame.SunDirection));
		if (reportUsable)
		{
			l.set("models_lit", (uint32)report.Reached[i]);
			l.set("models_in_reach", (uint32)report.InReach[i]);
		}
		// what it does with the Lightmaps switch on
		if (CLightmapPreview *preview = controller->lightmapPreview())
		{
			const SLightmapLightUse use = preview->lightUse(light);
			CJsonValue u = CJsonValue::object();
			u.set("use", lightmapUseName(use.Use));
			if (!use.Layer.empty())
				u.set("layer", use.Layer);
			if (!use.Tip.isEmpty())
				u.set("tip", windowJson(ctrl, use.Tip));
			l.set("lightmap_use", u);
		}
		lights.push(l);
	}
	r.set("sun", sun.empty() ? CJsonValue() : CJsonValue(sun));
	// the marker of the Lighting panel: the light that would reach lightmapped surfaces, and the rule
	CJsonValue lightmaps = CJsonValue::object();
	lightmaps.set("light", lightmapLight.empty() ? CJsonValue() : CJsonValue(lightmapLight));
	lightmaps.set("rule", lightmapLightRule());
	if (!lightmapNote.empty())
		lightmaps.set("note", lightmapNote);
	lightmapPreviewJson(ctrl, lightmaps);
	r.set("lightmaps", lightmaps);
	r.set("lights", lights);
	r.set("file_message", windowJson(ctrl, controller->fileMessage()));
	r.set("file_limits", windowJson(ctrl, controller->fileLimits()));
	CJsonValue engine = CJsonValue::object();
	engine.set("frame_drawn", reportUsable);
	if (reportUsable)
	{
		engine.set("models", (uint32)report.Models);
		engine.set("models_merging", (uint32)report.ModelsMerging);
	}
	engine.set("sun_ambient", colourJson(frame.SunAmbient));
	engine.set("point_light_models", (uint32)frame.pointLightModels());
	r.set("engine", engine);
	return r;
}

CViewportWidget *viewport(CEditorCtrl &ctrl)
{
	return ctrl.window()->viewport();
}

/// The view takes input: it has its driver and it is shown
bool requireView(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CViewportWidget *view = viewport(ctrl);
	if (!view->isReady())
	{
		failCall(ctrl, call, view->problem().isEmpty() ? QString("the 3D view has no driver yet: wait for the state ready (app.info says why not)") : view->problem());
		return false;
	}
	if (!view->isVisible())
	{
		call.fail("the 3D view is not shown");
		return false;
	}
	return true;
}

CJsonValue cameraJson(CEditorCtrl &ctrl)
{
	CViewportCore &core = viewport(ctrl)->core();
	NL3D::CNavMouseListener &navigation = core.navigation();
	const NLMISC::CMatrix &matrix = navigation.getViewMatrix();
	CJsonValue r = CJsonValue::object();
	r.set("position", vectorJson(matrix.getPos()));
	r.set("direction", vectorJson(matrix.getJ()));
	r.set("up", vectorJson(matrix.getK()));
	r.set("target", vectorJson(navigation.target()));
	r.set("target_distance", QString::number(navigation.targetDistance(), 'g', 7).toDouble());
	const NL3D::CFrustum &frustum = core.frustum();
	r.set("perspective", frustum.Perspective);
	if (frustum.Perspective && frustum.Near > 0.f)
		r.set("fov_degrees", QString::number(2.0 * std::atan(frustum.Right / frustum.Near) * 180.0 / 3.14159265358979, 'g', 5).toDouble());
	r.set("near", (double)frustum.Near);
	r.set("far", (double)frustum.Far);
	r.set("view_width", (uint32)core.width());
	r.set("view_height", (uint32)core.height());
	NLMISC::CAABBox box;
	if (core.sceneBounds(box))
	{
		r.set("scene_centre", vectorJson(box.getCenter()));
		r.set("scene_half_size", vectorJson(box.getHalfSize()));
	}
	return r;
}

void methodScreenshot(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CViewportWidget *view = viewport(ctrl);
	const bool sized = !call.getArgs().get("width").isNull() || !call.getArgs().get("height").isNull();
	if (sized && (call.getArgs().get("width").isNull() || call.getArgs().get("height").isNull()))
	{
		call.fail("give both width and height, or neither for the size of the view");
		return;
	}
	QString error;
	const QImage frame = sized ? view->grabFrameAt(QSize((int)argInt(call, "width", 0), (int)argInt(call, "height", 0)), &error) : view->grabFrame(&error);
	if (frame.isNull())
	{
		failCall(ctrl, call, error);
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("width", (sint32)frame.width());
	r.set("height", (sint32)frame.height());
	r.set("driver", viewportDriverName(view->driverChoice()));
	r.set("hidden_window", view->drawsIntoHiddenWindow());
	replyWithImage(call, frame, r);
}

void methodSetCamera(CEditorCtrl &ctrl, CCtrlCall &call)
{
	if (!requireView(ctrl, call))
		return;
	const NLMISC::CVector position = vectorOf(call.getArgs().get("position"));
	const NLMISC::CVector target = vectorOf(call.getArgs().get("target"));
	NLMISC::CVector forward = target - position;
	if (forward.norm() < 1e-5f)
	{
		call.fail("position and target are the same point: the camera looks from one to the other");
		return;
	}
	forward.normalize();
	// the up of the world, unless the camera looks along it
	NLMISC::CVector up(0.f, 0.f, 1.f);
	if (std::fabs(forward * up) > 0.999f)
		up = NLMISC::CVector(0.f, 1.f, 0.f);
	NLMISC::CVector right = forward ^ up;
	right.normalize();
	up = right ^ forward;
	up.normalize();
	NLMISC::CMatrix matrix;
	matrix.identity();
	matrix.setRot(right, forward, up, true);
	matrix.setPos(position);
	NL3D::CNavMouseListener &navigation = viewport(ctrl)->core().navigation();
	// a step of the view history, as a drag makes one
	navigation.pushViewState();
	navigation.setMatrix(matrix);
	navigation.setTarget(target);
	call.reply(cameraJson(ctrl));
}

void methodFrame(CEditorCtrl &ctrl, CCtrlCall &call)
{
	if (!requireView(ctrl, call))
		return;
	if (argBool(call, "selection", false))
	{
		// View > Frame Selection, as F in the view
		QString error;
		if (!ctrl.controller() || !ctrl.controller()->frameSelection(&error))
		{
			failCall(ctrl, call, error.isEmpty() ? QString("the window has no session yet: wait for the state ready") : error);
			return;
		}
	}
	else
	{
		// View > Frame All
		ctrl.window()->frameAction()->trigger();
	}
	call.reply(cameraJson(ctrl));
}

void methodHistory(CEditorCtrl &ctrl, CCtrlCall &call)
{
	if (!requireView(ctrl, call))
		return;
	NL3D::CNavMouseListener &navigation = viewport(ctrl)->core().navigation();
	const bool previous = argText(call, "step") == "previous";
	if (!(previous ? navigation.viewUndo() : navigation.viewRedo()))
	{
		call.fail(previous ? "there is no previous view (Shift+Z)" : "there is no next view (Shift+Y)");
		return;
	}
	call.reply(cameraJson(ctrl));
}

bool viewPoint(CEditorCtrl &ctrl, CCtrlCall &call, int &x, int &y);

/// A drag of the middle button in the view with modifiers, as the navigation of the Zone Painter takes it
void methodNavigate(CEditorCtrl &ctrl, CCtrlCall &call, Qt::KeyboardModifiers modifiers, bool vertical)
{
	if (!requireView(ctrl, call))
		return;
	CViewportWidget *view = viewport(ctrl);
	QPoint centre = view->rect().center();
	const QPoint delta(vertical ? 0 : (int)argInt(call, "dx", 0), (int)argInt(call, "dy", 0));
	if (call.getArgs().get("fast").getBool(false))
		modifiers |= Qt::ControlModifier;
	if (call.getArgs().get("one_axis").getBool(false))
		modifiers |= Qt::ShiftModifier;
	// a drag of the left button from empty space, as on a touchpad without a middle button (from a point of the view)
	const bool left = call.getArgs().get("left").getBool(false);
	const bool atX = !call.getArgs().get("x").isNull(), atY = !call.getArgs().get("y").isNull();
	if (atX != atY || ((atX || atY) && !left))
	{
		call.fail("x and y go together, with left: the point a drag of the left button starts at");
		return;
	}
	if (atX)
	{
		int x = 0, y = 0;
		if (!viewPoint(ctrl, call, x, y))
			return;
		const qreal ratio = view->devicePixelRatioF();
		centre = QPoint(qRound(x / ratio), qRound(y / ratio));
	}
	if (left && modifiers != Qt::NoModifier)
	{
		call.fail("left takes neither fast nor one_axis: a left drag pans from empty space without modifiers (the modified ones select)");
		return;
	}
	{
		CEditorCtrl::CInjectScope scope(ctrl);
		sendDrag(view, centre, centre + delta, left ? Qt::LeftButton : Qt::MiddleButton, modifiers);
	}
	call.reply(cameraJson(ctrl));
}

void methodZoom(CEditorCtrl &ctrl, CCtrlCall &call)
{
	if (!requireView(ctrl, call))
		return;
	CViewportWidget *view = viewport(ctrl);
	const int steps = (int)argInt(call, "steps", 1);
	if (steps == 0)
	{
		call.fail("steps is 0: give a positive count to step toward the target, a negative one away from it");
		return;
	}
	{
		CEditorCtrl::CInjectScope scope(ctrl);
		sendWheel(view, view->rect().center(), steps, Qt::NoModifier);
	}
	call.reply(cameraJson(ctrl));
}

/// A point of the view in its device pixels (those of view.screenshot), checked against its size
bool viewPoint(CEditorCtrl &ctrl, CCtrlCall &call, int &x, int &y)
{
	CViewportCore &core = viewport(ctrl)->core();
	x = (int)argInt(call, "x", 0);
	y = (int)argInt(call, "y", 0);
	if (x >= (int)core.width() || y >= (int)core.height())
	{
		call.fail(NLMISC::toString("(%d, %d) is outside the view of %ux%u device pixels", x, y, core.width(), core.height()));
		return false;
	}
	return true;
}

CJsonValue materialAt(CEditorCtrl &ctrl, TMaterialId id)
{
	CJsonValue r = CJsonValue::object();
	r.set("material", (uint64)id);
	IEditorDocument *active = ctrl.controller() ? ctrl.controller()->activeDocument() : nullptr;
	SMaterialEntry entry;
	if (id != 0 && active && active->materials()->entry(id, entry))
	{
		r.set("name", toJson(entry.Name));
		r.set("kind", toJson(SMaterialEntry::kindName(entry.Kind)));
	}
	return r;
}

void methodPick(CEditorCtrl &ctrl, CCtrlCall &call)
{
	if (!requireView(ctrl, call) || !ctrl.controller())
		return;
	int x = 0, y = 0;
	if (!viewPoint(ctrl, call, x, y))
		return;
	quint32 view = 0;
	uint index = 0;
	TMaterialId material = 0;
	const bool found = ctrl.controller()->scene()->pickPlace(x, y, view, index, material);
	CJsonValue r = materialAt(ctrl, material);
	// the node of what is drawn there (scene.nodes), as a click takes it: of a shape, of the helper of a light or of a
	// PACS primitive, of a zone
	IEditorScene *scene = ctrl.controller()->activeScene();
	const quint32 node = found && scene ? scene->nodeOfViewNode(view) : 0;
	r.set("node", node != 0 ? CJsonValue((uint32)node) : CJsonValue());
	// (a helper has no face)
	if (found && !CSceneBinding::isHelperNode(view))
		r.set("material_index", (uint32)index);
	call.reply(r);
}

void methodClick(CEditorCtrl &ctrl, CCtrlCall &call)
{
	if (!requireView(ctrl, call) || !ctrl.controller())
		return;
	int x = 0, y = 0;
	if (!viewPoint(ctrl, call, x, y))
		return;
	CViewportWidget *view = viewport(ctrl);
	const qreal ratio = view->devicePixelRatioF();
	const QPoint at(qRound(x / ratio), qRound(y / ratio));
	{
		// a left click selects the material under it, as in the window
		CEditorCtrl::CInjectScope scope(ctrl);
		sendClick(view, at, Qt::LeftButton, Qt::NoModifier, false);
	}
	CJsonValue r = materialAt(ctrl, ctrl.controller()->editedMaterial());
	r.set("selected", (uint64)ctrl.controller()->editedMaterial());
	call.reply(r);
}

/// The panoply colors of the view, as the Panoply drop-down shows them.
CJsonValue panoplyJson(CEditorCtrl &ctrl)
{
	CJsonValue r = CJsonValue::object();
	CSessionController *controller = ctrl.controller();
	if (!controller)
		return r;
	const CPanoplyView *panoply = controller->panoply();
	r.set("available", panoply->available());
	if (!panoply->available())
		r.set("reason", windowJson(ctrl, panoply->unavailableReason()));
	r.set("enabled", panoply->enabled());
	r.set("variant", windowJson(ctrl, panoply->variantText()));
	CJsonValue colorSlots = CJsonValue::array();
	for (const CPanoplyView::SSlot &slot : panoply->colorSlots())
	{
		CJsonValue colors = CJsonValue::array();
		for (const std::string &color : slot.Colors)
			colors.push(CJsonValue(color));
		colorSlots.push(CJsonValue::object().set("mask", CJsonValue(slot.Mask)).set("title", windowJson(ctrl, slot.Title)).set("colors", colors).set("chosen", CJsonValue(slot.Chosen)));
	}
	r.set("slots", colorSlots);
	// the colors as chosen and kept by the settings, masks the scene does not have included
	CJsonValue kept = CJsonValue::object();
	for (NLMTLDOC::TPanoplyChoice::const_iterator it = panoply->colors().begin(); it != panoply->colors().end(); ++it)
		kept.set(it->first, CJsonValue(it->second));
	r.set("colors", kept);
	// the panoply settings whose folders cannot be told
	CJsonValue unknown = CJsonValue::array();
	for (const QString &line : panoply->unknownSettings())
		unknown.push(windowJson(ctrl, line));
	r.set("unknown_settings", unknown);
	r.set("calculating", (sint32)panoply->calculating());
	r.set("failed", (sint32)panoply->failed());
	r.set("cache_bytes", (sint64)panoply->cacheBytes());
	r.set("cache_limit_bytes", (sint64)CPanoplyView::CacheBytes);
	r.set("text", windowJson(ctrl, panoply->stateText()));
	CJsonValue textures = CJsonValue::array();
	static const char *s_States[] = { "source", "calculating", "shown", "failed" };
	for (const CPanoplyView::STexture &texture : panoply->textures())
	{
		CJsonValue t = CJsonValue::object();
		t.set("file", windowJson(ctrl, relativeToGraphics(ctrl, texture.File)));
		if (!texture.Panoply.isEmpty())
			t.set("panoply", windowJson(ctrl, texture.Panoply));
		t.set("masks", windowJson(ctrl, texture.Masks));
		if (!texture.Variant.isEmpty())
			t.set("variant_file", windowJson(ctrl, texture.Variant));
		t.set("state", s_States[texture.State]);
		if (!texture.Reason.isEmpty())
			t.set("reason", windowJson(ctrl, texture.Reason));
		if (!texture.Note.isEmpty())
			t.set("note", windowJson(ctrl, texture.Note));
		textures.push(t);
	}
	r.set("textures", textures);
	return r;
}

CJsonValue stateJson(CEditorCtrl &ctrl)
{
	CMainWindow *window = ctrl.window();
	const SViewportOptions &options = window->viewportOptions();
	CJsonValue r = CJsonValue::object();
	r.set("background", colourJson(options.Background));
	r.set("lighting", lightingJson(ctrl));
	r.set("texture_set", (sint32)window->textureSetCombo()->currentIndex());
	r.set("texture_set_shown", (sint32)window->textureSetCombo()->currentIndex() + 1);
	r.set("panoply", panoplyJson(ctrl));
	r.set("highlight", window->highlightAction()->isChecked());
	r.set("grid", options.Grid);
	// the display switches and the selection outline (view.display has the details)
	r.set("surface", toJson(QString::fromLatin1(surfaceModeName(options.Surface))));
	r.set("textures", toJson(QString::fromLatin1(textureModeName(options.Textures))));
	r.set("outline", options.Outline);
	r.set("lod", toJson(QString::fromStdString(lodText(options.Lod))));
	r.set("outlined_in_last_frame", (uint32)window->viewport()->core().outlinedInLastFrame());
	r.set("show", std::string(showPresetName(options.Shown)));
	r.set("shown", toJson(QString::fromStdString(showMaskText(options.Shown))));
	// the selection of nodes of the shown model and its current material (scene.select)
	if (CSessionController *controller = ctrl.controller())
	{
		NLMTLDOC::CDocument *model = controller->activeDocument() ? docOf(ctrl, controller->activeDocument()) : nullptr;
		if (model)
		{
			CJsonValue nodes = CJsonValue::array();
			for (NLMTLDOC::TSceneNodeId id : model->selectedNodes())
				nodes.push(CJsonValue((uint32)id));
			CJsonValue selection = CJsonValue::object();
			selection.set("nodes", nodes);
			selection.set("current_material", (uint64)model->currentMaterial());
			selection.set("flashing", controller->scene()->isFlashingNodes());
			r.set("selection", selection);
			// the landscape zones of the patch nodes: drawn with the tile bank, or without one (the reason)
			if (!model->zones().empty())
			{
				CJsonValue landscape = CJsonValue::object();
				landscape.set("tile_bank", model->zoneBank() != nullptr);
				if (!model->zoneBankProblem().isEmpty())
					landscape.set("problem", windowJson(ctrl, model->zoneBankProblem()));
				CJsonValue zones = CJsonValue::array();
				for (size_t z = 0; z < model->zones().size(); ++z)
				{
					const NLMTLDOC::SDocZone &zone = model->zones()[z];
					CJsonValue entry = CJsonValue::object();
					entry.set("node", (uint32)zone.SceneNode);
					entry.set("name", toJson(zone.Name));
					entry.set("patches", (uint32)zone.Patches.size());
					entry.set("exported", zone.Exported);
					entry.set("shown", !zone.Patches.empty() && controller->scene()->isNodeVisible(ZoneViewNodeBase + (quint32)z));
					zones.push(entry);
				}
				landscape.set("zones", zones);
				// the lumels of the lightmap preview (the zone lighter)
				const CZoneLightPreview::SStatus &lit = controller->zoneLighting()->status();
				CJsonValue lighting = CJsonValue::object();
				lighting.set("state", toJson(lit.State));
				lighting.set("zones_done", (uint32)lit.Done);
				lighting.set("zones_total", (uint32)lit.Total);
				lighting.set("casters", (uint32)lit.Casters);
				lighting.set("seconds", lit.Seconds);
				lighting.set("failures", windowJson(ctrl, lit.Failures));
				lighting.set("text", windowJson(ctrl, lit.Text));
				landscape.set("lighting", lighting);
				r.set("landscape", landscape);
			}
		}
	}
	CJsonValue animation = CJsonValue::object();
	animation.set("available", window->playAction()->isEnabled());
	animation.set("playing", window->playAction()->isChecked());
	// View > While Playing: a member for each check
	for (const QAction *check : window->whilePlayingActions())
		animation.set(toUtf8(check->data().toString()), check->isChecked());
	// the kinds of animation of the scene that move now, with the real time
	animation.set("moving", animateKindsJson(window->viewport()->core().animateFlags()));
	animation.set("time", 0.0);
	if (CSessionController *controller = ctrl.controller())
	{
		double begin = 0.0, end = 0.0;
		if (controller->scene()->animationRange(begin, end))
		{
			CJsonValue range = CJsonValue::array();
			range.push(CJsonValue(begin));
			range.push(CJsonValue(end));
			animation.set("range_seconds", range);
		}
		animation.set("time", controller->scene()->animationTime());
	}
	r.set("animation", animation);
	r.set("camera", cameraJson(ctrl));
	return r;
}

/// A colour argument [r, g, b] of whole numbers 0 to 255; false with the error
bool colourArg(const CJsonValue &value, const std::string &what, NLMISC::CRGBA &colour, std::string &error)
{
	if (!value.isArray() || value.size() != 3)
	{
		error = what + " must be a color [r, g, b] of whole numbers 0 to 255";
		return false;
	}
	for (uint c = 0; c < 3; ++c)
	{
		const double channel = value.at(c).getNumber(-1.0);
		if (!value.at(c).isNumber() || channel < 0.0 || channel > 255.0 || channel != std::floor(channel))
		{
			error = what + " must be a color [r, g, b] of whole numbers 0 to 255";
			return false;
		}
	}
	colour = colourOf(value);
	return true;
}

bool numberArg(const CJsonValue &value, const std::string &what, double minimum, double maximum, float &number, std::string &error)
{
	if (!value.isNumber() || value.getNumber() < minimum || value.getNumber() > maximum)
	{
		error = NLMISC::toString("%s must be a number from %g to %g", what.c_str(), minimum, maximum);
		return false;
	}
	number = (float)value.getNumber();
	return true;
}

/// One entry of "lights" applied to the lighting; false with the error (nothing of the call is applied then)
bool applyLightChange(SLighting &lighting, const CJsonValue &change, uint index, std::string &error)
{
	const std::string where = NLMISC::toString("lights[%u]", index);
	if (!change.isObject() || !change.get("id").isString())
	{
		error = where + " must be an object with the id of a light (view.state lists them)";
		return false;
	}
	const std::string id = change.get("id").getString();
	SLight *light = lighting.find(id);
	if (!light)
	{
		std::string known;
		for (const SLight &candidate : lighting.Lights)
			known += (known.empty() ? "" : ", ") + candidate.Id;
		error = where + ": there is no light '" + id + "'; the lights are " + known;
		return false;
	}
	const std::string name = where + " (" + id + ")";
	for (const CJsonValue::TMember &member : change.members())
	{
		const std::string &key = member.first;
		const CJsonValue &value = member.second;
		// a null member is not given
		if (key == "id" || value.isNull())
			continue;
		if (key == "enabled")
		{
			if (!value.isBool())
			{
				error = name + ".enabled must be true or false";
				return false;
			}
			if (value.getBool() && !light->Decoded)
			{
				error = name + " is not read by the lighting of the view and cannot be switched on: " + light->Note;
				return false;
			}
			light->Enabled = value.getBool();
		}
		else if (key == "diffuse" || key == "ambient" || key == "specular")
		{
			NLMISC::CRGBA colour;
			if (!colourArg(value, name + "." + key, colour, error))
				return false;
			(key == "diffuse" ? light->Diffuse : (key == "ambient" ? light->Ambient : light->Specular)) = colour;
		}
		else if (key == "attenuation")
		{
			if (!light->AtCamera)
			{
				error = name + ": only the View camera light takes attenuation radii here (the others keep theirs: the file's, or none)";
				return false;
			}
			if (!value.isArray() || value.size() != 2 || !value.at(0).isNumber() || !value.at(1).isNumber())
			{
				error = name + ".attenuation must be [begin, end] in metres";
				return false;
			}
			float radii[2] = { 0.f, 0.f };
			for (uint r = 0; r < 2; ++r)
			{
				if (!numberArg(value.at(r), name + ".attenuation[" + NLMISC::toString(r) + "]", 0.0, MaxCameraLightRadius, radii[r], error))
					return false;
			}
			if (radii[1] < radii[0])
			{
				error = name + ".attenuation: the end radius is smaller than the begin radius";
				return false;
			}
			light->AttenuationBegin = radii[0];
			light->AttenuationEnd = radii[1];
		}
		else if (key == "azimuth" || key == "elevation" || key == "distance")
		{
			if (light->AtCamera)
			{
				error = name + " is at the camera: it has no azimuth, elevation or distance";
				return false;
			}
			if (!light->builtin())
			{
				error = name + " is a light of the file: its place is the file's";
				return false;
			}
			if (key == "distance" && light->Kind == LightDirectional)
			{
				error = name + " is a directional light: it has no distance";
				return false;
			}
			const bool azimuth = key == "azimuth";
			const bool elevation = key == "elevation";
			float number = 0.f;
			if (!numberArg(value, name + "." + key, azimuth ? -360.0 : (elevation ? -90.0 : MinLightDistance), azimuth ? 360.0 : (elevation ? 90.0 : MaxLightDistance),
			        number, error))
				return false;
			(azimuth ? light->Azimuth : (elevation ? light->Elevation : light->Distance)) = number;
		}
		else
		{
			error = name + " has '" + key + "': a light takes id, enabled, diffuse, ambient, specular, azimuth, elevation, distance, attenuation";
			return false;
		}
	}
	return true;
}

void methodLighting(CEditorCtrl &ctrl, CCtrlCall &call)
{
	const CJsonValue &args = call.getArgs();
	CLightingController *controller = ctrl.window()->lighting();
	// everything is checked before anything is applied; null stands for an argument not given, as for
	// the schema
	SLighting next = controller->lighting();
	std::string error;
	if (args.get("reset").getBool(false))
		resetLighting(next);
	if (!args.get("preset").isNull())
	{
		TLightingPreset preset = PresetNeutralStudio;
		if (!lightingPresetFromName(args.get("preset").getString(std::string()), preset))
		{
			call.fail("preset must be one of neutral, day, dusk, night, flat");
			return;
		}
		applyLightingPreset(next, preset);
	}
	if (!args.get("ambient").isNull() && !colourArg(args.get("ambient"), "ambient", next.Ambient, error))
	{
		call.fail(error);
		return;
	}
	if (!args.get("lights_per_model").isNull())
		next.LightsPerModel = (uint)argInt(call, "lights_per_model", SLighting::GameLightsPerModel);
	if (!args.get("sets").isNull())
	{
		for (const CJsonValue::TMember &member : args.get("sets").members())
		{
			TLightSet set = LightSetView;
			if (!lightSetFromName(member.first, set) || !member.second.isBool())
			{
				call.fail("sets takes view, scene and file, each true (all its lights on) or false (all off)");
				return;
			}
			next.setSetEnabled(set, member.second.getBool());
		}
	}
	const CJsonValue &changes = args.get("lights");
	for (uint i = 0; i < changes.size(); ++i)
	{
		if (!applyLightChange(next, changes.at(i), i, error))
		{
			call.fail(error);
			return;
		}
	}
	if (!args.get("lightmaps").isNull())
		next.Lightmaps = args.get("lightmaps").getBool(false);
	if (!args.get("lightmap_settings").isNull() && !lightmapSettingsFromName(args.get("lightmap_settings").getString(std::string()), next.LightmapSettings))
	{
		call.fail("lightmap_settings must be one of project, fast");
		return;
	}
	// the layers of the shown model's lightmaps, as they are now
	CLightmapPreview *preview = controller->lightmapPreview();
	const CJsonValue &layerChanges = args.get("layers");
	std::vector<std::string> layerIds;
	std::vector<int> layerEnabled;
	std::vector<std::pair<bool, NLMISC::CRGBA>> layerColours;
	if (layerChanges.size() > 0)
	{
		if (!preview || !next.Lightmaps)
		{
			call.fail("layers: the Lightmaps switch is off (lightmaps true turns it on; the layers come with the calculation)");
			return;
		}
		const std::vector<SLightmapLayerState> known = preview->layers();
		for (uint i = 0; i < layerChanges.size(); ++i)
		{
			const CJsonValue &change = layerChanges.at(i);
			const std::string where = NLMISC::toString("layers[%u]", i);
			if (!change.isObject() || !change.get("id").isString())
			{
				call.fail(where + " must be an object with the id of a layer (view.state lists them in lighting.lightmaps.layers)");
				return;
			}
			const std::string id = change.get("id").getString();
			std::string names;
			bool found = false;
			for (const SLightmapLayerState &layer : known)
			{
				names += (names.empty() ? "" : ", ") + layer.Id;
				found = found || layer.Id == id;
				if (layer.Id == id && layer.Editor && id == "scene")
				{
					call.fail(where + ": the Scene lights share one layer here, baked with their colors: switch or tint the Scene lights themselves "
					                  "(lights), which calculates it again");
					return;
				}
			}
			if (!found)
			{
				call.fail(where + ": there is no layer '" + id + "' now; the layers are " + (names.empty() ? std::string("none yet (wait for the state done)") : names));
				return;
			}
			int enabled = -1;
			std::pair<bool, NLMISC::CRGBA> colour(false, NLMISC::CRGBA::White);
			for (const CJsonValue::TMember &member : change.members())
			{
				if (member.first == "id" || member.second.isNull())
					continue;
				if (member.first == "enabled" && member.second.isBool())
					enabled = member.second.getBool() ? 1 : 0;
				else if (member.first == "color")
				{
					if (!colourArg(member.second, where + ".color", colour.second, error))
					{
						call.fail(error);
						return;
					}
					colour.first = true;
				}
				else
				{
					call.fail(where + " has '" + member.first + "': a layer takes id, enabled (true or false), color ([r, g, b] 0 to 255)");
					return;
				}
			}
			layerIds.push_back(id);
			layerEnabled.push_back(enabled);
			layerColours.push_back(colour);
		}
	}
	if (!args.get("background").isNull())
	{
		SViewportOptions options = ctrl.window()->viewportOptions();
		options.Background = colourOf(args.get("background"));
		// as View > Background Colour applies it: the view and the settings
		ctrl.window()->setViewportOptions(options);
	}
	// as the Lighting panel applies them: the view, the panel and the menu, the settings
	controller->setLighting(next);
	for (size_t i = 0; i < layerIds.size(); ++i)
	{
		const bool on = layerEnabled[i] == 1;
		QString refused;
		if (!preview->setLayer(layerIds[i], layerEnabled[i] >= 0 ? &on : nullptr, layerColours[i].first ? &layerColours[i].second : nullptr, refused))
		{
			failCall(ctrl, call, refused);
			return;
		}
	}
	call.reply(stateJson(ctrl));
}

void methodTextureSet(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QComboBox *combo = ctrl.window()->textureSetCombo();
	// the Texture set drop-down of the toolbar
	combo->setCurrentIndex((int)argInt(call, "index", 0));
	call.reply(stateJson(ctrl));
}

void methodPanoply(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CSessionController *controller = ctrl.controller();
	if (!controller)
	{
		call.fail("The window has no scene controller.");
		return;
	}
	const CPanoplyView *panoply = controller->panoply();
	const CJsonValue &enabled = call.getArgs().get("enabled");
	const CJsonValue &colors = call.getArgs().get("colors");
	// every argument is checked before anything is applied
	NLMTLDOC::TPanoplyChoice chosen;
	if (colors.isObject())
	{
		for (const auto &member : colors.members())
		{
			const CPanoplyView::SSlot *slot = nullptr;
			for (const CPanoplyView::SSlot &s : panoply->colorSlots())
				if (s.Mask == member.first)
					slot = &s;
			if (!slot)
			{
				std::string offered;
				for (const CPanoplyView::SSlot &s : panoply->colorSlots())
					offered += (offered.empty() ? "" : ", ") + s.Mask;
				call.fail(panoply->available() ? "colors names the mask '" + member.first + "', which the textures of the scene do not have (they have " + offered + ")"
				                               : "colors names the mask '" + member.first + "': " + toUtf8(panoply->unavailableReason()));
				return;
			}
			if (!member.second.isString() || std::find(slot->Colors.begin(), slot->Colors.end(), member.second.getString()) == slot->Colors.end())
			{
				std::string offered;
				for (const std::string &c : slot->Colors)
					offered += (offered.empty() ? "" : ", ") + c;
				call.fail("the color of '" + member.first + "' must be one of " + offered);
				return;
			}
			chosen[member.first] = member.second.getString();
		}
	}
	const bool on = enabled.isBool() ? enabled.getBool() : (colors.isObject() && !chosen.empty() ? true : panoply->enabled());
	if (on && !panoply->available() && (enabled.isBool() || !chosen.empty()))
	{
		failCall(ctrl, call, panoply->unavailableReason());
		return;
	}
	// the Panoply drop-down of the toolbar: kept by the settings as there
	controller->choosePanoply(on, chosen);
	call.reply(panoplyJson(ctrl));
}

void methodAnimation(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QAction *play = ctrl.window()->playAction();
	// the checks of View > While Playing, by their names
	for (QAction *check : ctrl.window()->whilePlayingActions())
	{
		const CJsonValue &on = call.getArgs().get(toUtf8(check->data().toString()));
		if (on.isBool())
			check->setChecked(on.getBool());
	}
	const CJsonValue &playing = call.getArgs().get("play");
	if (playing.isBool())
	{
		if (playing.getBool() && !play->isEnabled())
		{
			failCall(ctrl, call, play->toolTip());
			return;
		}
		// View > Play Animation
		play->setChecked(playing.getBool());
	}
	if (call.getArgs().has("time"))
	{
		if (play->isChecked())
		{
			call.fail("the animation plays: stop it first (play false) to evaluate it at a time");
			return;
		}
		if (!ctrl.controller() || !ctrl.controller()->scene()->hasAnimation())
		{
			call.fail("the shown model has no animation");
			return;
		}
		ctrl.controller()->scene()->evaluateAnimation(argNumber(call, "time", 0.0));
	}
	call.reply(stateJson(ctrl));
}

void methodHighlight(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QAction *highlight = ctrl.window()->highlightAction();
	if (call.getArgs().get("enabled").isBool())
		highlight->setChecked(call.getArgs().get("enabled").getBool());
	if (!call.getArgs().get("flash").isNull())
	{
		if (!ctrl.controller() || !ctrl.controller()->activeDocument())
		{
			call.fail("no scene is open");
			return;
		}
		if (!highlight->isChecked())
		{
			call.fail("the highlight is off (View > Highlight Selection): turn it on first");
			return;
		}
		const TMaterialId id = (TMaterialId)argInt(call, "flash", 0);
		SMaterialEntry entry;
		if (!ctrl.controller()->activeDocument()->materials()->entry(id, entry))
		{
			call.fail(NLMISC::toString("the shown model has no material %u", (uint)id));
			return;
		}
		ctrl.controller()->scene()->flash(id);
	}
	call.reply(stateJson(ctrl));
}

/// How the camera is turned, as the navigation cube tells it
CJsonValue orientationJson(CEditorCtrl &ctrl)
{
	CViewportWidget *view = viewport(ctrl);
	NL3D::CNavMouseListener &navigation = view->core().navigation();
	const NLMISC::CMatrix &camera = navigation.getViewMatrix();
	const double degrees = 180.0 / 3.14159265358979;
	float angle = 0.f;
	const SCubeView nearest = NavCube::nearestView(camera, angle);
	// turned as a view of the cube, within a quarter of a degree (the top and bottom views with their up included)
	const bool atView = NavCube::angleToView(camera, nearest) < (float)(0.25 / degrees);
	const SCubeOrientation orientation = NavCube::orientationOf(camera);
	CJsonValue r = CJsonValue::object();
	r.set("view", atView ? CJsonValue(NavCube::viewName(nearest)) : CJsonValue());
	r.set("nearest", NavCube::viewName(nearest));
	r.set("nearest_degrees", rounded((float)(angle * degrees)));
	r.set("heading_degrees", rounded((float)(orientation.Heading * degrees)));
	r.set("pitch_degrees", rounded((float)(orientation.Pitch * degrees)));
	r.set("roll_degrees", rounded((float)(orientation.Roll * degrees)));
	r.set("direction", vectorJson(camera.getJ()));
	r.set("up", vectorJson(camera.getK()));
	r.set("target", vectorJson(navigation.target()));
	r.set("target_distance", QString::number(navigation.targetDistance(), 'g', 7).toDouble());
	CNavCubeControl &cube = view->navigationCube();
	cube.updateLayout();
	CJsonValue c = CJsonValue::object();
	c.set("shown", cube.shown());
	// the view is large enough for it: its box and the home button in it, in device pixels of the view
	const CNavCubeLayout &layout = cube.layout();
	c.set("drawn", cube.shown() && layout.shown());
	if (cube.shown() && layout.shown())
	{
		CJsonValue box = CJsonValue::array();
		box.push(CJsonValue((sint32)layout.left()));
		box.push(CJsonValue((sint32)layout.top()));
		box.push(CJsonValue((sint32)layout.size()));
		c.set("box", box);
		CJsonValue home = CJsonValue::array();
		home.push(CJsonValue(rounded(layout.homeCentre().x)));
		home.push(CJsonValue(rounded(layout.homeCentre().y)));
		home.push(CJsonValue(rounded(layout.homeRadius())));
		c.set("home", home);
	}
	c.set("turning", cube.turning());
	r.set("navigation_cube", c);
	// the axes have a switch and a least view of their own
	CJsonValue a = CJsonValue::object();
	a.set("shown", cube.axesShown());
	a.set("drawn", cube.axesShown() && layout.axesShown());
	if (cube.axesShown() && layout.axesShown())
	{
		CJsonValue box = CJsonValue::array();
		box.push(CJsonValue((sint32)layout.axesLeft()));
		box.push(CJsonValue((sint32)layout.axesTop()));
		box.push(CJsonValue((sint32)layout.axesSize()));
		a.set("box", box);
	}
	r.set("axes", a);
	return r;
}

void methodTurnTo(CEditorCtrl &ctrl, CCtrlCall &call)
{
	if (!requireView(ctrl, call))
		return;
	const std::string name = toUtf8(argText(call, "view"));
	CNavCubeControl &cube = viewport(ctrl)->navigationCube();
	if (name == "home")
	{
		cube.turnHome(false);
	}
	else
	{
		SCubeView view;
		if (!NavCube::viewFromName(name, view))
		{
			call.fail("view must be home, a face (front, back, left, right, top, bottom), or faces of different axes joined with '-' for an edge or a "
			          "corner (top-front, front-left, top-front-right): '"
			    + name + "' is none of them");
			return;
		}
		cube.turnTo(view, false);
	}
	call.reply(orientationJson(ctrl));
}

CSchema pointArgs()
{
	return CSchema()
	    .integer("x", "The column, in device pixels of the view (as in view.screenshot), from the left.", 0, 16384, true)
	    .integer("y", "The row, in device pixels of the view, from the top.", 0, 16384, true);
}

} // namespace

void registerViewMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	addMethod(ctrl, "view.screenshot",
	    "A frame of the 3D view drawn by its driver and read back, at the size of the view in device pixels, or at width x height (with --offscreen, where the view "
	    "draws into a window that is never shown; the view keeps its size). Picture pixels times scale are pixels of the frame.",
	    imageArgs().integer("width", "The width of the frame, 16 to 4096.", 16, 4096).integer("height", "The height of the frame, 16 to 4096.", 16, 4096),
	    MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodScreenshot(*c, call); });
	addMethod(ctrl, "view.state",
	    "The view: background (colors [r, g, b] 0 to 255), the lighting (ambient, lights per model, the matching preset or custom, the state of each set, the sun, "
	    "the light the Lights tab marks as the one that would reach lightmapped surfaces with the engine's rule and, for one that is no point light, why it "
	    "reaches none as it is (lightmaps: light, rule, note), and every light: id, set, name, "
	    "kind, switch, role in the NeL scene, colors, place, attenuation, the models it lit in the last frame), the texture set (texture_set: the engine's index "
	    "from 0; texture_set_shown: as the toolbar shows it, from 1), the highlight of the selection, "
	    "the animation (available, playing, a member for each check of View > While Playing by its name (water), moving: the kinds of animation of the scene that move now with the real "
	    "time, of flares, shadow_fades, particles, water, wind, auto_animations, lightmaps, trails; its range and the time of the animations in seconds) and "
	    "the camera.",
	    CSchema(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { call.reply(stateJson(*c)); });
	addMethod(ctrl, "view.camera",
	    "The camera: position, direction, up, the target the navigation orbits and its distance, the projection, the size of the view, and the box of the scene.",
	    CSchema(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { call.reply(cameraJson(*c)); });
	addMethod(ctrl, "view.set_camera",
	    "Places the camera at a position looking at a target (the world's up stays up), a step of the view history as a drag makes one; the target is the one the "
	    "navigation orbits from then on.",
	    CSchema()
	        .numbers("position", "Where the camera is, [x, y, z] in metres.", 3, 3, -1.0e6, 1.0e6, true)
	        .numbers("target", "What it looks at, [x, y, z] in metres.", 3, 3, -1.0e6, 1.0e6, true),
	    0, [c](CCtrlCall &call) { methodSetCamera(*c, call); });
	addMethod(ctrl, "view.frame",
	    "Frames the whole model, as View > Frame All, keeping the direction of the view; selection: true frames the selected nodes, as View > Frame "
	    "Selection (F in the view), refused with the reason when none is selected or they draw nothing. Z in the view frames the selected nodes, or the "
	    "whole model when none is selected.",
	    CSchema().boolean("selection", "Frame the selected nodes."), 0, [c](CCtrlCall &call) { methodFrame(*c, call); });
	addMethod(ctrl, "view.history", "Steps through the view history, as Shift+Z (previous) and Shift+Y (next) in the view.",
	    CSchema().choice("step", "previous|next", "Which way.", true), 0, [c](CCtrlCall &call) { methodHistory(*c, call); });
	addMethod(ctrl, "view.turn_to",
	    "Turns the view to a view of the navigation cube, as a click on the cube or View > Orientation does but at once: a face (front: the camera on the -Y "
	    "side looking along +Y; back, left, right, top, bottom), an edge or a corner between faces (top-front, front-left, top-front-right; the faces in any "
	    "order), keeping the target the navigation orbits and its distance; home turns to the first view of a scene, the whole scene from above the "
	    "front left. A step of the view history. Answers with view.orientation.",
	    CSchema().str("view", "home, a face, or faces joined with '-'.", true, 64), 0, [c](CCtrlCall &call) { methodTurnTo(*c, call); });
	addMethod(ctrl, "view.orientation",
	    "How the camera is turned, as the navigation cube shows it: the view of the cube it is turned as (null between views; the top view has +Y up on "
	    "the screen, the bottom view -Y), the nearest view and the angle to it, the heading of the line of sight (degrees counterclockwise from +X), "
	    "its pitch (negative looking down) and roll, direction, up, the target and its distance; navigation_cube: shown (View > Navigation Cube), drawn "
	    "(the view is large enough for it) with its box [left, top, size] at the top right of the view and the home button in it [centre x, centre y, "
	    "radius], in device pixels of the view, and whether a turn is under way; axes: shown (View > Axes), drawn (the view is large enough for them) with "
	    "their box [left, top, size] at the bottom left. Neither is in the pictures of view.screenshot.",
	    CSchema(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { call.reply(orientationJson(*c)); });
	addMethod(ctrl, "view.orbit",
	    "Orbits the camera as Alt and a drag of the middle button in the view do, by a drag of dx, dy pixels from its centre; answers with the camera after.",
	    CSchema().integer("dx", "Pixels to the right.", -4000, 4000).integer("dy", "Pixels down.", -4000, 4000), 0,
	    [c](CCtrlCall &call) { methodNavigate(*c, call, Qt::AltModifier, false); });
	addMethod(ctrl, "view.pan",
	    "Pans the camera as a drag of the middle button in the view does (fast: with Ctrl; one_axis: with Shift, along one axis), by dx, dy pixels; "
	    "left: a drag of the left button instead, from x, y (device pixels; the centre by default), which pans when it starts on empty space and "
	    "otherwise selects the node it starts on without panning, as in the window.",
	    CSchema()
	        .integer("dx", "Pixels to the right.", -4000, 4000)
	        .integer("dy", "Pixels down.", -4000, 4000)
	        .boolean("fast", "With Ctrl: a faster pan.")
	        .boolean("one_axis", "With Shift: along one axis.")
	        .boolean("left", "A drag of the left button, from empty space.")
	        .integer("x", "With left: the column it starts at, from the left.", 0, 65535)
	        .integer("y", "With left: the row it starts at, from the top.", 0, 65535),
	    0, [c](CCtrlCall &call) { methodNavigate(*c, call, Qt::NoModifier, false); });
	addMethod(ctrl, "view.dolly", "Moves the camera toward its target or away, as Ctrl+Alt and a drag of the middle button do, by a drag of dy pixels.",
	    CSchema().integer("dy", "Pixels of the drag, down moves away.", -4000, 4000, true), 0,
	    [c](CCtrlCall &call) { methodNavigate(*c, call, Qt::ControlModifier | Qt::AltModifier, true); });
	addMethod(ctrl, "view.zoom", "Steps toward the view target (positive) or away, one notch of the wheel per step, as the wheel in the view.",
	    CSchema().integer("steps", "Notches, -50 to 50.", -50, 50, true), 0, [c](CCtrlCall &call) { methodZoom(*c, call); });
	addMethod(ctrl, "view.pick",
	    "The material drawn at a point of the view (0 for the background, and for the helper of a light or of a PACS primitive), with the node "
	    "and the material index there, without selecting it.",
	    pointArgs(),
	    MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodPick(*c, call); });
	addMethod(ctrl, "view.click", "A left click at a point of the view, as in the window: it selects the material under it for the Material panel.", pointArgs(), 0,
	    [c](CCtrlCall &call) { methodClick(*c, call); });
	addMethod(ctrl, "view.lighting",
	    "Sets the background and the lighting of the view as View > Background Color and the Lights tab do (the settings keep the built-in lights, the "
	    "Lightmaps switch and its settings; the lights of the file are on whenever a model opens), in this order: reset, preset, ambient, lights_per_model, sets, "
	    "lights, lightmaps, lightmap_settings, layers. Everything is checked first: a refused argument applies nothing. Answers with view.state, whose "
	    "lighting.lightmaps has the light that "
	    "reaches lightmapped surfaces (the panel's LM marker) and the engine's rule, the switch and whether it has something to light (available: a lightmap receiver, or landscape zones with their tile bank; unavailable says what each misses), "
	    "the settings (project or fast) and the options of the calculation (options: the setting, whether they are the project's with the project, its "
	    "process.py and the other projects that export the folder, shadows, lumel_size, oversampling, lighting_limit, export_lighting, and not_from_project: why "
	    "the project's were asked for and the fast ones are used, with the remedy), the state of the calculation of the shapes' lightmaps (off, no_model, unavailable with "
	    "the reason, waiting, collecting, preparing, calculating with receivers done and total, done, failed with the reason), the layer rule, the "
	    "layers (id, name, group, animated light, lights, on or off, color, the factor drawn now) and the receivers shown; every light has its lightmap_use "
	    "(baked into a layer, baking, dynamic, reaches_lightmaps, not_used, no_room, off). The event lightmaps_finished tells the end of a calculation.",
	    CSchema()
	        .numbers("background", "The background color [r, g, b], 0 to 255.", 3, 3, 0, 255)
	        .boolean("reset", "Reset Lighting first: the built-in lights in their places with Neutral Studio, the ambient, 3 lights per model; the lights of the file on.")
	        .choice("preset", "neutral|day|dusk|night|flat", "Sets the switches and colors of the built-in lights and the ambient together.")
	        .numbers("ambient", "The ambient of the scene [r, g, b], 0 to 255.", 3, 3, 0, 255)
	        .integer("lights_per_model", "The point lights NeL gives one model (the game keeps 3), 1 to 6.", 1, 6)
	        .object("sets", "Every light of sets on or off: {\"view\": true, \"scene\": false, \"file\": true}.")
	        .list("lights",
	            "Changes of single lights: objects with the id of a light (view.key, view.fill, view.camera, scene.sun, scene.fill, scene.back, file.<n>) and any of "
	            "enabled, diffuse, ambient, specular ([r, g, b] 0 to 255), for the built-in lights azimuth (-360 to 360), elevation (-90 to 90) in degrees and, for "
	            "their point lights, distance (0.5 to 10 scene radii); for view.camera, the point light at the camera that reaches lightmapped surfaces, "
	            "attenuation [begin, end] (0 to 1000 m).",
	            256)
	        .boolean("lightmaps", "The Lightmaps switch: LightMap materials with their lightmaps, calculated in the background (false: their Normal stand-ins).")
	        .choice("lightmap_settings", "project|fast",
	            "The settings of the lightmaps: project, as the project that exports the file builds them (the ShapeExportOpt* options of its process.py: "
	            "shadows, lumel size, oversampling, lighting limit); fast, the lightmapper's defaults (shadows, lumels of 0.25 m, no oversampling, lighting "
	            "limit 0). Other options calculate every receiver again.")
	        .list("layers",
	            "Switches and colors of the layers of the shown model's lightmaps as they are now: objects with the id of a layer (lighting.lightmaps.layers) "
	            "and enabled (true or false) and/or color ([r, g, b] 0 to 255); a Scene light's layer is its light (its check and diffuse color). None of them "
	            "calculates the lightmaps again.",
	            64),
	    0, [c](CCtrlCall &call) { methodLighting(*c, call); });
	addMethod(ctrl, "view.texture_set", "Chooses the texture set the multi bitmap textures show (the season of vegetation), as the Texture set drop-down of the toolbar. "
	                                    "index is the engine's set index, from 0; the drop-down and the IDs of the Additional bitmaps rollout count from 1 (index 0 is set 1, "
	                                    "the file of ID 1).",
	    CSchema().integer("index", "The engine's set index, 0 to 7 (the toolbar shows it as 1 to 8).", 0, 7, true), 0, [c](CCtrlCall &call) { methodTextureSet(*c, call); });
	addMethod(ctrl, "view.panoply",
	    "The panoply colors of the view, as the Panoply drop-down of the toolbar: the character textures in a color variant as the build's panoply makes it "
	    "(the panoply settings of the project's build workspace), calculated in the background. enabled turns them on or off; colors chooses a color per "
	    "mask of the scene ({\"skin\": \"FY\", \"user\": \"U3\"}; a mask not named keeps its color). Answers with the state (view.state's panoply): "
	    "whether the scene offers colors and why not, the slots with their colors and the one shown, the variant, the textures with the panoply that takes "
	    "each, their masks, the file the panoply writes for the colors and their state (source, calculating, shown, failed with the reason). The event "
	    "panoply_finished tells when the textures of the scene are calculated; panoply_changed when what is offered or chosen changes.",
	    CSchema()
	        .boolean("enabled", "The colors on (true) or off (false); without it, on when colors are given.")
	        .object("colors", "Per mask of the scene (view.state panoply.slots[].mask), one of its colors."),
	    0, [c](CCtrlCall &call) { methodPanoply(*c, call); });
	// a switch for each check of View > While Playing, by its name
	CSchema animationSchema = CSchema().boolean("play", "Play (true) or stop (false).").number("time", "The time to show, in seconds.", -1.0e6, 1.0e6);
	for (const SPlayedKind &row : CSceneBinding::playedKindTable())
	{
		const std::string description = std::string("View > While Playing > ") + toUtf8(QString::fromUtf8(row.Text).remove('&')) + " on or off.";
		animationSchema.boolean(row.Name, description.c_str());
	}
	addMethod(ctrl, "view.animation",
	    "Plays or stops the default animations of the scene and what moves by itself in it as View > Play Animation (refused with the reason when it has "
	    "nothing to move), or evaluates the animations at a time in seconds while they do not play; the name of a check of View > While Playing (water) "
	    "turns it on or off. The scene moves with the real time: its flares, the fades of its shadows and its particle systems always, what else moves "
	    "by itself (water, wind, animated lightmaps, trails) while the animation plays, each kind with a check when its check is on; view.state says which "
	    "(animation.moving). The event animation_changed tells a change of Play or of a check.",
	    animationSchema, 0, [c](CCtrlCall &call) { methodAnimation(*c, call); });
	addMethod(ctrl, "view.highlight", "Turns View > Highlight Selection on or off, and flashes a material of the shown model as a selection does.",
	    CSchema().boolean("enabled", "The highlight on or off.").integer("flash", "A material id to flash now.", 1, 4294967295.0), 0,
	    [c](CCtrlCall &call) { methodHighlight(*c, call); });
}

} // namespace NLMTLCTRL
