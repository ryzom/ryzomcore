/**
 * \file viewport_widget.h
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

#ifndef NL_MATERIAL_EDITOR_VIEWPORT_WIDGET_H
#define NL_MATERIAL_EDITOR_VIEWPORT_WIDGET_H

#include "viewport/nav_cube_control.h"
#include "viewport/nav_input.h"
#include "viewport/sample_renderer.h"
#include "viewport/viewport_core.h"

#include <QImage>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <memory>

class CHiddenWindow;
class QMimeData;

/**
 * A plain widget with a native window that the driver binds its own context to (no Qt GL surface).
 * The driver is created when the widget is first shown, with the driver chosen before; until then,
 * and when it fails, driver() is null and problem() says why. Frames are drawn on a timer while the
 * widget is shown and its window is not minimised: losing the focus does not slow the view, as in
 * the game.
 *
 * Input comes from Qt only: mouse, wheel and keys are handed to the navigation through CNavInput,
 * with the modifier state Qt reports. Native messages are not passed to the driver; the driver is
 * told the size of the window when it changes (CViewportCore::resize): on Windows when the native
 * window itself changes size (its WM_SIZE), elsewhere and for the hidden window when the widget does.
 */
class CViewportWidget : public QWidget
{
	Q_OBJECT

public:
	explicit CViewportWidget(QWidget *parent = nullptr);
	~CViewportWidget() override;

	/// Whether windows of this Qt platform are native windows a driver can draw into.
	static bool nativePlatform();
	/// The window a driver draws into with its own OpenGL context and the visual of the window (X11): the widget gets a
	/// window of its own, of the OpenGL surface type, with a depth and a stencil buffer, asked for before the system
	/// window exists, which takes the visual from them. False, with the reason, when the system window exists already
	/// or Qt gives the widget no window to ask on.
	static bool requestDriverWindow(QWidget *widget, QString &error);
	/// The 3D view needs a native window: the Qt platform of a Wayland session has none, the X11 one (through
	/// XWayland) has. The platform to use in its place before the application is made, when the user chose none
	/// (QT_QPA_PLATFORM, -platform) and an X display is there ('xcb;wayland', the X11 one first); empty otherwise.
	static QByteArray platformForWaylandSession(int argc, char *argv[]);

	/// The driver the view is created with when first shown.
	void setDriverChoice(TViewportDriver driver) { m_DriverChoice = driver; }
	TViewportDriver driverChoice() const { return m_DriverChoice; }
	/// The diagnostic options the driver is created with (NL3D::IDriver::TDiagnostic bits, see
	/// CViewportCore::setDriverDiagnostics); set them before the view is first shown.
	void setDriverDiagnostics(uint32 diagnostics) { m_Core.setDriverDiagnostics(diagnostics); }

	/// On a Qt platform without native windows (the offscreen one of the tests and of --offscreen),
	/// the driver draws into a native window that is never shown (CHiddenWindow), sized as this
	/// widget, so that the frames can be read back (grabFrame). Off by default; set before the widget
	/// is first shown.
	void setHiddenWindowFallback(bool enabled) { m_HiddenFallback = enabled; }
	/// The driver draws into a hidden window.
	bool drawsIntoHiddenWindow() const { return m_Hidden != nullptr; }
	/// Draws a frame and reads it back, in device pixels; a null image, with the reason, without a
	/// driver. The scene alone: the navigation cube is not in it.
	QImage grabFrame(QString *error = nullptr);
	/// The frame as the view shows it, for a picture of the window: grabFrame with the navigation cube and the axes over it.
	QImage grabShownFrame(QString *error = nullptr);
	/// A frame drawn at another size than the view's, in device pixels, when the driver draws into the
	/// hidden window (the view keeps its size: the window is sized back after the frame); a null image
	/// with the reason otherwise. The size of the view itself is grabFrame().
	QImage grabFrameAt(const QSize &size, QString *error = nullptr);
	/// The picture of the scene for the thumbnail of a file (CViewportCore::renderThumbnail): width x height pixels, rows
	/// from the top, red green blue; false with the reason when the view has not started or cannot draw it. Nothing of the
	/// view changes.
	bool thumbnailPicture(uint width, uint height, std::vector<uint8> &rgb, QString &why);

	CViewportCore &core() { return m_Core; }
	CSampleRenderer &samples() { return m_Samples; }
	/// The navigation cube at the top right of the view and the axes at its bottom left (nav_cube_control.h): drawn over the
	/// frames on the screen, not in grabFrame's; a left press on the cube is the cube's, the pointer elsewhere is the view's.
	CNavCubeControl &navigationCube() { return m_Cube; }
	bool isReady() const { return m_Core.isReady(); }
	/// Why there is no 3D view; empty while it works and before it was first shown.
	const QString &problem() const { return m_Problem; }
	/// Whether the frame timer runs.
	bool isRendering() const { return m_Timer.isActive(); }

