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
#include <QStatusBar>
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
#include "ui/multi_sub_panel.h"
#include "ui/sample_cache.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/preview_material.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/map_button.h"
#include "widgets/spinner.h"

#include "doc/document.h"
#include "doc/material_node.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include <gtest/gtest.h>
#include <nel/misc/file.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/shape.h>
#include <nel/3d/water_shape.h>
#include <nel/misc/aabbox.h>

#include "../../nel_gltf/nel_sidecar_name.h"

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

/// Every material of the shown model is listed in the Materials panel (a sub-material in the group of its
/// Multi/Sub-Object).
void expectEveryMaterialListed(CEditorFixture &f)
{
	NLMTLDOC::CDocument *document = f.document();
	ASSERT_TRUE(document);
	for (NLMTLDOC::TNodeId id : document->nodeIds())
		EXPECT_TRUE(f.window()->materialsPanel()->hasMaterial(id)) << document->node(id)->name().toStdString();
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

	// nothing loads before a file is opened
	EXPECT_TRUE(f.app()->documents()->documents().empty());

	OPEN_OR_FAIL(f, "props/crate.obj");
	NLMTLDOC::CDocument *crate = f.document();
	ASSERT_TRUE(crate);
	EXPECT_EQ(crate->kind(), NLMTLDOC::DocumentAssimp);
	expectEveryMaterialListed(f);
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
	// one scene: the crate is closed
	EXPECT_EQ(f.app()->documents()->documents().size(), 1u);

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
		expectEveryMaterialListed(f);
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
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneFailed);
	EXPECT_EQ(f.controller()->scenePath(), path);
	EXPECT_TRUE(f.controller()->sceneDetail().contains("stopped the probe process")) << f.controller()->sceneDetail().toStdString();
	EXPECT_TRUE(f.window()->errorText().contains(QFileInfo(path).fileName())) << f.window()->errorText().toStdString();
	EXPECT_EQ(f.active(), (IEditorDocument *)nullptr);
	// the session goes on: the next model opens
	OPEN_OR_FAIL(f, QFileInfo(NLMTLCORPUS::Crash).path() + "/crate.obj");
	EXPECT_NE(f.material("Wood"), 0u);
}

// ---------------------------------------------------------------------------------------------
// Saving, reverting, the disk, closing

namespace {

void editSelfIllum(CEditorFixture &f, const char *material, float value)
{
	const TMaterialId id = f.material(material);
	ASSERT_TRUE(f.controller()->selectMaterial(id));
	IMaterialEditTarget *target = f.target();
	ASSERT_TRUE(target);
	target->requestEdit(CParamKey(P_pSelfIllumAmount), CParamValue::fromFloat(value), SInteraction::single());
	f.settle(30);
}

NLMISC::CSmartPtr<NL3D::IShape> readShape(const QString &path)
{
	NLMISC::CIFile file;
	if (!file.open(path.toUtf8().constData()))
		return nullptr;
	NL3D::CShapeStream stream;
	stream.serial(file);
	return stream.getShapePointer();
}

} // namespace

