/**
 * \file test_events.h
 * \brief Input for the shell tests, sent to the widgets directly (QApplication::sendEvent): nothing
 * goes through the platform, nothing reaches the desktop.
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

#ifndef NL_MATERIAL_EDITOR_TEST_EVENTS_H
#define NL_MATERIAL_EDITOR_TEST_EVENTS_H

#include <QEvent>
#include <QPoint>
#include <QString>

class QWidget;

void sendMouse(QWidget *widget, QEvent::Type type, const QPoint &pos, Qt::MouseButton button, Qt::MouseButtons buttons,
    Qt::KeyboardModifiers modifiers = Qt::NoModifier);
/// A press and a release at a point of the widget (its centre by default).
void clickAt(QWidget *widget, const QPoint &pos = QPoint(-1, -1), Qt::MouseButton button = Qt::LeftButton);
void doubleClickAt(QWidget *widget, const QPoint &pos);
void keyClick(QWidget *widget, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier, const QString &text = QString());
/// Types the text into the widget, one key per character.
void typeText(QWidget *widget, const QString &text);
/// Lets the posted events and the zero timers run.
void processEvents(int rounds = 4);
/// Runs the event loop for a while (timers of some milliseconds).
void waitFor(int milliseconds);

#endif // NL_MATERIAL_EDITOR_TEST_EVENTS_H
