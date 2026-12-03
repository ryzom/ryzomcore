/**
 * \file test_support.cpp
 * \brief Helpers shared by the widget library tests: event synthesis, signal logs, review images.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#include "test_support.h"

#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QKeyEvent>
#include <QLayout>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QWheelEvent>

namespace NLMTLTEST {

void sendMouse(QWidget *widget, QEvent::Type type, const QPoint &pos, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
{
	QMouseEvent event(type, QPointF(pos), QPointF(widget->mapToGlobal(pos)), button, buttons, modifiers);
	QApplication::sendEvent(widget, &event);
}

void sendMouseGlobal(QWidget *widget, QEvent::Type type, const QPoint &pos, const QPoint &globalPos, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
{
	QMouseEvent event(type, QPointF(pos), QPointF(globalPos), button, buttons, modifiers);
	QApplication::sendEvent(widget, &event);
}

void mousePress(QWidget *widget, const QPoint &pos, Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
{
	sendMouse(widget, QEvent::MouseButtonPress, pos, button, button, modifiers);
}

void mouseMove(QWidget *widget, const QPoint &pos, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
{
	sendMouse(widget, QEvent::MouseMove, pos, Qt::NoButton, buttons, modifiers);
}

void mouseRelease(QWidget *widget, const QPoint &pos, Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
{
	sendMouse(widget, QEvent::MouseButtonRelease, pos, button, Qt::NoButton, modifiers);
}

void keyClick(QWidget *widget, int key, Qt::KeyboardModifiers modifiers, const QString &text)
{
	QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
	QApplication::sendEvent(widget, &press);
	QKeyEvent release(QEvent::KeyRelease, key, modifiers, text);
	QApplication::sendEvent(widget, &release);
}

void sendWheel(QWidget *widget, const QPoint &pos, int notches, Qt::KeyboardModifiers modifiers)
{
	QWheelEvent event(QPointF(pos), QPointF(widget->mapToGlobal(pos)), QPoint(), QPoint(0, notches * 120), Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
	QApplication::sendEvent(widget, &event);
}

void typeText(QWidget *widget, const QString &text)
{
	for (const QChar character : text)
	{
		const QString one(character);
		keyClick(widget, character.toUpper().unicode(), Qt::NoModifier, one);
	}
}

void prepare(QWidget *widget, const QSize &size)
{
	if (widget->layout())
		widget->layout()->activate();
	widget->resize(size.isValid() ? size : widget->sizeHint());
	if (widget->layout())
		widget->layout()->activate();
	QCoreApplication::processEvents();
}

QString imageDirectory()
{
	return qEnvironmentVariable("MTLWIDGETS_IMAGE_DIR");
}

void saveImage(const QImage &image, const QString &name)
{
	const QString dir = imageDirectory();
	if (dir.isEmpty())
		return;
	QDir().mkpath(dir);
	image.save(QDir(dir).filePath(name + QStringLiteral(".png")), "PNG");
}

void saveWidget(QWidget *widget, const QString &name)
{
	if (imageDirectory().isEmpty())
		return;
	saveImage(widget->grab().toImage(), name);
}

CScratchDir::CScratchDir()
{
	// under the folder of the test program, that is the build tree: a test writes nothing anywhere else
	const QString base = QCoreApplication::applicationDirPath() + QStringLiteral("/scratch");
	QDir().mkpath(base);
	QTemporaryDir dir(base + QStringLiteral("/ut-XXXXXX"));
	dir.setAutoRemove(false);
	m_Path = dir.path();
}

CScratchDir::~CScratchDir()
{
	QDir(m_Path).removeRecursively();
}

QString CScratchDir::file(const QString &name) const
{
	return QDir(m_Path).filePath(name);
}

CSignalLog::CSignalLog(QObject *parent)
    : QObject(parent)
{
}

void CSignalLog::started()
{
	lines << QStringLiteral("start");
}

void CSignalLog::finished(bool committed)
{
	lines << (committed ? QStringLiteral("finish(true)") : QStringLiteral("finish(false)"));
}

void CSignalLog::changingDouble(double value)
{
	lines << QStringLiteral("changing(%1)").arg(value, 0, 'g', 10);
}

void CSignalLog::editedDouble(double value)
{
	lines << QStringLiteral("edited(%1)").arg(value, 0, 'g', 10);
}

void CSignalLog::changingInt(int value)
{
	lines << QStringLiteral("changing(%1)").arg(value);
}

void CSignalLog::editedInt(int value)
{
	lines << QStringLiteral("edited(%1)").arg(value);
}

void CSignalLog::changingColor(const QColor &color)
{
	lines << QStringLiteral("changing(%1)").arg(color.name());
}

void CSignalLog::editedColor(const QColor &color)
{
	lines << QStringLiteral("edited(%1)").arg(color.name());
}

} // namespace NLMTLTEST