TEST(CUTMtledIntegration, savesTheSidecarAndMeshExportReadsIt)
{
	CEditorFixture f;
	const QString model = f.Project.writeObjModel("props/crate.obj");
	const QString sidecar = model + ".nel.gltf";
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	editSelfIllum(f, "Wood", 0.35f);
	ASSERT_TRUE(f.window()->saveAction()->isEnabled()) << f.window()->saveAction()->toolTip().toStdString();
	EXPECT_TRUE(f.window()->isWindowModified());
	f.window()->saveAction()->trigger();
	EXPECT_TRUE(QFileInfo::exists(sidecar));
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_FALSE(f.window()->isWindowModified());
	EXPECT_FALSE(f.window()->saveAction()->isEnabled());
	// undoing past the save makes it dirty again, redoing clean
	f.window()->undoAction()->trigger();
	EXPECT_TRUE(f.active()->isDirty());
	EXPECT_TRUE(f.window()->isWindowModified());
	f.window()->redoAction()->trigger();
	EXPECT_FALSE(f.active()->isDirty());

	// loaded again by another session: the same materials
	{
		NLMTLDOC::CSession other;
		other.setProbing(false);
		QString error;
		ASSERT_TRUE(other.useProject(f.Project.root(), f.Project.graphics(), &error)) << error.toStdString();
		NLMTLDOC::CDocument *again = other.open(model, NLMTLDOC::OpenBlocking, &error);
		ASSERT_TRUE(again && again->isLoaded()) << error.toStdString();
		QString difference;
		EXPECT_TRUE(again->contentEquals(*f.document(), &difference)) << difference.toStdString();
	}
	// closed and opened again in the window: the saved value
	ASSERT_TRUE(f.controller()->closeScene());
	EXPECT_EQ(f.active(), (IEditorDocument *)nullptr);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	EXPECT_FLOAT_EQ(f.params().pSelfIllumAmount, 0.35f);

#ifdef MTLED_MESH_EXPORT_EXE
	// mesh_export builds the model with the sidecar: the edited material as the editor built it; the
	// one nobody edited (Stone) has no entry and is converted as without the sidecar
	auto exportCrate = [&](const QString &folder, bool withSidecar) -> NLMISC::CSmartPtr<NL3D::IShape> {
		QDir().mkpath(folder);
		QProcess process;
		process.setProcessChannelMode(QProcess::MergedChannels);
		QStringList arguments = QStringList() << "-d" << folder;
		if (withSidecar)
			arguments << "--materials" << sidecar;
		process.start(MTLED_MESH_EXPORT_EXE, arguments << model);
		EXPECT_TRUE(process.waitForFinished(120000));
		EXPECT_EQ(process.exitCode(), 0) << QString::fromUtf8(process.readAll()).toStdString();
		return readShape(folder + "/Crate.shape");
	};
	NLMISC::CSmartPtr<NL3D::IShape> shape = exportCrate(f.Project.scratch().filePath("mesh_export"), true);
	NLMISC::CSmartPtr<NL3D::IShape> plain = exportCrate(f.Project.scratch().filePath("mesh_export_plain"), false);
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>((NL3D::IShape *)shape);
	NL3D::CMeshBase *converted = dynamic_cast<NL3D::CMeshBase *>((NL3D::IShape *)plain);
	ASSERT_TRUE(mesh && converted);
	NLMTLDOC::CDocument *document = f.document();
	const NLMTLDOC::SDocShape *crate = nullptr;
	for (const NLMTLDOC::SDocShape &s : document->shapes())
		if (s.Name == "Crate")
			crate = &s;
	ASSERT_TRUE(crate);
	ASSERT_EQ(crate->Materials.size(), (size_t)mesh->getNbMaterial());
	for (uint m = 0; m < mesh->getNbMaterial(); ++m)
	{
		SCOPED_TRACE(m);
		if (crate->Materials[m] == (NLMTLDOC::TNodeId)f.material("Wood"))
		{
			NL3D::CMaterial built;
			ASSERT_TRUE(document->buildMaterial(crate->Materials[m], NLMTLDOC::TexturesAsExported, built));
			EXPECT_EQ(NLMTLDOC::materialBytes(built), NLMTLDOC::materialBytes(mesh->getMaterial(m)));
		}
		else
		{
			EXPECT_EQ(NLMTLDOC::materialBytes(converted->getMaterial(m)), NLMTLDOC::materialBytes(mesh->getMaterial(m)))
			    << "a material nobody edited exports as before the save";
		}
	}
#endif
}

