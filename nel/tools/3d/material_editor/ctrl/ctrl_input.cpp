/**
 * \file ctrl_input.cpp
 * \brief See ctrl_input.h.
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
#include <QApplication>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScrollArea>
#include <QTimer>
#include <QWheelEvent>

#include "ctrl/ctrl_input.h"
#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "widgets/rollout.h"

#include <cstdlib>

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

void sendMouse(QWidget *widget, QEvent::Type type, const QPoint &pos, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
{
	QMouseEvent event(type, QPointF(pos), QPointF(widget->mapToGlobal(pos)), button, buttons, modifiers);
	QApplication::sendEvent(widget, &event);
}

void sendClick(QWidget *widget, const QPoint &pos, Qt::MouseButton button, Qt::KeyboardModifiers modifiers, bool doubleClick)
{
	QPointer<QWidget> guarded(widget);
	sendMouse(widget, QEvent::MouseButtonPress, pos, button, button, modifiers);
	if (!guarded)
		return;
	sendMouse(widget, QEvent::MouseButtonRelease, pos, button, Qt::NoButton, modifiers);
	if (doubleClick && guarded)
	{
		sendMouse(widget, QEvent::MouseButtonDblClick, pos, button, button, modifiers);
		if (guarded)
			sendMouse(widget, QEvent::MouseButtonRelease, pos, button, Qt::NoButton, modifiers);
	}
	if (button == Qt::RightButton && guarded)
	{
		// the context menu comes with the release of the right button, as on the windows platform
		QContextMenuEvent menu(QContextMenuEvent::Mouse, pos, widget->mapToGlobal(pos), modifiers);
		QApplication::sendEvent(widget, &menu);
	}
}

void sendKey(QWidget *widget, int key, Qt::KeyboardModifiers modifiers, const QString &text)
{
	QPointer<QWidget> guarded(widget);
	QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
	QApplication::sendEvent(widget, &press);
	if (!guarded)
		return;
	QKeyEvent release(QEvent::KeyRelease, key, modifiers, text);
	QApplication::sendEvent(widget, &release);
}

void sendWheel(QWidget *widget, const QPoint &pos, int steps, Qt::KeyboardModifiers modifiers)
{
	QPointer<QWidget> guarded(widget);
	const int notch = steps > 0 ? 120 : -120;
	for (int i = 0; i < std::abs(steps) && guarded; ++i)
	{
		QWheelEvent event(QPointF(pos), QPointF(widget->mapToGlobal(pos)), QPoint(), QPoint(0, notch), Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
		QApplication::sendEvent(widget, &event);
	}
}

void sendDrag(QWidget *widget, const QPoint &from, const QPoint &to, Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
{
	QPointer<QWidget> guarded(widget);
	sendMouse(widget, QEvent::MouseButtonPress, from, button, button, modifiers);
	const QPoint delta = to - from;
	// moves of a few pixels, as a hand gives them
	const int steps = qBound(1, qMax(std::abs(delta.x()), std::abs(delta.y())) / 4, 64);
	for (int i = 1; i <= steps && guarded; ++i)
	{
		const QPoint at = from + QPoint(delta.x() * i / steps, delta.y() * i / steps);
		sendMouse(widget, QEvent::MouseMove, at, Qt::NoButton, button, modifiers);
	}
	if (guarded)
		sendMouse(widget, QEvent::MouseButtonRelease, to, button, Qt::NoButton, modifiers);
}

bool reachPoint(QWidget *widget, const QPoint &pos, QWidget *&hit, QString &reason)
{
	hit = nullptr;
	const QString what = CEditorCtrl::describe(widget);
	if (!widget->isVisible())
	{
		for (QWidget *parent = widget; parent; parent = parent->parentWidget())
		{
			NLMTLUI::CRollout *rollout = qobject_cast<NLMTLUI::CRollout *>(parent);
			if (rollout && !rollout->isOpen() && rollout != widget)
			{
				reason = QString("%1 is in the closed rollout '%2': open it first (ui.rollout)").arg(what, rollout->title());
				return false;
			}
		}
		reason = what + " is not shown";
		return false;
	}
	if (!widget->isEnabled())
	{
		reason = what + " is disabled" + (widget->toolTip().isEmpty() ? QString() : ": " + widget->toolTip());
		return false;
	}
	QWidget *modal = QApplication::activeModalWidget();
	if (modal && widget->window() != modal)
	{
		reason = QString("the dialog %1 takes the input, and %2 is behind it: answer or close the dialog first").arg(CEditorCtrl::describe(modal), what);
		return false;
	}
	// a control of a scroll area comes into view as a user scrolls to it
	for (QWidget *parent = widget->parentWidget(); parent; parent = parent->parentWidget())
	{
		QScrollArea *area = qobject_cast<QScrollArea *>(parent);
		if (area && area->widget() && area->widget()->isAncestorOf(widget))
			area->ensureWidgetVisible(widget, 8, 8);
	}
	QWidget *top = widget->window();
	const QPoint at = widget->mapTo(top, pos);
	QWidget *child = top->childAt(at);
	if (!child)
		child = top;
	if (child != widget && !widget->isAncestorOf(child))
	{
		reason = QString("the point (%1, %2) of %3 is covered by %4").arg(pos.x()).arg(pos.y()).arg(what, CEditorCtrl::describe(child));
		return false;
	}
	hit = child;
	return true;
}

namespace {

int delayOf(const SInputJob &job)
{
	return job.Next < job.Delays.size() ? job.Delays[job.Next] : 0;
}

void runSteps(CEditorCtrl *ctrl, TInputJob job)
{
	if (job->Cancelled || job->Done)
		return;
	if (job->Next >= job->Steps.size())
	{
		if (job->Finish)
			job->Finish(*job);
		job->Done = true;
		return;
	}
	bool ok = false;
	job->Running = true;
	{
		CEditorCtrl::CInjectScope scope(*ctrl);
		ok = job->Steps[job->Next](*job);
	}
	job->Running = false;
	++job->Next;
	if (!ok)
	{
		if (job->Error.isEmpty())
			job->Error = "the input could not be delivered";
		job->Done = true;
		return;
	}
	QTimer::singleShot(delayOf(*job), ctrl, [ctrl, job]() { runSteps(ctrl, job); });
}

} // namespace

void startInput(CEditorCtrl &ctrl, CCtrlCall &call, const TInputJob &job)
{
	job->ModalBefore = QApplication::activeModalWidget();
	job->PopupBefore = QApplication::activePopupWidget();
	job->Timer.start();
	callState<TInputJob>(call) = job;
	CEditorCtrl *c = &ctrl;
	QTimer::singleShot(delayOf(*job), c, [c, job]() { runSteps(c, job); });
}

void pollInput(CEditorCtrl &ctrl, CCtrlCall &call)
{
	Q_UNUSED(ctrl);
	TInputJob job = callState<TInputJob>(call);
	if (!job)
	{
		call.fail("the input of the call is gone");
		return;
	}
	if (job->Done)
	{
		if (!job->Error.isEmpty())
			failCall(ctrl, call, job->Error);
		else
			call.reply(job->Result.isNull() ? CJsonValue::object() : job->Result);
		return;
	}
	if (job->Running)
	{
		// the step runs the loop of what it opened: the call answers with it, the step ends when it closes
		QWidget *modal = QApplication::activeModalWidget();
		QWidget *popup = QApplication::activePopupWidget();
		QWidget *opened = (modal && modal != job->ModalBefore) ? modal : ((popup && popup != job->PopupBefore) ? popup : nullptr);
		if (opened)
		{
			CJsonValue r = job->Result.isObject() ? job->Result : CJsonValue::object();
			r.set("delivered", true);
			r.set(opened == modal ? "dialog" : "popup", windowJson(ctrl, CEditorCtrl::describe(opened)));
			r.set("note", opened == modal ? "the input opened this dialog, which holds the input until it closes: answer it (ui.dialogs, ui.click, ui.texture_dialog_do)" : "the input opened this popup: choose an entry (ui.menu) or close it (ui.key Escape)");
			call.reply(r);
			return;
		}
	}
	if (job->Timer.elapsed() > 60000)
		call.fail("the input was not handled within 60 s: the window is held by something that opened no dialog");
}

void cancelInput(CCtrlCall &call)
{
	TInputJob job = callState<TInputJob>(call);
	if (job)
		job->Cancelled = true;
}

Qt::KeyboardModifiers argModifiers(const CCtrlCall &call)
{
	Qt::KeyboardModifiers modifiers = Qt::NoModifier;
	if (argBool(call, "ctrl", false))
		modifiers |= Qt::ControlModifier;
	if (argBool(call, "shift", false))
		modifiers |= Qt::ShiftModifier;
	if (argBool(call, "alt", false))
		modifiers |= Qt::AltModifier;
	return modifiers;
}

} // namespace NLMTLCTRL
