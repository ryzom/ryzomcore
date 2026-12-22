/**
 * \file viewport_widget.cpp
 * \brief The 3D view: a native widget the NeL driver draws into, with the Zone Painter's navigation.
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
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMetaMethod>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScreen>
#include <QSurfaceFormat>
#include <QToolTip>
#include <QWheelEvent>
#include <QWindow>

#include "viewport/viewport_widget.h"
#include "viewport/hidden_window.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/debug.h>
#include <nel/misc/events.h>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

QPointF eventPosition(const QMouseEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->position();
#else
	return event->localPos();
#endif
}

} // namespace

CViewportWidget::CViewportWidget(QWidget *parent)
    : QWidget(parent)
    , m_Input(m_Core.navigation())
    , m_Cube(m_Core)
{
	setObjectName("viewport");
	// a press takes the focus in mousePressEvent, but for a press on the navigation cube, which leaves it where it is
	setFocusPolicy(Qt::TabFocus);
	setMinimumSize(64, 64);
	// the pointer over the navigation cube without a button held
	setMouseTracking(true);
	// nobody sees a window of the offscreen platform: the cube turns the view at once there
	if (QGuiApplication::platformName() == "offscreen")
		m_Cube.setTurnMilliseconds(0);
	m_Native = nativePlatform();
	if (m_Native)
	{
		// the driver binds its own context to the native window of this widget, and draws all of it
		setAttribute(Qt::WA_NativeWindow, true);
		setAttribute(Qt::WA_PaintOnScreen, true);
		setAttribute(Qt::WA_OpaquePaintEvent, true);
		setAttribute(Qt::WA_NoSystemBackground, true);
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
		// on X11 the driver draws with the visual of the window
		QString error;
		if (!requestDriverWindow(this, error))
			nlwarning("Material editor: %s", error.toUtf8().constData());
#endif
	}
	m_Timer.setInterval(16);
	connect(&m_Timer, &QTimer::timeout, this, &CViewportWidget::renderFrame);
}

CViewportWidget::~CViewportWidget()
{
	m_Timer.stop();
	m_Samples.setDriver(nullptr, m_DriverChoice);
	m_Core.release();
}

bool CViewportWidget::nativePlatform()
{
	const QString platform = QGuiApplication::platformName();
	return platform == "windows" || platform == "xcb" || platform == "cocoa";
}

bool CViewportWidget::requestDriverWindow(QWidget *widget, QString &error)
{
	// the widget's QWindow comes with the attribute, its system window with the first show or winId()
	widget->setAttribute(Qt::WA_NativeWindow, true);
	QWindow *window = widget->windowHandle();
	if (!window)
	{
		error = "Qt gives the 3D view no window before it is shown: the depth and stencil buffers of its visual cannot be asked for, and the view may draw "
		        "without them";
		return false;
	}
	if (window->handle())
	{
		error = "the window of the 3D view exists already: its visual stays as it is, and the view may draw without a depth or a stencil buffer";
		return false;
	}
	// an OpenGL surface: the X11 platform then takes the visual from the format (a raster window has the default one,
	// which may have no depth buffer)
	window->setSurfaceType(QSurface::OpenGLSurface);
	QSurfaceFormat format = window->requestedFormat();
	format.setDepthBufferSize(24);
	format.setStencilBufferSize(8);
	window->setFormat(format);
	return true;
}

QByteArray CViewportWidget::platformForWaylandSession(int argc, char *argv[])
{
	if (!qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
		return QByteArray();
	for (int i = 1; i < argc; ++i)
	{
		if (qstrcmp(argv[i], "-platform") == 0 || qstrcmp(argv[i], "--platform") == 0)
			return QByteArray();
	}
	const bool wayland = !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") || qgetenv("XDG_SESSION_TYPE") == "wayland";
	if (!wayland || qEnvironmentVariableIsEmpty("DISPLAY"))
		return QByteArray();
	return QByteArray("xcb;wayland");
}

QPaintEngine *CViewportWidget::paintEngine() const
{
	// the driver draws the native window; Qt painting into it would flicker over the frames
	return m_Native ? nullptr : QWidget::paintEngine();
}

QSize CViewportWidget::sizeHint() const
{
	return QSize(640, 480);
}

QSize CViewportWidget::devicePixelSize() const
{
	const qreal ratio = devicePixelRatioF();
	return QSize(qRound(width() * ratio), qRound(height() * ratio));
}

void CViewportWidget::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	// follow the minimised state of the window the view is in
	if (window() != m_WatchedWindow)
	{
		if (m_WatchedWindow)
			m_WatchedWindow->removeEventFilter(this);
		m_WatchedWindow = window();
		m_WatchedWindow->installEventFilter(this);
#if QT_VERSION < QT_VERSION_CHECK(6, 6, 0)
		// before Qt 6.6 a widget gets no event of its own when the display scale changes
		if (QWindow *handle = m_WatchedWindow->windowHandle())
			connect(handle, &QWindow::screenChanged, this, [this]() { updateDrawingSize(); }, Qt::UniqueConnection);
#endif
	}
	m_PixelRatio = devicePixelRatioF();
	if (!m_CreationTried)
	{
		// once the window has its place and size
		QTimer::singleShot(0, this, [this]() {
			if (!m_CreationTried && isVisible())
				createDriver();
		});
	}
	updateTimer();
}

void CViewportWidget::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	updateTimer();
}

bool CViewportWidget::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == m_WatchedWindow && event->type() == QEvent::WindowStateChange)
		updateTimer();
	return QWidget::eventFilter(watched, event);
}

void CViewportWidget::createDriver()
{
	m_CreationTried = true;
	QSize size = devicePixelSize();
	nlWindow window;
	if (m_Native)
	{
		window = (nlWindow)winId();
#ifdef Q_OS_WIN
		// the size the native window has, which its WM_SIZE tells from now on
		RECT client;
		if (GetClientRect((HWND)window, &client))
			size = QSize(client.right - client.left, client.bottom - client.top);
#endif
	}
	else if (m_HiddenFallback)
	{
		m_Hidden.reset(new CHiddenWindow(qMax(size.width(), 1), qMax(size.height(), 1)));
		if (!m_Hidden->isValid())
		{
			m_Problem = QString("The 3D view needs a native window, and the '%1' platform has none. %2")
			                .arg(QGuiApplication::platformName(), QString::fromUtf8(m_Hidden->error().c_str()));
			m_Hidden.reset();
			emit driverFailed(m_Problem);
			return;
		}
		window = m_Hidden->child();
	}
	else
	{
		if (QGuiApplication::platformName() == "wayland")
			m_Problem = "The 3D view draws into a native X11 window, which the 'wayland' platform does not give: start the editor through XWayland "
			            "(QT_QPA_PLATFORM=xcb, with DISPLAY set).";
		else
			m_Problem = QString("The 3D view needs a native window, and the '%1' platform has none.").arg(QGuiApplication::platformName());
		emit driverFailed(m_Problem);
		return;
	}
	std::string error;
	if (!m_Core.init(m_DriverChoice, window, (uint32)size.width(), (uint32)size.height(), error))
	{
		nlwarning("Material editor: %s", error.c_str());
		m_Problem = QString::fromUtf8(error.c_str());
		m_Hidden.reset();
		emit driverFailed(m_Problem);
		return;
	}
	m_Problem.clear();
	m_Core.setDisplayScale((float)devicePixelRatioF());
	m_Samples.setDriver(m_Core.driver(), m_DriverChoice);
	updateTimer();
	emit driverReady();
}

void CViewportWidget::updateTimer()
{
	const bool minimised = m_WatchedWindow && (m_WatchedWindow->windowState() & Qt::WindowMinimized);
	const bool run = m_Core.isReady() && isVisible() && !minimised;
	if (run && !m_Timer.isActive())
		m_Timer.start();
	else if (!run && m_Timer.isActive())
		m_Timer.stop();
}

void CViewportWidget::renderFrame()
{
	emit frameStarted();
	// the turn of the navigation cube moves on, and the cube follows the camera over this frame; the pointer's shape follows
	// what of it is under the pointer now, unless a button is held
	const SCubeHit hovered = m_Cube.hovered();
	m_Cube.beforeFrame(palette());
	if (m_Cube.hovered() != hovered && QGuiApplication::mouseButtons() == Qt::NoButton)
		updateCubeCursor();
	m_Core.render(true);
	reportFrameProblems();
}

void CViewportWidget::reportFrameProblems()
{
	const std::string &outline = m_Core.outlineProblem();
	if (outline == m_ReportedOutlineProblem)
		return;
	m_ReportedOutlineProblem = outline;
	if (!outline.empty())
		emit viewProblem(QString::fromUtf8(outline.c_str()));
}

void CViewportWidget::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	updateDrawingSize();
}

bool CViewportWidget::sizeFromNativeWindow() const
{
#ifdef Q_OS_WIN
	return m_Native;
#else
	// X11: the driver takes the size given to setMode, whatever its window has now
	return false;
#endif
}

void CViewportWidget::updateDrawingSize()
{
	if (!sizeFromNativeWindow())
	{
		const QSize size = devicePixelSize();
		if (m_Hidden)
			m_Hidden->resize(size.width(), size.height());
		m_Core.resize((uint32)size.width(), (uint32)size.height());
	}
	m_Core.setDisplayScale((float)devicePixelRatioF());
	if (devicePixelRatioF() != m_PixelRatio)
	{
		m_PixelRatio = devicePixelRatioF();
		emit pixelRatioChanged(m_PixelRatio);
	}
}

bool CViewportWidget::event(QEvent *event)
{
	if (event->type() == QEvent::ToolTip)
	{
		// what a click on the navigation cube does; the rest of the view has no tooltip
		const QHelpEvent *help = static_cast<const QHelpEvent *>(event);
		const QString tip = CNavCubeControl::toolTip(m_Cube.hitAt(devicePoint(QPointF(help->pos()))));
		if (tip.isEmpty())
			QToolTip::hideText();
		else
			QToolTip::showText(help->globalPos(), tip, this);
		return true;
	}
	if (event->type() == QEvent::Leave && !m_Cube.pressed())
	{
		m_Cube.leave();
		if (!m_Input.emptyPressPans())
			unsetCursor();
	}
	const bool result = QWidget::event(event);
	// Another display scale (the window moved to another monitor, the scale of the system changed)
	// keeps the logical size, so no resize comes: the drawing size of the driver follows here
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
	if (event->type() == QEvent::DevicePixelRatioChange)
		updateDrawingSize();
#endif
	if (event->type() == QEvent::ScreenChangeInternal)
		updateDrawingSize();
	return result;
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool CViewportWidget::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
#else
bool CViewportWidget::nativeEvent(const QByteArray &eventType, void *message, long *result)
#endif
{
#ifdef Q_OS_WIN
	// The size of the native window, when that window has it: every way the view changes size (the window, a panel
	// that shows or hides, a splitter, the first show, a widget shown after it was resized while hidden) ends in this
	// message, after the window has the new client area the OpenGL drivers read
	const MSG *msg = static_cast<const MSG *>(message);
	if (m_Native && msg->message == WM_SIZE && msg->hwnd == (HWND)internalWinId() && msg->wParam != SIZE_MINIMIZED)
		m_Core.resize((uint32)LOWORD(msg->lParam), (uint32)HIWORD(msg->lParam));
#endif
	return QWidget::nativeEvent(eventType, message, result);
}

QImage CViewportWidget::grabFrame(QString *error)
{
	if (!m_Core.isReady())
	{
		if (error)
			*error = m_Problem.isEmpty() ? QString("The 3D view has no driver yet.") : m_Problem;
		return QImage();
	}
	emit frameStarted();
	// the scene, without the navigation cube over it
	const bool drawn = m_Core.render(false, false);
	reportFrameProblems();
	if (!drawn)
	{
		if (error)
			*error = "The 3D view could not draw a frame (a window without area, or a lost device).";
		return QImage();
	}
	NLMISC::CBitmap frame;
	m_Core.readBack(frame);
	return CSampleRenderer::toImage(frame);
}

bool CViewportWidget::thumbnailPicture(uint width, uint height, std::vector<uint8> &rgb, QString &why)
{
	rgb.clear();
	if (!m_Core.isReady())
	{
		why = m_Problem.isEmpty() ? QString("the 3D view has not started") : m_Problem;
		return false;
	}
	NLMISC::CBitmap picture;
	std::string error;
	if (!m_Core.renderThumbnail(width, height, picture, error))
	{
		why = QString::fromUtf8(error.c_str());
		return false;
	}
	const uint8 *src = &picture.getPixels()[0];
	rgb.resize((size_t)width * height * 3);
	for (size_t i = 0, n = (size_t)width * height; i < n; ++i)
	{
		rgb[i * 3] = src[i * 4];
		rgb[i * 3 + 1] = src[i * 4 + 1];
		rgb[i * 3 + 2] = src[i * 4 + 2];
	}
	return true;
}

QImage CViewportWidget::grabShownFrame(QString *error)
{
	const QImage frame = grabFrame(error);
	if (frame.isNull())
		return frame;
	QPoint place, axesPlace;
	const QImage cube = m_Cube.picture(palette(), place), axes = m_Cube.axesPicture(palette(), axesPlace);
	if (cube.isNull() && axes.isNull())
		return frame;
	QImage shown = frame.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	QPainter painter(&shown);
	if (!cube.isNull())
		painter.drawImage(place, cube);
	if (!axes.isNull())
		painter.drawImage(axesPlace, axes);
	painter.end();
	return shown.convertToFormat(frame.format());
}

QImage CViewportWidget::grabFrameAt(const QSize &size, QString *error)
{
	const QSize own = devicePixelSize();
	if (size == own)
		return grabFrame(error);
	if (!m_Hidden || !m_Core.isReady())
	{
		if (error)
			*error = m_Core.isReady() ? QString("The 3D view draws into its window on the screen, whose size is the view's: resize the window, or run the editor with "
			                                    "--offscreen to draw frames of another size.")
			                          : (m_Problem.isEmpty() ? QString("The 3D view has no driver yet.") : m_Problem);
		return QImage();
	}
	// the hidden window takes the size for one frame, as a resize of the view would, then the view's again
	m_Hidden->resize(size.width(), size.height());
	m_Core.resize((uint32)size.width(), (uint32)size.height());
	emit frameStarted();
	const bool drawn = m_Core.render(false, false);
	reportFrameProblems();
	NLMISC::CBitmap frame;
	if (drawn)
		m_Core.readBack(frame);
	m_Hidden->resize(own.width(), own.height());
	m_Core.resize((uint32)own.width(), (uint32)own.height());
	if (!drawn)
	{
		if (error)
			*error = QString("The 3D view could not draw a frame of %1x%2 (a lost device, or a size the driver refuses).").arg(size.width()).arg(size.height());
		return QImage();
	}
	return CSampleRenderer::toImage(frame);
}

void CViewportWidget::paintEvent(QPaintEvent *event)
{
	// the next frame of the timer covers it
	Q_UNUSED(event);
}

void CViewportWidget::updateCursor(Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
{
	// the drag in flight, as the navigation classifies it
	const uint32 mask = CNavInput::buttonMask(buttons, modifiers);
	const uint32 middle = NLMISC::middleButton;
	if (m_Input.emptyPressPans() || mask == middle || mask == (middle | NLMISC::ctrlButton) || mask == (middle | NLMISC::shiftButton))
		setCursor(Qt::ClosedHandCursor);
	else if (mask == (middle | NLMISC::altButton))
		setCursor(Qt::SizeAllCursor);
	else if (mask == (middle | NLMISC::ctrlButton | NLMISC::altButton))
		setCursor(Qt::SizeVerCursor);
	else
		unsetCursor();
}

QPointF CViewportWidget::devicePoint(const QPointF &position) const
{
	return position * devicePixelRatioF();
}

void CViewportWidget::updateCubeCursor()
{
	if (m_Cube.dragging())
		setCursor(Qt::SizeAllCursor);
	else if (m_Cube.hovered().Kind != SCubeHit::None)
		setCursor(Qt::PointingHandCursor);
	else
		unsetCursor();
}

void CViewportWidget::mousePressEvent(QMouseEvent *event)
{
	// a left press alone on the navigation cube is the cube's: it neither selects nor pans, and the keyboard focus stays where
	// it is; another button held with it ends the cube's press and goes to the view
	if (m_Cube.pressed())
		m_Cube.cancel();
	else if (event->button() == Qt::LeftButton && event->buttons() == Qt::LeftButton && m_Cube.press(devicePoint(eventPosition(event))))
	{
		updateCubeCursor();
		event->accept();
		return;
	}
	setFocus(Qt::MouseFocusReason);
	// a press of another button ends a left press on empty space
	m_Input.cancelEmptyPress();
	m_LeftPress = QPoint(-1, -1);
	if (event->button() == Qt::LeftButton && event->buttons() == Qt::LeftButton)
	{
		// the left button selects what is under it (the handler); on empty space a press without modifiers pans the
		// view when it moves and clicks when it does not, as in the navigation sample; a modified one is left to the
		// selection (Ctrl, Shift and Alt: Meta, the Control key of macOS, is none of them, as CSessionController::pickOf)
		const QPoint at = eventPosition(event).toPoint();
		const qreal ratio = devicePixelRatioF();
		const bool taken = m_PressHandler && m_PressHandler(QPoint(qRound(at.x() * ratio), qRound(at.y() * ratio)), event->modifiers());
		const bool modified = (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier)) != 0;
		if (!taken && !modified)
		{
			m_Input.beginEmptyPress(eventPosition(event), QSizeF(size()));
			m_EmptyPress = at;
		}
		else if (!taken)
		{
			m_LeftPress = at;
		}
	}
	m_Input.mousePress(eventPosition(event), QSizeF(size()), event->button(), event->modifiers());
	updateCursor(event->buttons(), event->modifiers());
	event->accept();
}

void CViewportWidget::mouseReleaseEvent(QMouseEvent *event)
{
	if (m_Cube.pressed() && event->button() == Qt::LeftButton)
	{
		// a click turns the view, a drag ends its orbit
		m_Cube.release(devicePoint(eventPosition(event)));
		updateCubeCursor();
		event->accept();
		return;
	}
	if (event->button() == Qt::LeftButton)
	{
		const QPoint at = eventPosition(event).toPoint();
		const qreal ratio = devicePixelRatioF();
		// a press on empty space that did not pan is a click there (the selection is cleared), on its release so that a pan
		// is not a click too; a pan ends
		bool click = false;
		QPoint where = at;
		if (m_Input.emptyPress())
		{
			// where the press found nothing: the release may be a few pixels away, on the edge of a node
			click = m_Input.endEmptyPress();
			where = m_EmptyPress;
		}
		else if (m_LeftPress.x() >= 0)
		{
			click = (at - m_LeftPress).manhattanLength() <= 3;
		}
		m_LeftPress = QPoint(-1, -1);
		if (click)
			emit clicked(QPoint(qRound(where.x() * ratio), qRound(where.y() * ratio)), event->modifiers());
	}
	m_Input.mouseRelease(eventPosition(event), QSizeF(size()), event->button(), event->modifiers());
	updateCursor(event->buttons(), event->modifiers());
	// the last button released: the pointer is over the navigation cube or not
	if (event->buttons() == Qt::NoButton)
	{
		m_Cube.hover(devicePoint(eventPosition(event)));
		updateCubeCursor();
	}
	event->accept();
}

void CViewportWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
	// the second press of a double click on the navigation cube is no new click: the first one turns the view
	if (event->button() == Qt::LeftButton && m_Cube.hitAt(devicePoint(eventPosition(event))).Kind != SCubeHit::None)
	{
		event->accept();
		return;
	}
	QWidget::mouseDoubleClickEvent(event);
}

void CViewportWidget::mouseMoveEvent(QMouseEvent *event)
{
	// a press of the cube whose release the view did not see (a dialog took the input, another window the pointer) ends
	if (m_Cube.pressed() && !(event->buttons() & Qt::LeftButton))
		m_Cube.cancel();
	if (m_Cube.pressed())
	{
		m_Cube.move(devicePoint(eventPosition(event)));
		updateCubeCursor();
		event->accept();
		return;
	}
	if (event->buttons() == Qt::NoButton)
	{
		// the pointer over the view without a button: what of the navigation cube it is on (no navigation moves then)
		m_Cube.hover(devicePoint(eventPosition(event)));
		updateCubeCursor();
		event->accept();
		return;
	}
	if (m_Input.emptyPress() && (event->buttons() & Qt::LeftButton))
		m_Input.emptyPressMove(eventPosition(event), QSizeF(size()));
	m_Input.mouseMove(eventPosition(event), QSizeF(size()), event->buttons(), event->modifiers());
	updateCursor(event->buttons(), event->modifiers());
	event->accept();
}

void CViewportWidget::wheelEvent(QWheelEvent *event)
{
	m_Input.wheel(event->position(), QSizeF(size()), CNavInput::wheelDelta(event->angleDelta(), event->modifiers()), event->buttons(), event->modifiers());
	event->accept();
}

void CViewportWidget::setDropHandler(const QString &mimeType, const TDropHandler &handler, const std::function<void()> &left)
{
	m_DropMimeType = mimeType;
	m_DropHandler = handler;
	m_DropLeft = left;
	setAcceptDrops(bool(handler));
}

QPoint CViewportWidget::dropPixel(const QPointF &position) const
{
	const qreal ratio = devicePixelRatioF();
	return QPoint(qRound(position.x() * ratio), qRound(position.y() * ratio));
}

void CViewportWidget::dragEnterEvent(QDragEnterEvent *event)
{
	// a drag of the handler's kind is followed over the whole view (what it takes is told per point, as the
	// cursor moves); any other (a file from the desktop) goes on to the window
	const bool ours = m_DropHandler && event->mimeData() && event->mimeData()->hasFormat(m_DropMimeType);
	if (ours && m_DropHandler(dropPixel(dropPosition(event)), event->mimeData(), false))
		event->acceptProposedAction();
	else if (ours)
		event->accept();
	else
		event->ignore();
}

void CViewportWidget::dragMoveEvent(QDragMoveEvent *event)
{
	if (m_DropHandler && m_DropHandler(dropPixel(dropPosition(event)), event->mimeData(), false))
		event->acceptProposedAction();
	else
		event->ignore();
}

void CViewportWidget::dragLeaveEvent(QDragLeaveEvent *event)
{
	if (m_DropLeft)
		m_DropLeft();
	event->accept();
}

void CViewportWidget::dropEvent(QDropEvent *event)
{
	if (m_DropHandler && m_DropHandler(dropPixel(dropPosition(event)), event->mimeData(), true))
		event->acceptProposedAction();
	else
		event->ignore();
	if (m_DropLeft)
		m_DropLeft();
}

QPointF CViewportWidget::dropPosition(const QDropEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->position();
#else
	return QPointF(event->pos());
#endif
}

void CViewportWidget::keyPressEvent(QKeyEvent *event)
{
	const CNavInput::TKeyAction action = m_Input.key(event->key(), event->modifiers());
	if (action == CNavInput::KeyFrame)
	{
		// the selection, else everything (the receiver knows the selection)
		if (isSignalConnected(QMetaMethod::fromSignal(&CViewportWidget::frameRequested)))
			emit frameRequested();
		else
			m_Core.frameAll();
	}
	if (action != CNavInput::KeyNone)
	{
		event->accept();
		return;
	}
	if (event->key() == Qt::Key_Escape && (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) == 0)
	{
		emit escapePressed();
		event->accept();
		return;
	}
	QWidget::keyPressEvent(event);
}

void CViewportWidget::focusOutEvent(QFocusEvent *event)
{
	// the release of a press may never come (another window took the focus): a pan from empty space ends, without a click,
	// and so does a press on the navigation cube
	m_Input.cancelEmptyPress();
	m_Cube.cancel();
	m_LeftPress = QPoint(-1, -1);
	unsetCursor();
	QWidget::focusOutEvent(event);
}
