/**
 * \file test_events.cpp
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

#include "test_events.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWidget>

void sendMouse(QWidget *widget, QEvent::Type type, const QPoint &pos, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
{
	QMouseEvent event(type, QPointF(pos), QPointF(widget->mapToGlobal(pos)), button, buttons, modifiers);
	QApplication::sendEvent(widget, &event);
}

void clickAt(QWidget *widget, const QPoint &pos, Qt::MouseButton button)
{
	const QPoint at = pos.x() < 0 ? widget->rect().center() : pos;
	sendMouse(widget, QEvent::MouseButtonPress, at, button, button);
	sendMouse(widget, QEvent::MouseButtonRelease, at, button, Qt::NoButton);
}

void doubleClickAt(QWidget *widget, const QPoint &pos)
{
	sendMouse(widget, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton);
	sendMouse(widget, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
	sendMouse(widget, QEvent::MouseButtonDblClick, pos, Qt::LeftButton, Qt::LeftButton);
	sendMouse(widget, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
}

void keyClick(QWidget *widget, int key, Qt::KeyboardModifiers modifiers, const QString &text)
{
	QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
	QApplication::sendEvent(widget, &press);
	QKeyEvent release(QEvent::KeyRelease, key, modifiers, text);
	QApplication::sendEvent(widget, &release);
}

void typeText(QWidget *widget, const QString &text)
{
	for (const QChar c : text)
		keyClick(widget, Qt::Key_unknown, Qt::NoModifier, QString(c));
}

void processEvents(int rounds)
{
	for (int i = 0; i < rounds; ++i)
		QApplication::processEvents();
}

void waitFor(int milliseconds)
{
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < milliseconds)
		QApplication::processEvents(QEventLoop::AllEvents, 5);
}
