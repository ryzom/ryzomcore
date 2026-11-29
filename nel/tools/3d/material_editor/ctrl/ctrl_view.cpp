/**
 * \file ctrl_view.cpp
 * \brief The view methods of the control endpoint: frames of the 3D view, the camera and its
 * navigation through the view's own input, picking, the background, the lights, the texture set,
 * the animation and the highlight of the selection.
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

#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"

#include <nel/misc/matrix.h>
#include <nel/misc/vector.h>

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
		call.fail(toUtf8(view->problem().isEmpty() ? QString("the 3D view has no driver yet: wait for the state ready (app.info says why not)") : view->problem()));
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
		call.fail(toUtf8(error));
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
	// View > Frame All, as Z in the view
	ctrl.window()->frameAction()->trigger();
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

/// A drag of the middle button in the view with modifiers, as the navigation of the Zone Painter takes it
void methodNavigate(CEditorCtrl &ctrl, CCtrlCall &call, Qt::KeyboardModifiers modifiers, bool vertical)
{
	if (!requireView(ctrl, call))
		return;
	CViewportWidget *view = viewport(ctrl);
	const QPoint centre = view->rect().center();
	const QPoint delta(vertical ? 0 : (int)argInt(call, "dx", 0), (int)argInt(call, "dy", 0));
	if (call.getArgs().get("fast").getBool(false))
		modifiers |= Qt::ControlModifier;
	if (call.getArgs().get("one_axis").getBool(false))
		modifiers |= Qt::ShiftModifier;
	{
		CEditorCtrl::CInjectScope scope(ctrl);
		sendDrag(view, centre, centre + delta, Qt::MiddleButton, modifiers);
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
	call.reply(materialAt(ctrl, ctrl.controller()->scene()->pick(x, y)));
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

CJsonValue stateJson(CEditorCtrl &ctrl)
{
	CMainWindow *window = ctrl.window();
	const SViewportOptions &options = window->viewportOptions();
	CJsonValue r = CJsonValue::object();
	r.set("background", colourJson(options.Background));
	r.set("key_light", options.KeyLight);
	r.set("key_color", colourJson(options.KeyColor));
	r.set("ambient_color", colourJson(options.AmbientColor));
	r.set("light_azimuth", (double)options.LightAzimuth);
	r.set("light_elevation", (double)options.LightElevation);
	r.set("texture_set", (sint32)window->textureSetCombo()->currentIndex());
	r.set("highlight", window->highlightAction()->isChecked());
	CJsonValue animation = CJsonValue::object();
	animation.set("available", window->playAction()->isEnabled());
	animation.set("playing", window->playAction()->isChecked());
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
	}
	animation.set("time", window->viewport()->core().animationTime());
	r.set("animation", animation);
	r.set("camera", cameraJson(ctrl));
	return r;
}

void methodLighting(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SViewportOptions options = ctrl.window()->viewportOptions();
	const CJsonValue &args = call.getArgs();
	if (args.has("background"))
		options.Background = colourOf(args.get("background"));
	if (args.has("key_light"))
		options.KeyLight = args.get("key_light").getBool();
	if (args.has("key_color"))
		options.KeyColor = colourOf(args.get("key_color"));
	if (args.has("ambient_color"))
		options.AmbientColor = colourOf(args.get("ambient_color"));
	if (args.has("azimuth"))
		options.LightAzimuth = (float)args.get("azimuth").getNumber();
	if (args.has("elevation"))
		options.LightElevation = (float)args.get("elevation").getNumber();
	// as the menus of View apply them: the view, the menus and the settings
	ctrl.window()->setViewportOptions(options);
	call.reply(stateJson(ctrl));
}

void methodTextureSet(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QComboBox *combo = ctrl.window()->textureSetCombo();
	// the Texture set drop-down of the toolbar
	combo->setCurrentIndex((int)argInt(call, "index", 0));
	call.reply(stateJson(ctrl));
}

void methodAnimation(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QAction *play = ctrl.window()->playAction();
	const CJsonValue &playing = call.getArgs().get("play");
	if (playing.isBool())
	{
		if (playing.getBool() && !play->isEnabled())
		{
			call.fail(toUtf8(play->toolTip()));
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
			call.fail("no model is shown");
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
	    "The view: background, key light on or off with its colour and direction, ambient colour (colours [r, g, b] 0 to 255), the texture set, the highlight of "
	    "the selection, the animation (available, playing, its range and time in seconds) and the camera.",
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
	addMethod(ctrl, "view.frame", "Frames the whole model, as View > Frame All (Z in the view), keeping the direction of the view.", CSchema(), 0,
	    [c](CCtrlCall &call) { methodFrame(*c, call); });
	addMethod(ctrl, "view.history", "Steps through the view history, as Shift+Z (previous) and Shift+Y (next) in the view.",
	    CSchema().choice("step", "previous|next", "Which way.", true), 0, [c](CCtrlCall &call) { methodHistory(*c, call); });
	addMethod(ctrl, "view.orbit",
	    "Orbits the camera as Alt and a drag of the middle button in the view do, by a drag of dx, dy pixels from its centre; answers with the camera after.",
	    CSchema().integer("dx", "Pixels to the right.", -4000, 4000).integer("dy", "Pixels down.", -4000, 4000), 0,
	    [c](CCtrlCall &call) { methodNavigate(*c, call, Qt::AltModifier, false); });
	addMethod(ctrl, "view.pan",
	    "Pans the camera as a drag of the middle button in the view does (fast: with Ctrl; one_axis: with Shift, along one axis), by dx, dy pixels.",
	    CSchema()
	        .integer("dx", "Pixels to the right.", -4000, 4000)
	        .integer("dy", "Pixels down.", -4000, 4000)
	        .boolean("fast", "With Ctrl: a faster pan.")
	        .boolean("one_axis", "With Shift: along one axis."),
	    0, [c](CCtrlCall &call) { methodNavigate(*c, call, Qt::NoModifier, false); });
	addMethod(ctrl, "view.dolly", "Moves the camera toward its target or away, as Ctrl+Alt and a drag of the middle button do, by a drag of dy pixels.",
	    CSchema().integer("dy", "Pixels of the drag, down moves away.", -4000, 4000, true), 0,
	    [c](CCtrlCall &call) { methodNavigate(*c, call, Qt::ControlModifier | Qt::AltModifier, true); });
	addMethod(ctrl, "view.zoom", "Steps toward the view target (positive) or away, one notch of the wheel per step, as the wheel in the view.",
	    CSchema().integer("steps", "Notches, -50 to 50.", -50, 50, true), 0, [c](CCtrlCall &call) { methodZoom(*c, call); });
	addMethod(ctrl, "view.pick", "The material drawn at a point of the view (0 for the background), without selecting it.", pointArgs(),
	    MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodPick(*c, call); });
	addMethod(ctrl, "view.click", "A left click at a point of the view, as in the window: it selects the material under it for the Material panel.", pointArgs(), 0,
	    [c](CCtrlCall &call) { methodClick(*c, call); });
	addMethod(ctrl, "view.lighting",
	    "Sets the background and the lights of the view as View > Background Colour and Lighting do (the settings keep them): any of background, key_light, key_color, "
	    "ambient_color (colours [r, g, b] 0 to 255), azimuth (degrees from behind the camera toward its left) and elevation (degrees above the view direction).",
	    CSchema()
	        .numbers("background", "The background colour.", 3, 3, 0, 255)
	        .boolean("key_light", "The key light on or off.")
	        .numbers("key_color", "The colour of the key light.", 3, 3, 0, 255)
	        .numbers("ambient_color", "The ambient colour.", 3, 3, 0, 255)
	        .number("azimuth", "Degrees, -180 to 180.", -180, 180)
	        .number("elevation", "Degrees, -90 to 90.", -90, 90),
	    0, [c](CCtrlCall &call) { methodLighting(*c, call); });
	addMethod(ctrl, "view.texture_set", "Chooses the texture set the multi bitmap textures show (the season of vegetation), as the Texture set drop-down of the toolbar.",
	    CSchema().integer("index", "The set, 0 to 7.", 0, 7, true), 0, [c](CCtrlCall &call) { methodTextureSet(*c, call); });
	addMethod(ctrl, "view.animation",
	    "Plays or stops the default animations of the model as View > Play Animation (refused with the reason when it has none), or evaluates them at a time in "
	    "seconds while they do not play.",
	    CSchema().boolean("play", "Play (true) or stop (false).").number("time", "The time to show, in seconds.", -1.0e6, 1.0e6), 0,
	    [c](CCtrlCall &call) { methodAnimation(*c, call); });
	addMethod(ctrl, "view.highlight", "Turns View > Highlight Selection on or off, and flashes a material of the shown model as a selection does.",
	    CSchema().boolean("enabled", "The highlight on or off.").integer("flash", "A material id to flash now.", 1, 4294967295.0), 0,
	    [c](CCtrlCall &call) { methodHighlight(*c, call); });
}

} // namespace NLMTLCTRL