TEST(CUTMtledIntegration, revertDropsTheEdits)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	const CMaterialParams loaded = f.params();
	const QImage before = f.frame();
	EXPECT_FALSE(f.window()->revertAction()->isEnabled());
	editSelfIllum(f, "Wood", 0.8f);
	EXPECT_GT(differingPixels(f.frame(), before), 200);
	ASSERT_TRUE(f.window()->revertAction()->isEnabled());
	f.window()->revertAction()->trigger();
	f.settle();
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_EQ(f.active()->undoStack()->count(), 0);
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	EXPECT_TRUE(f.params() == loaded);
	EXPECT_EQ(differingPixels(f.frame(), before, 0), 0);
	EXPECT_FALSE(f.window()->revertAction()->isEnabled());
}

TEST(CUTMtledIntegration, aFileChangedOnDiskShowsTheBar)
{
	CEditorFixture f;
	const QString model = f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	editSelfIllum(f, "Wood", 0.5f);
	EXPECT_FALSE(f.window()->materialPanel()->isDiskBarVisible());
	auto touch = [&model]() {
		QFile file(model);
		if (file.open(QIODevice::Append))
			file.write("# changed by another program\n");
	};
	touch();
	emit f.window()->windowActivated();
	EXPECT_TRUE(f.window()->materialPanel()->isDiskBarVisible());
	// a save does not write over it
	f.window()->saveAction()->trigger();
	EXPECT_TRUE(f.active()->isDirty());
	EXPECT_TRUE(f.window()->errorText().contains("changed on disk")) << f.window()->errorText().toStdString();
	EXPECT_FALSE(QFileInfo::exists(model + ".nel.gltf"));
	// Reload drops the edits and takes the file as it is
	clickAt(f.window()->materialPanel()->reloadButton());
	f.settle();
	EXPECT_FALSE(f.active()->isDirty()) << f.window()->errorText().toStdString();
	{
		QString what;
		EXPECT_FALSE(f.document()->changedOnDisk(&what)) << what.toStdString();
		EXPECT_FALSE(f.active()->isChangedOnDisk());
	}
	EXPECT_FALSE(f.window()->materialPanel()->isDiskBarVisible()) << f.window()->errorText().toStdString();
	// Overwrite writes the edits over it
	editSelfIllum(f, "Wood", 0.6f);
	touch();
	emit f.window()->windowActivated();
	ASSERT_TRUE(f.window()->materialPanel()->isDiskBarVisible());
	clickAt(f.window()->materialPanel()->overwriteButton());
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_FALSE(f.window()->materialPanel()->isDiskBarVisible());
	EXPECT_TRUE(QFileInfo::exists(model + ".nel.gltf"));
}

