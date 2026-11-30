/**
 * \file ut_mtled_view_input.it.cpp
 * \brief The view's input in the window, with a real driver: the left button as the navigation sample has it (a press on a
 * node selects it, a drag from empty space pans, a click there clears the selection on its release), Ctrl, the middle
 * button, Z, F and Escape.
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

#include <QAction>
#include <QApplication>
#include <QKeyEvent>

#include "integration_support.h"
#include "test_events.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"

#include "doc/document.h"
#include "doc/scene_node.h"

#include <nel/misc/aabbox.h>

#include <algorithm>

#include <gtest/gtest.h>

namespace {

#define START_OR_FAIL(f)                                                       \
	{                                                                          \
		QString startError;                                                    \
		ASSERT_TRUE((f).start(startError)) << startError.toStdString();        \
		if (!(f).viewReady())                                                  \
			GTEST_SKIP() << (f).window()->viewport()->problem().toStdString(); \
	}

#define OPEN_OR_FAIL(f, file)                                              \
	{                                                                      \
		QString openError;                                                 \
		ASSERT_TRUE((f).open(file, openError)) << openError.toStdString(); \
	}

/// The scene node of a name.
quint32 nodeNamed(CEditorFixture &f, const QString &name)
{
	NLMTLDOC::CDocument *doc = f.document();
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		if (doc->sceneNode(id)->Name == name)
			return (quint32)id;
	}
	return 0;
}

/// A pixel of the view (device pixels) a node is drawn at, the nearest to the middle of what it covers; with node 0, a
/// pixel where nothing is drawn.
bool pixelOf(CEditorFixture &f, quint32 node, QPoint &pixel)
{
	std::vector<quint32> map;
	uint width = 0, height = 0;
	std::vector<CSceneBinding::SPickCode> codes;
	if (!f.controller()->scene()->pickMap(map, width, height, codes))
		return false;
	IEditorScene *scene = f.controller()->activeScene();
	double sx = 0.0, sy = 0.0;
	int count = 0;
	std::vector<QPoint> points;
	for (uint y = 0; y < height; y += 2)
	{
		for (uint x = 0; x < width; x += 2)
		{
			const quint32 code = map[(size_t)y * width + x];
			const quint32 at = code == 0 ? 0 : scene->nodeOfViewNode(codes[code - 1].Node);
			if (at != node)
				continue;
			if (node == 0)
			{
				pixel = QPoint((int)x, (int)y);
				// away from the edges, where nothing of the scene is near
				if (x > 4 && y > 4)
					return true;
				continue;
			}
			sx += x;
			sy += y;
			++count;
			points.push_back(QPoint((int)x, (int)y));
		}
	}
	if (count == 0)
		return false;
	const QPoint centre((int)(sx / count), (int)(sy / count));
	int best = -1;
	for (const QPoint &p : points)
	{
		const int distance = (p - centre).manhattanLength();
		if (best < 0 || distance < best)
		{
			best = distance;
			pixel = p;
		}
	}
	return true;
}

/// A position of the widget (logical pixels) of a pixel of the view.
QPoint logical(CEditorFixture &f, const QPoint &pixel)
{
	const qreal ratio = f.window()->viewport()->devicePixelRatioF();
	return QPoint(qRound(pixel.x() / ratio), qRound(pixel.y() / ratio));
}

void press(CEditorFixture &f, const QPoint &pixel, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	sendMouse(f.window()->viewport(), QEvent::MouseButtonPress, logical(f, pixel), button, button, modifiers);
}

void release(CEditorFixture &f, const QPoint &pixel, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	sendMouse(f.window()->viewport(), QEvent::MouseButtonRelease, logical(f, pixel), button, Qt::NoButton, modifiers);
	processEvents();
}

/// A press, two moves and a release.
void drag(CEditorFixture &f, const QPoint &from, const QPoint &by, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	CViewportWidget *view = f.window()->viewport();
	press(f, from, button, modifiers);
	sendMouse(view, QEvent::MouseMove, logical(f, from + by / 2), Qt::NoButton, button, modifiers);
	sendMouse(view, QEvent::MouseMove, logical(f, from + by), Qt::NoButton, button, modifiers);
	release(f, from + by, button, modifiers);
}

bool key(CEditorFixture &f, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	QKeyEvent event(QEvent::KeyPress, key, modifiers);
	QApplication::sendEvent(f.window()->viewport(), &event);
	processEvents();
	return event.isAccepted();
}

NLMISC::CMatrix camera(CEditorFixture &f)
{
	return f.window()->viewport()->core().navigation().getViewMatrix();
}

bool sameCamera(const NLMISC::CMatrix &a, const NLMISC::CMatrix &b)
{
	return (a.getPos() - b.getPos()).norm() < 1e-5f && (a.getJ() - b.getJ()).norm() < 1e-5f && (a.getK() - b.getK()).norm() < 1e-5f;
}

std::vector<quint32> selection(CEditorFixture &f)
{
	return f.controller()->activeScene()->selectedNodes();
}

} // namespace

TEST(CUTMtledViewInput, theLeftButtonAsTheNavigationSample)
{
	CEditorFixture f;
	f.Project.writeGltfModel("props/quads.gltf");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/quads.gltf");
	f.settle();
	const quint32 left = nodeNamed(f, "Left"), right = nodeNamed(f, "Right");
	ASSERT_NE(left, 0u);
	ASSERT_NE(right, 0u);
	QPoint onLeft, onRight, empty;
	ASSERT_TRUE(pixelOf(f, left, onLeft));
	ASSERT_TRUE(pixelOf(f, right, onRight));
	ASSERT_TRUE(pixelOf(f, 0, empty));

	// a click on a node selects it on the press, and the camera stays
	const NLMISC::CMatrix start = camera(f);
	press(f, onLeft);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left)) << "selected on the press, as the sample";
	release(f, onLeft);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left));
	EXPECT_TRUE(sameCamera(camera(f), start));

	// Ctrl adds and takes away
	press(f, onRight, Qt::LeftButton, Qt::ControlModifier);
	release(f, onRight, Qt::LeftButton, Qt::ControlModifier);
	std::vector<quint32> both = selection(f);
	std::sort(both.begin(), both.end());
	std::vector<quint32> expected;
	expected.push_back(std::min(left, right));
	expected.push_back(std::max(left, right));
	EXPECT_EQ(both, expected);
	press(f, onRight, Qt::LeftButton, Qt::ControlModifier);
	release(f, onRight, Qt::LeftButton, Qt::ControlModifier);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left));
	// Ctrl on empty space keeps the selection, and does not pan
	drag(f, empty, QPoint(60, 20), Qt::LeftButton, Qt::ControlModifier);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left));
	EXPECT_TRUE(sameCamera(camera(f), start));
	// Shift adds and never takes away, Alt takes away and never adds (the listener's Alt+Left subtract)
	press(f, onRight, Qt::LeftButton, Qt::ShiftModifier);
	release(f, onRight, Qt::LeftButton, Qt::ShiftModifier);
	both = selection(f);
	std::sort(both.begin(), both.end());
	EXPECT_EQ(both, expected) << "Shift adds";
	press(f, onRight, Qt::LeftButton, Qt::ShiftModifier);
	release(f, onRight, Qt::LeftButton, Qt::ShiftModifier);
	EXPECT_EQ(selection(f).size(), 2u) << "Shift on a selected node keeps it";
	press(f, onRight, Qt::LeftButton, Qt::AltModifier);
	release(f, onRight, Qt::LeftButton, Qt::AltModifier);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left)) << "Alt takes away";
	press(f, onRight, Qt::LeftButton, Qt::AltModifier);
	release(f, onRight, Qt::LeftButton, Qt::AltModifier);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left)) << "Alt on a node not selected adds nothing";
	drag(f, empty, QPoint(60, 20), Qt::LeftButton, Qt::AltModifier);
	drag(f, empty, QPoint(60, 20), Qt::LeftButton, Qt::ShiftModifier);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left)) << "Shift and Alt on empty space keep the selection";
	EXPECT_TRUE(sameCamera(camera(f), start));
	// Meta (the Control key of macOS) is no key of a pick: a plain press
	press(f, onRight, Qt::LeftButton, Qt::MetaModifier);
	release(f, onRight, Qt::LeftButton, Qt::MetaModifier);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, right)) << "Meta selects as a plain press";
	press(f, onLeft);
	release(f, onLeft);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left));

	// a drag from empty space pans the view and keeps the selection
	drag(f, empty, QPoint(80, -30));
	EXPECT_FALSE(sameCamera(camera(f), start)) << "the left drag from empty space pans";
	EXPECT_EQ((camera(f).getJ() - start.getJ()).norm() < 1e-5f, true) << "a pan keeps the direction";
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left));
	EXPECT_FALSE(f.window()->viewport()->core().navigation().isNavigating());
	// one step of the view history
	EXPECT_TRUE(key(f, Qt::Key_Z, Qt::ShiftModifier));
	EXPECT_TRUE(sameCamera(camera(f), start));

	// a drag that starts on a node selects it and does not pan
	ASSERT_TRUE(pixelOf(f, right, onRight));
	drag(f, onRight, QPoint(80, -30));
	EXPECT_EQ(selection(f), std::vector<quint32>(1, right));
	EXPECT_TRUE(sameCamera(camera(f), start));

	// a click on empty space clears the selection on its release
	ASSERT_TRUE(pixelOf(f, 0, empty));
	press(f, empty);
	EXPECT_EQ(selection(f), std::vector<quint32>(1, right)) << "not on the press: it may be a pan";
	release(f, empty);
	EXPECT_TRUE(selection(f).empty());
	EXPECT_TRUE(sameCamera(camera(f), start));

	// the middle button pans as before, the selection stays
	ASSERT_TRUE(pixelOf(f, left, onLeft));
	press(f, onLeft);
	release(f, onLeft);
	drag(f, onLeft, QPoint(50, 20), Qt::MiddleButton);
	EXPECT_FALSE(sameCamera(camera(f), start));
	EXPECT_EQ(selection(f), std::vector<quint32>(1, left));
}

TEST(CUTMtledViewInput, zFramesTheSelectionElseEverythingFTheSelection)
{
	CEditorFixture f;
	f.Project.writeGltfModel("props/quads.gltf");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/quads.gltf");
	f.settle();
	const quint32 left = nodeNamed(f, "Left");
	ASSERT_NE(left, 0u);
	CViewportCore &core = f.window()->viewport()->core();
	NLMISC::CAABBox all, leftBox;
	ASSERT_TRUE(core.sceneBounds(all));
	CSceneBinding *scene = f.controller()->scene();
	ASSERT_TRUE(scene->boundsOfNodes(QVector<quint32>() << f.controller()->activeScene()->viewNodes(left, true), leftBox));
	f.window()->viewport()->setFocus();

	// nothing selected: Z frames everything
	EXPECT_TRUE(key(f, Qt::Key_Z));
	EXPECT_LT((core.navigation().target() - all.getCenter()).norm(), 1e-4f);
	// the left quad selected: Z frames it, F too
	f.controller()->selectNodes(std::vector<quint32>(1, left));
	processEvents();
	EXPECT_TRUE(key(f, Qt::Key_Z));
	EXPECT_LT((core.navigation().target() - leftBox.getCenter()).norm(), 1e-4f);
	EXPECT_TRUE(key(f, Qt::Key_Z, Qt::ShiftModifier));
	EXPECT_LT((core.navigation().target() - all.getCenter()).norm(), 1e-4f);
	f.window()->frameSelectionAction()->trigger();
	EXPECT_LT((core.navigation().target() - leftBox.getCenter()).norm(), 1e-4f);
	// View > Frame All frames everything whatever is selected
	f.window()->frameAction()->trigger();
	EXPECT_LT((core.navigation().target() - all.getCenter()).norm(), 1e-4f);
	// Escape clears the selection
	EXPECT_TRUE(key(f, Qt::Key_Escape));
	EXPECT_TRUE(selection(f).empty());
}
