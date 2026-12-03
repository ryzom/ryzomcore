/**
 * \file ctrl_input.h
 * \brief Input of the control endpoint for the widgets of the editor: Qt events posted to the
 * application's own widgets (never input of the operating system), the check that a point of a
 * widget is reached as a user's mouse would reach it, and the delivery from the event loop after the
 * call that asked for it.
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

#ifndef NL_MATERIAL_EDITOR_CTRL_INPUT_H
#define NL_MATERIAL_EDITOR_CTRL_INPUT_H

#include <QElapsedTimer>
#include <QEvent>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <nel/misc/ctrl_endpoint.h>
#include <nel/misc/json.h>

#include <functional>
#include <memory>
#include <vector>

namespace NLMTLCTRL {

class CEditorCtrl;

void sendMouse(QWidget *widget, QEvent::Type type, const QPoint &pos, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers);
/// A press and a release at a point (a right click also asks for the context menu, as the platform does)
void sendClick(QWidget *widget, const QPoint &pos, Qt::MouseButton button, Qt::KeyboardModifiers modifiers, bool doubleClick);
void sendKey(QWidget *widget, int key, Qt::KeyboardModifiers modifiers, const QString &text);
/// One notch of the wheel per step, upward for a positive count
void sendWheel(QWidget *widget, const QPoint &pos, int steps, Qt::KeyboardModifiers modifiers);
/// Press at from, moves of a few pixels to to, release there: everything of the drag in one go, so
/// nothing is left held
void sendDrag(QWidget *widget, const QPoint &from, const QPoint &to, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);

/**
 * Whether a user's mouse reaches a point of a widget: it is shown (its rollout open, scrolled into
 * its scroll area, which this does as a user scrolls), enabled, in the dialog that takes the input
 * when there is one, and the deepest widget at the point is it or inside it. False with the reason;
 * hit receives the widget the events go to.
 */
bool reachPoint(QWidget *widget, const QPoint &pos, QWidget *&hit, QString &reason);

/// Input delivered from the event loop, one step a turn, after the call that asked for it: a step
/// that opens a dialog runs its loop outside the endpoint's update, and the call answers meanwhile.
struct SInputJob
{
	/// Each step returns false with Error set when the input cannot go on
	std::vector<std::function<bool(SInputJob &job)>> Steps;
	/// The wait before each step in milliseconds, when it has one (the event loop goes on meanwhile)
	std::vector<int> Delays;
	/// Fills Result once every step ran
	std::function<void(SInputJob &job)> Finish;
	size_t Next = 0;
	bool Cancelled = false;
	bool Running = false;
	bool Done = false;
	QString Error;
	NLMISC::CJsonValue Result;
	QPointer<QWidget> ModalBefore;
	QPointer<QWidget> PopupBefore;
	QElapsedTimer Timer;
};

typedef std::shared_ptr<SInputJob> TInputJob;

/// Starts a job for a call; its poll is pollInput and its cancel cancelInput
void startInput(CEditorCtrl &ctrl, NLMISC::CCtrlCall &call, const TInputJob &job);
void pollInput(CEditorCtrl &ctrl, NLMISC::CCtrlCall &call);
void cancelInput(NLMISC::CCtrlCall &call);

/// The modifiers of the arguments ctrl, shift and alt
Qt::KeyboardModifiers argModifiers(const NLMISC::CCtrlCall &call);

} // namespace NLMTLCTRL

#endif // NL_MATERIAL_EDITOR_CTRL_INPUT_H