	void setOptions(const SViewportOptions &options) { m_Core.setOptions(options); }
	void frameAll() { m_Core.frameAll(); }

	/// What a drag over the view carries, at a pixel (device pixels): true when it can be dropped there;
	/// drop true for the drop itself. left is called when the drag leaves or ends. None takes no drop. The
	/// view follows the drags of mimeType only; any other one (a file) goes on to the window.
	typedef std::function<bool(const QPoint &pixel, const QMimeData *data, bool drop)> TDropHandler;
	void setDropHandler(const QString &mimeType, const TDropHandler &handler, const std::function<void()> &left);
	/// A press of the left button at a pixel (device pixels), as the navigation sample takes it: the handler selects what
	/// is under it and answers true, or answers false for empty space, where a press without modifiers pans the view when
	/// it moves (CNavInput::beginEmptyPress) and is a click otherwise (clicked on its release). Without a handler every
	/// press is on empty space.
	typedef std::function<bool(const QPoint &pixel, Qt::KeyboardModifiers modifiers)> TPressHandler;
	void setPressHandler(const TPressHandler &handler) { m_PressHandler = handler; }
	/// Whether a left press on empty space pans the view now.
	bool isPanningFromEmptySpace() const { return m_Input.emptyPressPans(); }

	QPaintEngine *paintEngine() const override;
	QSize sizeHint() const override;

signals:
	void driverReady();
	void driverFailed(const QString &message);
	/// Before each frame is drawn.
	void frameStarted();
	/// A click of the left button that no press handler took (pressed and released without moving; with a handler, on
	/// empty space): the pixel, in device pixels of the view, and the keys held.
	void clicked(const QPoint &pixel, Qt::KeyboardModifiers modifiers);
	/// Z in the view: the receiver frames what it wants framed (the selection, else everything); without a receiver the
	/// view frames everything.
	void frameRequested();
	/// Escape in the view (the selection is cleared).
	void escapePressed();
	/// The display scale of the view changed (another monitor, the scale of the system).
	void pixelRatioChanged(qreal ratio);
	/// Something a frame could not draw, said for the user, once when it is new (a selection outline the driver cannot
	/// draw).
	void viewProblem(const QString &text);

protected:
	bool event(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void mouseDoubleClickEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void wheelEvent(QWheelEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void focusOutEvent(QFocusEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;
	void dragEnterEvent(QDragEnterEvent *event) override;
	void dragMoveEvent(QDragMoveEvent *event) override;
	void dragLeaveEvent(QDragLeaveEvent *event) override;
	void dropEvent(QDropEvent *event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
#else
	bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
#endif

private:
	QPoint dropPixel(const QPointF &position) const;
	static QPointF dropPosition(const QDropEvent *event);
	void createDriver();
	void updateTimer();
	void renderFrame();
	/// After a frame: emits viewProblem for a problem of the frame that is new.
	void reportFrameProblems();
	QSize devicePixelSize() const;
	/// The drawing size of the driver, and of the hidden window, after the size and the display scale.
	void updateDrawingSize();
	/// The native window the driver draws into tells its own size (Windows): the OpenGL drivers read the size of the
	/// window when they are told of a change, and Qt may resize a widget before its native window (a widget resized
	/// while hidden has its resize event sent when it is shown, before its window takes the size).
	bool sizeFromNativeWindow() const;
	void updateCursor(Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers);
	/// A position of an event in device pixels of the view (the navigation cube's).
	QPointF devicePoint(const QPointF &position) const;
	/// The pointer over the navigation cube: a hand over what a click turns to, the orbit's while it drags.
	void updateCubeCursor();

	/// Before m_Core: the core releases its driver while the window still exists.
	std::unique_ptr<CHiddenWindow> m_Hidden;
	CViewportCore m_Core;
	CNavInput m_Input;
	CNavCubeControl m_Cube;
	CSampleRenderer m_Samples;
	QTimer m_Timer;
	TViewportDriver m_DriverChoice = ViewportOpenGl;
	bool m_Native = false;
	bool m_HiddenFallback = false;
	bool m_CreationTried = false;
	QString m_Problem;
	/// The outline problem viewProblem said last (none once the outline is drawn again).
	std::string m_ReportedOutlineProblem;
	QWidget *m_WatchedWindow = nullptr;
	qreal m_PixelRatio = 1.0;
	/// Where the left button went down for a click on its release (a modified press no handler took), (-1, -1) otherwise.
	QPoint m_LeftPress = QPoint(-1, -1);
	QString m_DropMimeType;
	TDropHandler m_DropHandler;
	std::function<void()> m_DropLeft;
	TPressHandler m_PressHandler;
	/// Where a left press on empty space went down.
	QPoint m_EmptyPress;
};

#endif // NL_MATERIAL_EDITOR_VIEWPORT_WIDGET_H