TEST(CUTMtledIntegration, aReadOnlyMaxFileMadeWritableIsReloadedForEditing)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Building);
	const QString path = f.Project.file(NLMTLCORPUS::Building);
	const QFile::Permissions writable = QFile::permissions(path);
	// the scratch copy is writable again whatever the test does, so that it can be removed
	struct SWritableAtEnd
	{
		QString Path;
		QFile::Permissions Permissions;
		~SWritableAtEnd() { QFile::setPermissions(Path, Permissions | QFile::WriteOwner | QFile::WriteUser); }
	} atEnd { path, writable };
	ASSERT_TRUE(QFile::setPermissions(path, QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther));
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_TRUE(doc);
	EXPECT_TRUE(doc->readOnly());
	EXPECT_TRUE(doc->readOnlyReason().contains("read-only on disk")) << doc->readOnlyReason().toStdString();
	TMaterialId nel = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
		if (doc->node(id)->kind() == NLMTLDOC::NodeNel && nel == 0)
			nel = id;
	ASSERT_NE(nel, 0u);
	EXPECT_FALSE(doc->canEdit(nel));
	ASSERT_TRUE(f.controller()->selectMaterial(nel));
	f.settle();
	// nothing changed yet: no bar
	emit f.window()->windowActivated();
	EXPECT_FALSE(f.window()->materialPanel()->isDiskBarVisible());
	EXPECT_FALSE(f.active()->isChangedOnDisk());

	// checked out: the window that gets the focus back offers Reload, and nothing to overwrite
	ASSERT_TRUE(QFile::setPermissions(path, writable | QFile::WriteOwner | QFile::WriteUser));
	emit f.window()->windowActivated();
	ASSERT_TRUE(f.window()->materialPanel()->isDiskBarVisible());
	EXPECT_TRUE(f.active()->isChangedOnDisk());
	EXPECT_TRUE(f.active()->isWritableAgain());
	EXPECT_FALSE(f.window()->materialPanel()->overwriteButton()->isVisibleTo(f.window()->materialPanel()));
	EXPECT_TRUE(f.window()->revertAction()->isEnabled());
	QString what;
	EXPECT_TRUE(doc->writableAgain(&what));
	EXPECT_FALSE(doc->changedOnDisk()) << "the content is the same";
	clickAt(f.window()->materialPanel()->reloadButton());
	f.settle();
	ASSERT_TRUE(waitUntil([&f]() { return f.document() && f.document()->isLoaded() && !f.document()->reloading(); }, 120000));
	doc = f.document();
	EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
	EXPECT_FALSE(f.window()->materialPanel()->isDiskBarVisible());
	EXPECT_FALSE(f.active()->isChangedOnDisk());
	// the materials take edits now
	TMaterialId again = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
		if (doc->node(id)->kind() == NLMTLDOC::NodeNel && again == 0)
			again = id;
	ASSERT_NE(again, 0u);
	EXPECT_TRUE(doc->canEdit(again));
	ASSERT_TRUE(f.controller()->selectMaterial(again));
	f.settle();
	EXPECT_TRUE(f.target()->readOnlyReason().isEmpty()) << f.target()->readOnlyReason().toStdString();
}

TEST(CUTMtledIntegration, theNameFieldOfTheMaterialPanelRenamesAMaterial)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Building);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId nel = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
		if (doc->node(id)->kind() == NLMTLDOC::NodeNel && doc->canEdit(id) && nel == 0)
			nel = id;
	ASSERT_NE(nel, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(nel));
	f.settle();
	const QString before = doc->node(nel)->name();
	QLineEdit *name = f.window()->materialPanel()->nameEdit();
	ASSERT_TRUE(name);
	EXPECT_EQ(name->text(), before);
	EXPECT_FALSE(name->isReadOnly()) << name->toolTip().toStdString();
	QUndoStack *stack = f.active()->undoStack();
	const int steps = stack->count();

	// typed and Enter: one undo step, the command of the endpoint's material.rename
	name->setFocus();
	name->selectAll();
	typeText(name, "renamed_here");
	keyClick(name, Qt::Key_Return);
	f.settle();
	EXPECT_EQ(doc->node(nel)->name(), QString("renamed_here"));
	EXPECT_EQ(stack->count(), steps + 1);
	EXPECT_EQ(stack->text(stack->count() - 1), QString("Rename '%1' to 'renamed_here'").arg(before));
	EXPECT_TRUE(f.window()->materialPanel()->title().startsWith("renamed_here")) << f.window()->materialPanel()->title().toStdString();
	EXPECT_TRUE(f.active()->isDirty());
	// the Materials grid shows the new name
	SMaterialEntry entry;
	ASSERT_TRUE(f.active()->materials()->entry(nel, entry));
	EXPECT_EQ(entry.Name, QString("renamed_here"));

	// an empty name is refused: the field shows the name the document kept, the status bar says why
	f.window()->statusBar()->clearMessage();
	name->selectAll();
	keyClick(name, Qt::Key_Delete);
	keyClick(name, Qt::Key_Return);
	f.settle();
	EXPECT_EQ(doc->node(nel)->name(), QString("renamed_here"));
	EXPECT_EQ(name->text(), QString("renamed_here"));
	EXPECT_EQ(stack->count(), steps + 1);
	EXPECT_FALSE(f.window()->statusBar()->currentMessage().isEmpty()) << "the reason of the refusal";
	QString refusal;
	EXPECT_FALSE(doc->rename(nel, QString(), &refusal));
	EXPECT_EQ(f.window()->statusBar()->currentMessage(), refusal) << refusal.toStdString();

	// Esc puts the typed name back, nothing is renamed
	name->selectAll();
	typeText(name, "dropped");
	keyClick(name, Qt::Key_Escape);
	EXPECT_EQ(name->text(), QString("renamed_here"));
	EXPECT_EQ(stack->count(), steps + 1);

	// undo: the name back, in the field too
	f.window()->undoAction()->trigger();
	f.settle();
	EXPECT_EQ(doc->node(nel)->name(), before);
	EXPECT_EQ(name->text(), before);
	EXPECT_FALSE(f.active()->isDirty());
}

