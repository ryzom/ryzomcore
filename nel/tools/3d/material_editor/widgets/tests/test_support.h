/**
 * \file test_support.h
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

#ifndef MTLED_TEST_SUPPORT_H
#define MTLED_TEST_SUPPORT_H

#include <ostream>

#include <QColor>
#include <QEvent>
#include <QImage>
#include <QObject>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QWidget>

// readable values in the messages of failed expectations (found by argument dependent lookup, so global)
inline void PrintTo(const QString &text, std::ostream *stream)
{
	*stream << '"' << text.toLocal8Bit().constData() << '"';
}

inline void PrintTo(const QColor &color, std::ostream *stream)
{
	*stream << color.name().toLocal8Bit().constData();
}

namespace NLMTLTEST {

/// Events are sent to the widget directly (QApplication::sendEvent) and never go through the platform: nothing here
/// can move the real cursor or type into a real window, whatever the platform plugin is.
void sendMouse(QWidget *widget, QEvent::Type type, const QPoint &pos, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
/// The same with a screen position given: for widgets that move under the pointer while they are dragged
void sendMouseGlobal(QWidget *widget, QEvent::Type type, const QPoint &pos, const QPoint &globalPos, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
void mousePress(QWidget *widget, const QPoint &pos, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
void mouseMove(QWidget *widget, const QPoint &pos, Qt::MouseButtons buttons = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
void mouseRelease(QWidget *widget, const QPoint &pos, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
void keyClick(QWidget *widget, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier, const QString &text = QString());
void sendWheel(QWidget *widget, const QPoint &pos, int notches, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
void typeText(QWidget *widget, const QString &text);

/// Lays the widget out at its size hint, or at the size given, and lets pending events run
void prepare(QWidget *widget, const QSize &size = QSize());

/// Directory of the review images: the value of MTLWIDGETS_IMAGE_DIR, empty when it is not set
QString imageDirectory();

/// Grabs the widget and writes it as <image directory>/<name>.png when the image directory is set
void saveWidget(QWidget *widget, const QString &name);
void saveImage(const QImage &image, const QString &name);

/// A scratch directory under the test run's temporary location, removed with the object
class CScratchDir
{
public:
	CScratchDir();
	~CScratchDir();
	QString path() const { return m_Path; }
	QString file(const QString &name) const;

private:
	QString m_Path;
};

/// Records signals as text lines, in emission order, for tests of the order of an interaction
class CSignalLog : public QObject
{
	Q_OBJECT

public:
	explicit CSignalLog(QObject *parent = nullptr);

	QStringList lines;

	void clear() { lines.clear(); }
	QString joined() const { return lines.join(QLatin1Char(' ')); }

public slots:
	void started();
	void finished(bool committed);
	void changingDouble(double value);
	void editedDouble(double value);
	void changingInt(int value);
	void editedInt(int value);
	void changingColor(const QColor &color);
	void editedColor(const QColor &color);
};

} // namespace NLMTLTEST

#endif // MTLED_TEST_SUPPORT_H
