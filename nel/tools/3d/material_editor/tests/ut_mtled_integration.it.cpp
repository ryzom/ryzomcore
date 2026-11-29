/**
 * \file ut_mtled_integration.it.cpp
 * \brief The editor end to end on real files: the window, the session of the document model, the
 * probe child, the backends and the view drawing into a hidden window. Generated OBJ and glTF models
 * and the in-repository street.max run everywhere; copies of files of the graphics checkout run with
 * NEL_GRAPHICS_DIR and are skipped without it.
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
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QListView>
#include <QProcess>
#include <QPushButton>
#include <QUndoGroup>
#include <QUndoStack>

#include "integration_support.h"
#include "review_support.h"
#include "test_events.h"
#include "ui/document_binding.h"
#include "ui/main_window.h"
#include "ui/material_list_model.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/model_list_model.h"
#include "ui/multi_sub_panel.h"
#include "ui/sample_cache.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/map_button.h"
#include "widgets/spinner.h"

#include "doc/document.h"
#include "doc/material_node.h"
#include "doc/session.h"

#include <gtest/gtest.h>

using namespace NLMTL;

namespace {

#define START_OR_FAIL(f)                                                       \
	{                                                                          \
		QString startError;                                                    \
		ASSERT_TRUE((f).start(startError)) << startError.toStdString();        \
		if (!(f).viewReady())                                                  \
			GTEST_SKIP() << (f).window()->viewport()->problem().toStdString(); \
	}

#define CORPUS_OR_SKIP()            \
	if (corpusGraphics().isEmpty()) \
	GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed"

#define COPY_OR_FAIL(f, file)                                                                \
	{                                                                                        \
		QString copyError;                                                                   \
		ASSERT_TRUE((f).Project.copyCorpusFile(file, copyError)) << copyError.toStdString(); \
	}

#define OPEN_OR_FAIL(f, file)                                              \
	{                                                                      \
		QString openError;                                                 \
		ASSERT_TRUE((f).open(file, openError)) << openError.toStdString(); \
	}

QColor background(CEditorFixture &f)
{
	const NLMISC::CRGBA c = f.window()->viewport()->core().options().Background;
	return QColor(c.R, c.G, c.B);
}

QString street()
{
	return QString(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Opening

TEST(CUTMtledIntegration, opensGeneratedModelsAndTheRepositorySample)
{
	CEditorFixture f;
	const QString obj = f.Project.writeObjModel("props/crate.obj");
	f.Project.writeGltfModel("props/pair.gltf");
	QDir().mkpath(f.Project.file("samples"));
	ASSERT_TRUE(QFile::copy(street(), f.Project.file("samples/street.max")));
	START_OR_FAIL(f);

	// Models lists the three, no file is loaded before it is selected
	QString error;
	ASSERT_TRUE(f.window()->openPath(f.Project.file("props"), error)) << error.toStdString();
	EXPECT_EQ(f.window()->modelList()->rowCount(), 2);
	EXPECT_TRUE(f.app()->documents()->documents().empty());

	OPEN_OR_FAIL(f, "props/crate.obj");
	NLMTLDOC::CDocument *crate = f.document();
	ASSERT_TRUE(crate);
	EXPECT_EQ(crate->kind(), NLMTLDOC::DocumentAssimp);
	EXPECT_EQ(f.window()->materialsPanel()->model()->rowCount(), (int)crate->topLevel().size());
	EXPECT_NE(f.material("Wood"), 0u);
	EXPECT_NE(f.material("Stone"), 0u);
	const QImage crateFrame = f.frame();
	ASSERT_FALSE(crateFrame.isNull());
	EXPECT_GT(foregroundPixels(crateFrame, background(f)), 2000) << "the crate is drawn";
	EXPECT_TRUE(f.window()->windowTitle().contains("crate.obj"));

	OPEN_OR_FAIL(f, "props/pair.gltf");
	EXPECT_NE(f.material("Red"), 0u);
	EXPECT_NE(f.material("Blue"), 0u);
	EXPECT_GT(foregroundPixels(f.frame(), background(f)), 2000);
	// the crate stays open with its stack
	EXPECT_EQ(f.app()->documents()->documents().size(), 2u);

	OPEN_OR_FAIL(f, "samples/street.max");
	EXPECT_EQ(f.document()->kind(), NLMTLDOC::DocumentMax);
	EXPECT_FALSE(f.document()->shapes().empty());
	EXPECT_GT(foregroundPixels(f.frame(), background(f)), 2000) << "the street is drawn";
	// a .max file is not saved yet: the action says why
	EXPECT_FALSE(f.window()->saveAction()->isEnabled());
	EXPECT_TRUE(f.window()->saveAction()->toolTip().contains(".max")) << f.window()->saveAction()->toolTip().toStdString();
	saveReview(f.window()->grabWindow(), "integration_street.png");
}

TEST(CUTMtledIntegration, opensCorpusFilesOfEveryKind)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	const char *files[] = { NLMTLCORPUS::Building, NLMTLCORPUS::StaticMesh, NLMTLCORPUS::Waterfall, NLMTLCORPUS::Water, NLMTLCORPUS::MultiBitmap };
	for (const char *file : files)
		COPY_OR_FAIL(f, file);
	START_OR_FAIL(f);
	for (const char *file : files)
	{
		SCOPED_TRACE(file);
		OPEN_OR_FAIL(f, file);
		NLMTLDOC::CDocument *document = f.document();
		ASSERT_TRUE(document);
		EXPECT_TRUE(document->isLoaded());
		EXPECT_FALSE(document->shapes().empty());
		EXPECT_EQ(f.window()->materialsPanel()->model()->rowCount(), (int)document->topLevel().size());
		const QImage frame = f.frame();
		EXPECT_GT(foregroundPixels(frame, background(f)), 2000) << "the model is drawn";
		saveReview(frame, QString("integration_view_%1.png").arg(QFileInfo(file).completeBaseName()));
	}
}

// ---------------------------------------------------------------------------------------------
// The crash file

TEST(CUTMtledIntegration, aFileTheLibrariesStopOnLeavesTheSessionAlive)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Crash);
	const QString obj = f.Project.writeObjModel(QFileInfo(NLMTLCORPUS::Crash).path() + "/crate.obj");
	START_OR_FAIL(f);
	QString error;
	EXPECT_FALSE(f.open(NLMTLCORPUS::Crash, error));
	const QString path = f.Project.file(NLMTLCORPUS::Crash);
	EXPECT_EQ(f.window()->modelList()->fileState(path), ModelFailed);
	EXPECT_TRUE(f.window()->modelList()->fileDetail(path).contains("stopped the probe process")) << f.window()->modelList()->fileDetail(path).toStdString();
	EXPECT_TRUE(f.window()->errorText().contains(QFileInfo(path).fileName())) << f.window()->errorText().toStdString();
	EXPECT_EQ(f.active(), (IEditorDocument *)nullptr);
	// the session goes on: the next model opens
	OPEN_OR_FAIL(f, QFileInfo(NLMTLCORPUS::Crash).path() + "/crate.obj");
	EXPECT_NE(f.material("Wood"), 0u);
}