TEST(CUTMtledIntegration, messagesOfAMaxFileSayWhatToDo)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Building);
	COPY_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	START_OR_FAIL(f);

	// an empty map slot of a .max file: no map yet, added in the modelling program for now
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId material = 0;
	uint empty = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		if (node->kind() != NLMTLDOC::NodeNel || !doc->canEdit(id) || material != 0)
			continue;
		for (uint s = 0; s < NumTextureSlots && material == 0; ++s)
		{
			if (node->params().Slots[s].Kind == TexMapNone)
			{
				material = id;
				empty = s;
			}
		}
	}
	ASSERT_NE(material, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.settle();
	QString reason;
	EXPECT_FALSE(f.target()->canChangeTexture(empty, STextureChange::SetFile, reason));
	EXPECT_TRUE(reason.startsWith(QString("Texture %1 has no map yet").arg(empty + 1))) << reason.toStdString();
	EXPECT_TRUE(reason.contains("added to the slot in 3ds Max")) << reason.toStdString();
	EXPECT_EQ(f.rollouts()->mapButton(empty)->toolTip(), reason);
	// a click on its button says so in the status bar (the click as the button sends it: a slot that is switched off
	// leaves its button disabled)
	f.window()->statusBar()->clearMessage();
	emit f.rollouts()->mapButton(empty)->selectRequested();
	f.settle();
	EXPECT_EQ(f.window()->statusBar()->currentMessage(), reason);

	// an animated placement: shown and played, its keys not edited yet; no timeline is promised
	OPEN_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	doc = f.document();
	TMaterialId animated = 0;
	uint slot = 0;
	int coord = -1;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		for (uint s = 0; s < NumTextureSlots && animated == 0; ++s)
		{
			for (int c = 0; c < (int)NumTexMatCoords && animated == 0; ++c)
			{
				if (node->kind() == NLMTLDOC::NodeNel && !node->params().Slots[s].Tracks[c].Keys.empty())
				{
					animated = id;
					slot = s;
					coord = c;
				}
			}
		}
	}
	ASSERT_NE(animated, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(animated));
	f.settle();
	QWidget *animatedSpinner = nullptr;
	for (int field = 0; field < (int)NumTexFields && !animatedSpinner; ++field)
	{
		if (texFieldInfo((TTexField)field).TrackCoord == coord)
			animatedSpinner = f.rollouts()->control(CParamKey(textureParam(slot), (TTexField)field));
	}
	ASSERT_TRUE(animatedSpinner);
	EXPECT_FALSE(animatedSpinner->isEnabled());
	EXPECT_TRUE(animatedSpinner->toolTip().contains("is animated in the file")) << animatedSpinner->toolTip().toStdString();
	EXPECT_TRUE(animatedSpinner->toolTip().contains("does not edit its keys yet")) << animatedSpinner->toolTip().toStdString();
	EXPECT_FALSE(animatedSpinner->toolTip().contains("timeline")) << animatedSpinner->toolTip().toStdString();
}

TEST(CUTMtledIntegration, theNameFieldSaysWhyAMaterialOfAModelFileIsNotRenamed)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	f.settle();
	QLineEdit *name = f.window()->materialPanel()->nameEdit();
	EXPECT_EQ(name->text(), QString("Wood"));
	EXPECT_TRUE(name->isReadOnly());
	EXPECT_TRUE(name->toolTip().contains("bound to its sidecar entry by its name")) << name->toolTip().toStdString();
	// typing into it does nothing
	typeText(name, "x");
	keyClick(name, Qt::Key_Return);
	EXPECT_EQ(name->text(), QString("Wood"));
	EXPECT_EQ(f.active()->undoStack()->count(), 0);
}

TEST(CUTMtledIntegration, theUnsavedEditsOfTheSceneAreAskedAboutBeforeItGoes)
{
	CEditorFixture f;
	const QString crate = f.Project.writeObjModel("props/crate.obj");
	const QString pair = f.Project.writeGltfModel("props/pair.gltf");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	editSelfIllum(f, "Wood", 0.3f);

	int asked = 0;
	QStringList files;
	CSessionController::TCloseAnswer answer = CSessionController::CloseCancel;
	f.controller()->setCloseQuestion([&](const QStringList &dirty) {
		++asked;
		files = dirty;
		return answer;
	});
	// another file, Cancel: the scene stays with its edits
	QString error;
	EXPECT_FALSE(f.window()->openFile(pair, error));
	EXPECT_EQ(asked, 1);
	EXPECT_EQ(files, QStringList() << "crate.obj");
	f.settle();
	EXPECT_EQ(f.active()->path(), crate);
	EXPECT_TRUE(f.active()->isDirty());
	// Save: the crate is written, then the other file replaces it
	answer = CSessionController::CloseSaveAll;
	OPEN_OR_FAIL(f, "props/pair.gltf");
	EXPECT_EQ(asked, 2);
	EXPECT_TRUE(QFileInfo::exists(crate + ".nel.gltf"));
	EXPECT_EQ(f.app()->documents()->documents().size(), 1u);
	editSelfIllum(f, "Red", 0.4f);

	// the window closing, Cancel: the window stays, the edits too
	answer = CSessionController::CloseCancel;
	QCloseEvent cancel;
	QApplication::sendEvent(f.window(), &cancel);
	EXPECT_FALSE(cancel.isAccepted());
	EXPECT_EQ(asked, 3);
	EXPECT_EQ(files, QStringList() << "pair.gltf");
	EXPECT_TRUE(f.app()->documents()->anyDirty());
	// Discard: closes without writing
	answer = CSessionController::CloseDiscard;
	QCloseEvent discard;
	QApplication::sendEvent(f.window(), &discard);
	EXPECT_TRUE(discard.isAccepted());
	EXPECT_EQ(asked, 4);
	EXPECT_FALSE(QFileInfo::exists(QString::fromStdString(NLGLTF::nelSidecarPathOf(pair.toStdString()))));
	// Save: written, then it closes
	answer = CSessionController::CloseSaveAll;
	QCloseEvent save;
	QApplication::sendEvent(f.window(), &save);
	EXPECT_TRUE(save.isAccepted());
	EXPECT_EQ(asked, 5);
	EXPECT_TRUE(QFileInfo::exists(QString::fromStdString(NLGLTF::nelSidecarPathOf(pair.toStdString()))));
	EXPECT_FALSE(f.app()->documents()->anyDirty());
	// nothing unsaved: no question
	QCloseEvent clean;
	QApplication::sendEvent(f.window(), &clean);
	EXPECT_TRUE(clean.isAccepted());
	EXPECT_EQ(asked, 5);
}

// ---------------------------------------------------------------------------------------------
// Animation

namespace {

/// The material of the shown model whose texture matrix is exported (animated), 0 when none.
TMaterialId animatedMaterial(CEditorFixture &f)
{
	NLMTLDOC::CDocument *doc = f.document();
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		if (node->kind() == NLMTLDOC::NodeNel && node->params().bExportTextureMatrix)
			return id;
	}
	return 0;
}

/// Frames the view on the shapes that show a material.
void frameMaterial(CEditorFixture &f, TMaterialId id)
{
	CViewportCore &core = f.window()->viewport()->core();
	NLMISC::CAABBox box;
	bool any = false;
	for (const QPair<uint32, uint> &place : f.controller()->scene()->placesOf(id))
	{
		NLMISC::CAABBox local;
		core.shape(place.first)->getAABBox(local);
		const NLMISC::CAABBox world = NLMISC::CAABBox::transformAABBox(core.instance(place.first).getMatrix(), local);
		box = any ? NLMISC::CAABBox::computeAABBoxUnion(box, world) : world;
		any = true;
	}
	if (any)
		core.frameBox(box);
}

} // namespace

TEST(CUTMtledIntegration, theWaterfallTextureMoves)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	QAction *play = f.window()->playAction();
	ASSERT_TRUE(play->isEnabled()) << play->toolTip().toStdString();
	const TMaterialId waterfall = animatedMaterial(f);
	ASSERT_NE(waterfall, 0u);
	frameMaterial(f, waterfall);
	// the water around it moves with the time of the scene on its own (its waves): out of the picture
	CViewportCore &core = f.window()->viewport()->core();
	for (uint32 id : core.instanceIds())
	{
		if (dynamic_cast<NL3D::CWaterShape *>(core.shape(id)))
			core.instance(id).hide();
	}
	CSceneBinding *scene = f.controller()->scene();
	double begin = 0.0, end = 0.0;
	ASSERT_TRUE(scene->animationRange(begin, end));
	ASSERT_GT(end, begin);
	const double length = end - begin;

	// the texture moves between two times; at the loop point it is where it started
	scene->evaluateAnimation(0.0);
	const QImage start = f.frame();
	scene->evaluateAnimation(length * 0.25);
	const QImage quarter = f.frame();
	scene->evaluateAnimation(length * 0.5);
	const QImage half = f.frame();
	EXPECT_GT(differingPixels(start, quarter), 200) << "the texture moved";
	EXPECT_GT(differingPixels(quarter, half), 200) << "and moves on";
	scene->evaluateAnimation(length);
	EXPECT_EQ(differingPixels(f.frame(), start, 0), 0) << "the loop point";
	saveReview(quarter, "integration_waterfall_quarter.png");

	// Play: the frames follow the clock; Stop puts the start back
	play->setChecked(true);
	EXPECT_TRUE(scene->isAnimationPlaying());
	const QImage first = f.frame();
	f.settle(qMax(200, (int)(length * 250.0)));
	EXPECT_GT(differingPixels(first, f.frame()), 200) << "playing moves the texture";
	play->setChecked(false);
	EXPECT_FALSE(scene->isAnimationPlaying());
	const QImage stopped = f.frame();
	EXPECT_EQ(differingPixels(stopped, start, 0), 0) << "stopped at the start";
	saveReview(start, "integration_waterfall_start.png");
	saveReview(stopped, "integration_waterfall_stopped.png");
}

TEST(CUTMtledIntegration, aModelWithoutAnimationCannotPlay)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	EXPECT_FALSE(f.window()->playAction()->isEnabled());
	EXPECT_FALSE(f.window()->playAction()->toolTip().isEmpty());
	double begin = 0.0, end = 0.0;
	EXPECT_FALSE(f.controller()->scene()->animationRange(begin, end));
}

// ---------------------------------------------------------------------------------------------
// Water

TEST(CUTMtledIntegration, waterEditsShowInTheView)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Water);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Water);
	NLMTLDOC::CDocument *doc = f.document();
	int waterShape = -1;
	for (size_t s = 0; s < doc->shapes().size() && waterShape < 0; ++s)
		if (doc->waterMaterial((int)s) != NLMTLDOC::NoNode)
			waterShape = (int)s;
	ASSERT_GE(waterShape, 0);
	const TMaterialId material = doc->waterMaterial(waterShape);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	// the view shows the shape made from the parameters, with the files the path rules find
	CSceneBinding *scene = f.controller()->scene();
	CViewportCore &core = f.window()->viewport()->core();
	const uint32 instance = scene->instanceOfNode((quint32)waterShape + 1);
	ASSERT_NE(instance, 0u);
	NL3D::CWaterShape *shown = dynamic_cast<NL3D::CWaterShape *>(core.shape(instance));
	ASSERT_TRUE(shown);
	EXPECT_NE(shown, (NL3D::IShape *)doc->shapes()[waterShape].Shape) << "a shape of the view's own";
	EXPECT_TRUE(dynamic_cast<CPreviewTextureFile *>(shown->getHeightMap(1)) || dynamic_cast<CPlaceholderTexture *>(shown->getHeightMap(1))
	    || dynamic_cast<CPreviewMultiTexture *>(shown->getHeightMap(1)));
	EXPECT_TRUE(f.target()->problems().filter("not built").isEmpty()) << f.target()->problems().join("\n").toStdString();

	// the sample shows the environment map of the water, not its stages modulated to black
	{
		SMaterialEntry entry;
		ASSERT_TRUE(f.active()->materials()->entry(material, entry));
		CSampleCache *cache = f.controller()->samples();
		cache->sample(material, entry.Revision, 64);
		cache->flush();
		const QImage sample = cache->sample(material, entry.Revision, 64).convertToFormat(QImage::Format_RGB32);
		ASSERT_FALSE(sample.isNull());
		// the middle of the sphere
		const QColor middle = sample.pixelColor(sample.width() / 2, sample.height() / 2);
		EXPECT_GT(middle.red() + middle.green() + middle.blue(), 60) << "the water's sample is near black";
	}

	// an edit of the bump map's scale reaches the view's shape
	const float before = shown->getHeightMapScale(1).x;
	f.target()->requestEdit(CParamKey(P_fBumpUScale), CParamValue::fromFloat(before * 3.f + 0.5f), SInteraction::single());
	f.settle();
	NL3D::CWaterShape *edited = dynamic_cast<NL3D::CWaterShape *>(core.shape(scene->instanceOfNode((quint32)waterShape + 1)));
	ASSERT_TRUE(edited);
	EXPECT_FLOAT_EQ(edited->getHeightMapScale(1).x, before * 3.f + 0.5f);
	// a required map switched off: no water, and the panel says why
	QString refused;
	QObject::connect(f.target(), &IMaterialEditTarget::editRefused, [&refused](const QString &reason) { refused = reason; });
	f.target()->requestEdit(CParamKey(enableSlotParam(5)), CParamValue::fromBool(false), SInteraction::single());
	f.settle();
	EXPECT_TRUE(refused.isEmpty()) << refused.toStdString();
	EXPECT_FALSE(f.params().Slots[5].Enabled);
	EXPECT_EQ(scene->instanceOfNode((quint32)waterShape + 1), 0u);
	EXPECT_FALSE(f.target()->problems().filter("not built").isEmpty());
	// undone: the water is back as loaded
	f.window()->undoAction()->trigger();
	f.window()->undoAction()->trigger();
	f.settle();
	edited = dynamic_cast<NL3D::CWaterShape *>(core.shape(scene->instanceOfNode((quint32)waterShape + 1)));
	ASSERT_TRUE(edited);
	EXPECT_FLOAT_EQ(edited->getHeightMapScale(1).x, before);
	saveReview(f.window()->grabWindow(), "integration_water.png");
}
