/**
 * \file ut_mtled_session.test.cpp
 * \brief The window with a session of models: opening, the undo stacks, the dirty marks, saving,
 * reverting, the question on closing, a file changed on disk, the Materials grid, the
 * Multi/Sub-Object panel and the sample cache.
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
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QThread>
#include <QUndoGroup>
#include <QUndoStack>

#include "editor_settings.h"
#include "project.h"
#include "test_events.h"
#include "test_tree.h"
#include "theme.h"
#include "ui/main_window.h"
#include "ui/material_list_model.h"
#include "ui/material_panel.h"
#include "ui/notice_bar.h"
#include "ui/materials_panel.h"
#include "memory_document.h"
#include "ui/multi_sub_panel.h"
#include "ui/node_page.h"
#include "ui/note_list.h"
#include "ui/sample_cache.h"
#include "ui/scene_panel.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"
#include "widgets/spinner.h"
#include "widgets/tabbed_panel.h"

#include <gtest/gtest.h>

using namespace NLMTL;

namespace {

/// A window on a memory session with the demo document prepared for two models of the test project.
class CSessionFixture
{
public:
	CSessionFixture()
	    : m_Store(m_Scratch.filePath("settings.ini"), QSettings::IniFormat)
	    , m_Settings(&m_Store)
	    , Window(&m_Settings, ViewportOpenGl)
	{
		makeTestProject(m_Scratch);
		PathA = m_Scratch.filePath("project/graphics/characters/fyros/fy_hof_armor.max");
		PathB = m_Scratch.filePath("project/graphics/characters/fyros/tree.obj");
		A = createDemoDocument(PathA);
		B = createDemoDocument(PathB);
		Session.addDocument(A);
		Session.addDocument(B);
		Window.setSession(&Session);
		// Revert and Reload drop the edits without the question (the tests of the question set their own)
		if (controller())
		{
			controller()->setRevertQuestion([this](const QString &, int) {
				++RevertQuestions;
				return RevertAnswer;
			});
			// the question about the unsaved edits of the scene, never a dialog
			controller()->setCloseQuestion([this](const QStringList &files) {
				++CloseQuestions;
				AskedFiles = files;
				return CloseAnswer;
			});
		}
		Window.setProject(CProject::stated(m_Scratch.filePath("project"), QString()));
		Window.resize(1280, 800);
		Window.show();
		processEvents();
	}

	CSessionController *controller() const { return Window.controller(); }
	/// As File > Open; the question about unsaved edits answers Discard unless a test sets it
	bool open(const QString &path)
	{
		QString error;
		if (!Window.openFile(path, error))
			return false;
		processEvents(6);
		return controller()->activeDocument() && controller()->activeDocument()->path() == path;
	}
	const CScratchDir &scratch() const { return m_Scratch; }

private:
	CScratchDir m_Scratch;
	QSettings m_Store;
	CEditorSettings m_Settings;

public:
	CMemorySession Session;
	CMainWindow Window;
	QString PathA;
	QString PathB;
	CMemoryDocument *A = nullptr;
	CMemoryDocument *B = nullptr;
	int RevertQuestions = 0;
	bool RevertAnswer = true;
	int CloseQuestions = 0;
	QStringList AskedFiles;
	CSessionController::TCloseAnswer CloseAnswer = CSessionController::CloseDiscard;
};

void editDiffuse(CMemoryDocument *document, float red)
{
	IMaterialEditTarget *target = document->materials()->editTarget(document->findMaterial("stone_wall"));
	target->requestEdit(CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(red, 0.f, 0.f)), SInteraction::single());
}

} // namespace

TEST(CUTMtledSession, openingAFileReplacesTheScene)
{
	CSessionFixture f;
	QString error;
	ASSERT_TRUE(f.Window.openFile(f.PathA, error)) << error.toStdString();
	// opening is in the background: the scene loads first, the document comes from the event loop
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneLoading);
	EXPECT_EQ(f.controller()->activeDocument(), (IEditorDocument *)nullptr);
	EXPECT_EQ(f.Window.viewportArea()->currentWidget(), f.Window.startPage());
	processEvents(6);
	ASSERT_EQ(f.controller()->activeDocument(), (IEditorDocument *)f.A);
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneOpen);
	EXPECT_EQ(f.Window.materialsPanel()->sectionMaterials(CMaterialsPanel::SectionOnNodes).size(), 9);
	EXPECT_EQ(f.Window.undoGroup()->activeStack(), f.A->undoStack());
	EXPECT_TRUE(f.Window.windowTitle().contains("fy_hof_armor.max"));
	EXPECT_FALSE(f.Window.isWindowModified());
	EXPECT_TRUE(f.Window.closeSceneAction()->isEnabled());

	// an edit: dirty in the title bar, Save enabled
	EXPECT_FALSE(f.Window.saveAction()->isEnabled());
	editDiffuse(f.A, 1.f);
	EXPECT_TRUE(f.Window.isWindowModified());
	EXPECT_TRUE(f.Window.saveAction()->isEnabled());
	EXPECT_TRUE(f.Window.revertAction()->isEnabled());

	// another file with unsaved edits: the question; Cancel keeps the scene with its edits
	f.CloseAnswer = CSessionController::CloseCancel;
	error.clear();
	EXPECT_FALSE(f.Window.openFile(f.PathB, error));
	EXPECT_TRUE(error.isEmpty()) << error.toStdString();
	EXPECT_EQ(f.CloseQuestions, 1);
	EXPECT_EQ(f.AskedFiles, QStringList() << "fy_hof_armor.max");
	processEvents(6);
	EXPECT_EQ(f.controller()->activeDocument(), (IEditorDocument *)f.A);
	EXPECT_TRUE(f.A->isDirty());
	EXPECT_EQ(f.Window.undoGroup()->activeStack(), f.A->undoStack());

	// Save writes it and goes on
	f.CloseAnswer = CSessionController::CloseSaveAll;
	ASSERT_TRUE(f.open(f.PathB));
	EXPECT_EQ(f.CloseQuestions, 2);
	EXPECT_EQ(f.A->saveCount(), 1);
	// one scene: the other file is closed, the undo history is the new scene's alone
	EXPECT_EQ(f.Session.document(f.PathA), (IEditorDocument *)nullptr);
	EXPECT_EQ(f.Session.documents().size(), 1);
	EXPECT_EQ(f.Window.undoGroup()->activeStack(), f.B->undoStack());
	EXPECT_EQ(f.Window.undoGroup()->stacks().size(), 1);
	EXPECT_FALSE(f.Window.isWindowModified());

	// Discard drops the edits
	editDiffuse(f.B, 0.3f);
	f.CloseAnswer = CSessionController::CloseDiscard;
	ASSERT_TRUE(f.open(f.PathA));
	EXPECT_EQ(f.CloseQuestions, 3);
	EXPECT_EQ(f.B->saveCount(), 0);
	// the file of the scene asked for again: as it is, no question
	ASSERT_TRUE(f.open(f.PathA));
	EXPECT_EQ(f.CloseQuestions, 3);

	// Close Scene: no scene, the start page
	f.Window.closeSceneAction()->trigger();
	processEvents();
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneNone);
	EXPECT_EQ(f.controller()->activeDocument(), (IEditorDocument *)nullptr);
	EXPECT_EQ(f.Session.documents().size(), 0);
	EXPECT_TRUE(f.Window.undoGroup()->stacks().isEmpty());
	EXPECT_FALSE(f.Window.closeSceneAction()->isEnabled());
	f.Window.setSession(nullptr);
}

TEST(CUTMtledSession, aFileThatIsNoModelIsRefusedAndTheSceneStays)
{
	CSessionFixture f;
	ASSERT_TRUE(f.open(f.PathA));
	QString error;
	EXPECT_FALSE(f.Window.openFile(f.scratch().filePath("project/graphics/characters/fyros/notes.txt"), error));
	EXPECT_TRUE(error.contains("not a model file")) << error.toStdString();
	EXPECT_FALSE(f.Window.openFile(f.scratch().filePath("project/graphics/missing.max"), error));
	EXPECT_TRUE(error.contains("not a file")) << error.toStdString();
	EXPECT_EQ(f.controller()->activeDocument(), (IEditorDocument *)f.A);
	EXPECT_EQ(f.CloseQuestions, 0);
	f.Window.setSession(nullptr);
}

TEST(CUTMtledSession, aModelThatCannotBeOpenedLeavesNoScene)
{
	CSessionFixture f;
	const QString path = f.scratch().filePath("project/graphics/characters/fyros/fy_cape.fbx");
	f.Session.setLoadFailure(path, "the importer does not read this file");
	ASSERT_TRUE(f.open(f.PathA));
	ASSERT_FALSE(f.open(path));
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneFailed);
	EXPECT_EQ(f.controller()->scenePath(), path);
	EXPECT_TRUE(f.controller()->sceneDetail().contains("does not read")) << f.controller()->sceneDetail().toStdString();
	EXPECT_TRUE(f.Window.errorText().contains("fy_cape.fbx"));
	EXPECT_EQ(f.controller()->activeDocument(), (IEditorDocument *)nullptr);
	// the start page says why, Open Recent still lists it
	EXPECT_EQ(f.Window.viewportArea()->currentWidget(), f.Window.startPage());
	EXPECT_TRUE(f.Window.startTitle()->text().contains("did not open")) << f.Window.startTitle()->text().toStdString();
	EXPECT_TRUE(f.Window.startMessage().contains("does not read"));
	EXPECT_EQ(QDir::fromNativeSeparators(f.Window.recentMenu()->actions().first()->data().toString()), path);
	f.Window.setSession(nullptr);
}

TEST(CUTMtledSession, aReadOnlyReasonIsALineWithTheWholeTextBehindIt)
{
	CSessionFixture f;
	ASSERT_TRUE(f.open(f.PathA));
	const TMaterialId locked = f.A->findMaterial("locked_trim");
	const QString file = QDir::toNativeSeparators(f.scratch().filePath("project/graphics/characters/fyros/fy_hof_armor.max"));
	const QString elsewhere = QDir::toNativeSeparators(f.scratch().filePath("project/leveldesign/notes.txt"));
	const QString reason = QString("'%1' is read-only on disk (see '%2').").arg(file, elsewhere);
	f.A->setReadOnly(locked, reason);
	ASSERT_TRUE(f.controller()->selectMaterial(locked));
	// the text of the panel for the endpoint is the one behind the line
	EXPECT_EQ(reason.toStdString(), f.Window.materialPanel()->messageText().toStdString());
	// the line of the panel names the file alone
	const CNoteList *message = f.Window.materialPanel()->noteList();
	ASSERT_EQ(message->lines().size(), 1);
	EXPECT_EQ(message->lines()[0], QString("'fy_hof_armor.max' is read-only on disk"));
	EXPECT_EQ(message->lineLevel(0), ProblemWarning);
	EXPECT_TRUE(message->lineToolTip(0).contains(file)) << message->lineToolTip(0).toStdString();
	// the header says where the material is used
	QLabel *use = f.Window.materialPanel()->findChild<QLabel *>("materialUse");
	ASSERT_TRUE(use);
	ASSERT_TRUE(f.controller()->selectMaterial(f.A->findMaterial("stone_wall")));
	EXPECT_EQ(use->text(), QString("On 1 node")) << use->text().toStdString();
	f.Window.setSession(nullptr);
}

// The texture set of the toolbar is the one of the scene shown and of the view
TEST(CUTMtledSession, theTextureSetReachesTheView)
{
	CSessionFixture f;
	ASSERT_TRUE(f.open(f.PathA));
	f.Window.textureSetCombo()->setCurrentIndex(3);
	EXPECT_EQ(3u, f.controller()->scene()->textureSet());
	EXPECT_EQ(3u, f.Window.viewport()->core().textureSet());
	f.Window.setSession(nullptr);
}

TEST(CUTMtledSession, saveAndRevert)
{
	CSessionFixture f;
	ASSERT_TRUE(f.open(f.PathA));
	editDiffuse(f.A, 0.5f);
	ASSERT_TRUE(f.Window.saveAction()->isEnabled());
	f.Window.saveAction()->trigger();
	EXPECT_EQ(f.A->saveCount(), 1);
	EXPECT_FALSE(f.A->isDirty());
	EXPECT_FALSE(f.Window.saveAction()->isEnabled());
	EXPECT_FALSE(f.Window.isWindowModified());

	// undoing past the save makes it dirty again
	f.Window.undoAction()->trigger();
	EXPECT_TRUE(f.A->isDirty());

	// a backend that cannot save: disabled, with the reason
	f.A->setSaveRefusal("this file version opens read-only");
	editDiffuse(f.A, 0.25f);
	EXPECT_FALSE(f.Window.saveAction()->isEnabled());
	EXPECT_TRUE(f.Window.saveAction()->toolTip().contains("read-only"));
	f.A->setSaveRefusal(QString());

	// revert: loaded again, the stack cleared, the panels follow
	f.controller()->selectMaterial(f.A->findMaterial("stone_wall"));
	f.Window.revertAction()->trigger();
	EXPECT_EQ(f.A->revertCount(), 1);
	EXPECT_FALSE(f.A->isDirty());
	EXPECT_EQ(f.A->undoStack()->count(), 0);
	EXPECT_FLOAT_EQ(f.A->params(f.A->findMaterial("stone_wall"))->cDiffuse.R, 0.62f);
	f.Window.setSession(nullptr);
}

TEST(CUTMtledSession, closingAsksAboutTheUnsavedEditsOfTheScene)
{
	CSessionFixture f;
	ASSERT_TRUE(f.open(f.PathA));
	editDiffuse(f.A, 0.3f);
	ASSERT_TRUE(f.open(f.PathB));
	editDiffuse(f.B, 0.4f);

	int asked = 0;
	QStringList files;
	CSessionController::TCloseAnswer answer = CSessionController::CloseCancel;
	f.controller()->setCloseQuestion([&](const QStringList &dirty) {
		++asked;
		files = dirty;
		return answer;
	});
	QCloseEvent cancel;
	QApplication::sendEvent(&f.Window, &cancel);
	EXPECT_FALSE(cancel.isAccepted());
	EXPECT_EQ(asked, 1);
	EXPECT_EQ(files, QStringList() << "tree.obj");

	answer = CSessionController::CloseSaveAll;
	QCloseEvent save;
	QApplication::sendEvent(&f.Window, &save);
	EXPECT_TRUE(save.isAccepted());
	EXPECT_EQ(asked, 2);
	// the scene before was closed with its edits dropped (the fixture's answer), the scene is saved
	EXPECT_EQ(f.A->saveCount(), 0);
	EXPECT_EQ(f.B->saveCount(), 1);

	// nothing unsaved: no question
	QCloseEvent clean;
	QApplication::sendEvent(&f.Window, &clean);
	EXPECT_TRUE(clean.isAccepted());
	EXPECT_EQ(asked, 2);

	editDiffuse(f.B, 0.9f);
	answer = CSessionController::CloseDiscard;
	QCloseEvent discard;
	QApplication::sendEvent(&f.Window, &discard);
	EXPECT_TRUE(discard.isAccepted());
	EXPECT_EQ(f.B->saveCount(), 1);
	f.Window.setSession(nullptr);
}

TEST(CUTMtledSession, aFileChangedOnDiskShowsTheBar)
{
	CSessionFixture f;
	ASSERT_TRUE(f.open(f.PathA));
	EXPECT_FALSE(f.Window.fileNotices()->hasNotice("diskNotice"));
	editDiffuse(f.A, 0.3f);
	f.A->simulateDiskChange(true);
	emit f.Window.windowActivated();
	EXPECT_TRUE(f.Window.fileNotices()->hasNotice("diskNotice"));
	// a save does not write over it
	f.Window.saveAction()->trigger();
	EXPECT_EQ(f.A->saveCount(), 0);
	EXPECT_TRUE(f.Window.errorText().contains("changed on disk"));
	// Overwrite writes the edits
	clickAt(f.Window.fileNotices()->row("diskNotice")->button("overwriteButton"));
	EXPECT_EQ(f.A->saveCount(), 1);
	EXPECT_FALSE(f.Window.fileNotices()->hasNotice("diskNotice"));
	// Reload drops them
	editDiffuse(f.A, 0.6f);
	f.A->simulateDiskChange(true);
	emit f.Window.windowActivated();
	ASSERT_TRUE(f.Window.fileNotices()->hasNotice("diskNotice"));
	// the edits go only once the question is answered with yes
	f.RevertAnswer = false;
	clickAt(f.Window.fileNotices()->row("diskNotice")->button("reloadButton"));
	EXPECT_EQ(f.RevertQuestions, 1);
	EXPECT_EQ(f.A->revertCount(), 0);
	EXPECT_TRUE(f.A->isDirty());
	f.RevertAnswer = true;
	clickAt(f.Window.fileNotices()->row("diskNotice")->button("reloadButton"));
	EXPECT_EQ(f.RevertQuestions, 2);
	EXPECT_EQ(f.A->revertCount(), 1);
	EXPECT_FALSE(f.A->isDirty());
	EXPECT_FALSE(f.Window.fileNotices()->hasNotice("diskNotice"));
	f.Window.setSession(nullptr);
}

TEST(CUTMtledSession, gridAndMultiSubObjectSelection)
{
	CSessionFixture f;
	ASSERT_TRUE(f.open(f.PathA));
	CMaterialsPanel *grid = f.Window.materialsPanel();
	CMultiSubPanel *multi = f.controller()->multiSubPanel();
	const TMaterialId stone = f.A->findMaterial("stone_wall");
	const TMaterialId building = f.A->findMaterial("building");
	const QVector<TMaterialId> parts = f.A->subMaterialIds(building);

	// a material of the grid: the Material panel shows it, no Multi/Sub-Object panel
	ASSERT_TRUE(grid->selectMaterial(stone));
	EXPECT_EQ(f.controller()->editedMaterial(), stone);
	EXPECT_EQ(f.Window.materialPanel()->title(), QString("stone_wall"));
	EXPECT_FALSE(f.Window.isMultiSubVisible());

	// the keyboard moves through the grid
	CSampleGridView *plain = grid->grids().first();
	plain->setFocus();
	keyClick(plain, Qt::Key_Right);
	EXPECT_EQ(f.controller()->editedMaterial(), f.A->findMaterial("glass"));

	// a Multi/Sub-Object: its panel with the slots, the first one edited
	ASSERT_TRUE(grid->selectMaterial(building));
	EXPECT_TRUE(f.Window.isMultiSubVisible());
	ASSERT_EQ(multi->rowCount(), 3);
	EXPECT_EQ(multi->selectedSlot(), 0);
	EXPECT_EQ(f.controller()->editedMaterial(), parts[0]);
	EXPECT_EQ(multi->idLabel(2)->text(), QString("3"));
	EXPECT_EQ(multi->slotButton(1)->text(), QString("door_wood (NeL Material)"));
	EXPECT_TRUE(f.Window.materialPanel()->title().contains("building"));
	// the count takes edits only when the document can change the structure
	EXPECT_EQ(multi->countSpinner()->value(), 3.0);
	EXPECT_FALSE(multi->countSpinner()->isEnabled());
	EXPECT_FALSE(multi->countSpinner()->toolTip().isEmpty());
	EXPECT_FALSE(multi->enableCheck(0)->isEnabled());

	// a slot's button selects its sub-material
	clickAt(multi->slotButton(2));
	EXPECT_EQ(multi->selectedSlot(), 2);
	EXPECT_TRUE(multi->slotButton(2)->isChecked());
	EXPECT_FALSE(multi->slotButton(0)->isChecked());
	EXPECT_EQ(f.controller()->editedMaterial(), parts[2]);
	EXPECT_EQ(f.Window.materialPanel()->title(), QString("window_trim (building, ID 3)"));

	// a sub-material in a slot of its own in the group of its Multi/Sub-Object: the same material, its place in
	// the Multi/Sub-Object panel
	ASSERT_TRUE(grid->selectMaterial(stone));
	ASSERT_TRUE(f.controller()->selectMaterial(parts[1]));
	quint64 selected = 0;
	ASSERT_TRUE(grid->selectedMaterial(selected));
	EXPECT_EQ(selected, parts[1]);
	EXPECT_TRUE(f.Window.isMultiSubVisible());
	EXPECT_EQ(multi->selectedSlot(), 1);
	EXPECT_EQ(f.controller()->editedMaterial(), parts[1]);
	const QList<QPair<CSampleGridView *, int>> places = grid->placesOf(parts[1]);
	ASSERT_EQ(places.size(), 1);
	EXPECT_EQ(places.first().first->parentWidget(), grid->groupOf(building));
	EXPECT_EQ(places.first().first->slotModel()->data(places.first().first->slotModel()->index(places.first().second), CMaterialListModel::SubIdRole).toInt(), 2);
	EXPECT_TRUE(places.first().first->selectionModel()->isSelected(places.first().first->slotModel()->index(places.first().second)));

	// the marks of the slots in the grid
	CMaterialListModel *model = plain->slotModel();
	CMaterialListModel *group = grid->placesOf(building).first().first->slotModel();
	EXPECT_TRUE(group->data(group->index(group->rowOfMaterial(building)), CMaterialListModel::MultiSubRole).toBool());
	EXPECT_EQ(group->rowOfMaterial(building), 0) << "the Multi/Sub-Object first in its group";
	EXPECT_EQ(model->rowOfMaterial(building), -1);
	EXPECT_TRUE(model->data(model->index(model->rowOfMaterial(f.A->findMaterial("locked_trim"))), CMaterialListModel::ReadOnlyRole).toBool());
	EXPECT_TRUE(model->data(model->index(model->rowOfMaterial(f.A->findMaterial("legacy_standard"))), CMaterialListModel::ReadOnlyRole).toBool());
	EXPECT_FALSE(model->data(model->index(model->rowOfMaterial(stone)), CMaterialListModel::ReadOnlyRole).toBool());

	// structural editing: the count and the switches take edits
	f.A->setStructureEditable(true);
	ASSERT_TRUE(grid->selectMaterial(stone));
	ASSERT_TRUE(grid->selectMaterial(building));
	EXPECT_TRUE(multi->countSpinner()->isEnabled());
	EXPECT_TRUE(multi->enableCheck(1)->isEnabled());
	clickAt(multi->enableCheck(1), QPoint(6, multi->enableCheck(1)->height() / 2));
	EXPECT_EQ(f.A->requests().last().Kind, SEditRequest::KindSubMaterialEnabled);
	EXPECT_EQ(f.A->requests().last().SubSlot, 1);
	EXPECT_FALSE(f.A->requests().last().SubEnabled);
	f.Window.setSession(nullptr);
}

// The slots of a Multi/Sub-Object show at the right of the samples, in the Materials tab, while a Multi/Sub-Object is concerned,
// and go when none is: the samples take the whole width then. The selected sample stays in sight when the samples get narrower.
TEST(CUTMtledSession, multiSubObjectShowsBesideTheSamples)
{
	CSessionFixture f;
	ASSERT_TRUE(f.open(f.PathA));
	CMaterialsPanel *grid = f.Window.materialsPanel();
	QSplitter *split = f.Window.materialsSplitter();
	QWidget *multiFrame = f.Window.findChild<QWidget *>("multiSubPanel");
	QWidget *samplesFrame = f.Window.findChild<QWidget *>("materialsPanel");
	ASSERT_TRUE(multiFrame && samplesFrame);
	EXPECT_EQ(split->widget(0), samplesFrame);
	EXPECT_EQ(split->widget(1), multiFrame);
	EXPECT_EQ(f.Window.bottomTabsPanel()->currentPage(), (QWidget *)split) << "the Materials tab is the one shown";
	EXPECT_TRUE(samplesFrame->isAncestorOf(grid));
	const QSize view = f.Window.viewportArea()->size();

	ASSERT_TRUE(grid->selectMaterial(f.A->findMaterial("stone_wall")));
	processEvents();
	EXPECT_FALSE(f.Window.isMultiSubVisible());
	EXPECT_FALSE(multiFrame->isVisible());
	EXPECT_EQ(samplesFrame->width(), split->width());

	const TMaterialId building = f.A->findMaterial("building");
	ASSERT_TRUE(grid->selectMaterial(building));
	processEvents();
	EXPECT_TRUE(f.Window.isMultiSubVisible());
	EXPECT_TRUE(multiFrame->isVisible());
	EXPECT_TRUE(multiFrame->isAncestorOf(f.controller()->multiSubPanel()));
	// at the right of the samples, at the same height, a handle between them
	EXPECT_EQ(multiFrame->mapTo(split, QPoint(0, 0)).x(), samplesFrame->width() + split->handleWidth());
	EXPECT_EQ(multiFrame->height(), samplesFrame->height());
	EXPECT_EQ(samplesFrame->width() + split->handleWidth() + multiFrame->width(), split->width());
	EXPECT_GT(samplesFrame->width(), multiFrame->width()) << "the samples keep the larger part";
	EXPECT_EQ(f.Window.viewportArea()->size(), view) << "the view keeps its size";
	// the sample selected is in sight
	const QList<QPair<CSampleGridView *, int>> places = grid->placesOf(building);
	ASSERT_FALSE(places.isEmpty());
	const QRect cell = places.first().first->visualRect(places.first().first->slotModel()->index(places.first().second));
	const QRect inViewport(places.first().first->mapTo(grid->scrollArea()->viewport(), cell.topLeft()), cell.size());
	EXPECT_TRUE(grid->scrollArea()->viewport()->rect().intersects(inViewport)) << "the selected sample went out of sight";

	// a slot of it is still its Multi/Sub-Object: the slots stay; another material: they go
	clickAt(f.controller()->multiSubPanel()->slotButton(1));
	EXPECT_TRUE(f.Window.isMultiSubVisible());
	ASSERT_TRUE(grid->selectMaterial(f.A->findMaterial("glass")));
	processEvents();
	EXPECT_FALSE(f.Window.isMultiSubVisible());
	EXPECT_FALSE(multiFrame->isVisible());
	EXPECT_EQ(samplesFrame->width(), split->width());
	f.Window.setSession(nullptr);
}

namespace {

/// The lightness (0 to 255) of a pixel of a widget as it is drawn.
int lightnessAt(QWidget *widget, const QPoint &at)
{
	return widget->grab().toImage().pixelColor(at).lightness();
}

/// The grounds of the panels that have colours of their own, in a window with a Multi/Sub-Object selected: the start page is
/// not shown then, so it is looked at before the scene opens (startPage).
struct SGrounds
{
	int StartPage = -1;
	int Samples = -1;
	int Group = -1;
	int MultiSubRow = -1;
};

int startPageGround(CSessionFixture &f)
{
	return lightnessAt(f.Window.startPage(), QPoint(3, 3));
}

void groundsOf(CSessionFixture &f, SGrounds &grounds)
{
	CMaterialsPanel *grid = f.Window.materialsPanel();
	const TMaterialId building = f.A->findMaterial("building");
	// the ground of the samples: a corner of the first grid, beyond its last slot
	CSampleGridView *plain = grid->grids().first();
	grounds.Samples = lightnessAt(plain->viewport(), QPoint(plain->viewport()->width() - 2, plain->viewport()->height() - 2));
	// the frame of the group of a Multi/Sub-Object, inside its right edge
	QFrame *group = grid->groupOf(building);
	ASSERT_TRUE(group != nullptr);
	grounds.Group = lightnessAt(group, QPoint(group->width() - 3, group->height() / 2));
	// a row of the Multi/Sub-Object panel that is not the selected one, at its left edge
	CMultiSubPanel *multi = f.controller()->multiSubPanel();
	ASSERT_GE(multi->rowCount(), 2);
	const int other = multi->selectedSlot() == 0 ? 1 : 0;
	QWidget *row = multi->idLabel(other)->parentWidget();
	grounds.MultiSubRow = lightnessAt(row, QPoint(1, row->height() / 2));
}

void expectGrounds(const SGrounds &grounds, bool dark, const char *what)
{
	SCOPED_TRACE(what);
	const int values[4] = { grounds.StartPage, grounds.Samples, grounds.Group, grounds.MultiSubRow };
	const char *names[4] = { "the start page", "the ground of the samples", "the frame of a group", "a row of the Multi/Sub-Object panel" };
	for (int i = 0; i < 4; ++i)
	{
		if (values[i] < 0)
			continue;
		if (dark)
			EXPECT_LT(values[i], 100) << names[i] << " is light in the dark theme";
		else
			EXPECT_GT(values[i], 160) << names[i] << " is dark in the light theme";
	}
}

} // namespace

// The panels with colours of their own (the start page, the ground of the samples, the frames of their groups, the rows of
// the Multi/Sub-Object panel) take them from the theme in force: in a window made in the theme, and in a window that is
// given the theme later, either way round
TEST(CUTMtledSession, thePanelsTakeTheColoursOfAThemeChosenLater)
{
	for (int startedDark = 0; startedDark < 2; ++startedDark)
	{
		SCOPED_TRACE(startedDark ? "made in the dark theme" : "made in the light theme");
		applyTheme(startedDark ? ThemeDark : ThemeLight);
		{
			CSessionFixture f;
			SGrounds made, switched, back;
			made.StartPage = startPageGround(f);
			// the other theme, and back, before a scene is open: the start page
			applyTheme(startedDark ? ThemeLight : ThemeDark);
			processEvents();
			switched.StartPage = startPageGround(f);
			applyTheme(startedDark ? ThemeDark : ThemeLight);
			processEvents();
			back.StartPage = startPageGround(f);

			ASSERT_TRUE(f.open(f.PathA));
			ASSERT_TRUE(f.Window.materialsPanel()->selectMaterial(f.A->findMaterial("building")));
			processEvents();
			ASSERT_TRUE(f.Window.isMultiSubVisible());
			groundsOf(f, made);
			expectGrounds(made, startedDark != 0, "as the window was made");

			applyTheme(startedDark ? ThemeLight : ThemeDark);
			processEvents();
			groundsOf(f, switched);
			expectGrounds(switched, startedDark == 0, "after the other theme was chosen");

			applyTheme(startedDark ? ThemeDark : ThemeLight);
			processEvents();
			groundsOf(f, back);
			expectGrounds(back, startedDark != 0, "after its first theme was chosen again");
			f.Window.setSession(nullptr);
		}
	}
	applyTheme(ThemeSystem);
}

// The tab of the panel at the right follows the list used last: a node chosen in the Scene panel shows Node, a material
// chosen in the Materials panel shows Material
TEST(CUTMtledSession, theTabAtTheRightFollowsTheListUsedLast)
{
	CSessionFixture f;
	ASSERT_TRUE(f.open(f.PathA));
	NLMTLUI::CTabbedPanel *tabs = f.Window.editTabs();
	EXPECT_EQ(tabs->currentName(), QString("material"));
	IEditorScene *scene = f.controller()->activeScene();
	ASSERT_TRUE(scene != nullptr);
	const std::vector<quint32> nodes = scene->nodeIds();
	ASSERT_FALSE(nodes.empty());
	emit f.Window.scenePanel()->nodesSelected(std::vector<quint32>(1, nodes.front()));
	processEvents();
	EXPECT_EQ(tabs->currentName(), QString("node"));
	EXPECT_EQ(tabs->currentPage(), (QWidget *)f.Window.nodePage());
	EXPECT_EQ(f.Window.editPage(), CMainWindow::PageNode);
	// (another material than the one the node brought: the panel says a change of its selection)
	quint64 selected = 0;
	f.Window.materialsPanel()->selectedMaterial(selected);
	const TMaterialId other = f.A->findMaterial(selected == f.A->findMaterial("glass") ? "stone_wall" : "glass");
	ASSERT_TRUE(f.Window.materialsPanel()->selectMaterial(other));
	processEvents();
	EXPECT_EQ(tabs->currentName(), QString("material"));
	EXPECT_EQ(tabs->currentPage(), (QWidget *)f.Window.materialPanel());
	EXPECT_EQ(f.Window.editPage(), CMainWindow::PageMaterial);
	// an empty selection of the Scene panel leaves the page
	emit f.Window.scenePanel()->nodesSelected(std::vector<quint32>());
	processEvents();
	EXPECT_EQ(tabs->currentName(), QString("material"));
	f.Window.setSession(nullptr);
}

TEST(CUTMtledSession, samplesFollowTheRevisions)
{
	CSampleCache cache;
	cache.setEditDelay(40);
	int drawn = 0;
	QColor colour(200, 0, 0);
	cache.setRenderer([&](TMaterialId id, int size, QImage &image, QString &error) {
		Q_UNUSED(id);
		Q_UNUSED(error);
		++drawn;
		image = QImage(size, size, QImage::Format_RGB32);
		image.fill(colour);
		return true;
	});
	const QImage pending = CSampleCache::pendingPicture(32);
	// not drawn yet: the picture of a sample that waits, the drawing scheduled once however often it is asked
	EXPECT_EQ(cache.sample(7, 1, 32), pending);
	EXPECT_EQ(cache.state(7, 1, 32), CSampleCache::StatePending);
	cache.sample(7, 1, 32);
	cache.sample(7, 1, 32);
	EXPECT_EQ(cache.pendingCount(), 1);
	EXPECT_EQ(drawn, 0) << "drawn from the event loop, not where it is asked";
	processEvents();
	EXPECT_EQ(drawn, 1);
	EXPECT_TRUE(cache.isCurrent(7, 1, 32));
	EXPECT_EQ(cache.sample(7, 1, 32).pixelColor(1, 1), colour);
	processEvents();
	EXPECT_EQ(drawn, 1) << "the same revision is not drawn again";

	// an edit: the old picture until the new one is drawn, after the rest of the edit
	colour = QColor(0, 0, 200);
	cache.noteEdited(7);
	EXPECT_EQ(cache.sample(7, 2, 32).pixelColor(1, 1), QColor(200, 0, 0));
	processEvents();
	EXPECT_EQ(drawn, 1) << "an edited material waits for the rest";
	waitFor(120);
	EXPECT_EQ(drawn, 2);
	EXPECT_EQ(cache.sample(7, 2, 32).pixelColor(1, 1), colour);

	// before the driver: the sample waits for it, and is drawn when it comes
	CSampleCache none;
	EXPECT_EQ(none.sample(3, 1, 32), pending);
	processEvents();
	EXPECT_TRUE(none.hasPending());
	int late = 0;
	none.setRenderer([&late](TMaterialId, int size, QImage &image, QString &) {
		++late;
		image = QImage(size, size, QImage::Format_RGB32);
		image.fill(QColor(0, 200, 0));
		return true;
	});
	processEvents();
	EXPECT_EQ(late, 1);
	EXPECT_TRUE(none.isCurrent(3, 1, 32));
	// a driver that failed: every sample says why, nothing waits
	CSampleCache unavailable;
	unavailable.sample(4, 1, 32);
	unavailable.setUnavailable("No sample is drawn: no driver");
	EXPECT_FALSE(unavailable.hasPending());
	EXPECT_EQ(unavailable.state(4, 1, 32), CSampleCache::StateFailed);
	EXPECT_EQ(unavailable.state(9, 1, 32), CSampleCache::StateFailed);
	EXPECT_EQ(unavailable.sample(9, 1, 32), CSampleCache::failedPicture(32));
	EXPECT_EQ(unavailable.error(9), QString("No sample is drawn: no driver"));

	// a drawing that fails shows that it failed and says why
	CSampleCache failing;
	failing.setRenderer([](TMaterialId, int, QImage &, QString &error) {
		error = "no driver";
		return false;
	});
	EXPECT_EQ(failing.sample(5, 1, 16), CSampleCache::pendingPicture(16));
	failing.flush();
	EXPECT_EQ(failing.error(5), QString("no driver"));
	EXPECT_EQ(failing.state(5, 1, 16), CSampleCache::StateFailed);
	EXPECT_EQ(failing.sample(5, 1, 16), CSampleCache::failedPicture(16));
	EXPECT_FALSE(failing.hasPending()) << "no new attempt until the revision changes";
	EXPECT_NE(CSampleCache::pendingPicture(16), CSampleCache::failedPicture(16));
}

TEST(CUTMtledSession, theSamplesShownAreDrawnFirst)
{
	CSampleCache cache;
	QVector<TMaterialId> order;
	cache.setRenderer([&order](TMaterialId id, int size, QImage &image, QString &) {
		order.append(id);
		image = QImage(size, size, QImage::Format_RGB32);
		image.fill(QColor(200, 200, 200));
		return true;
	});
	// a panel lists ten materials; the view shows the last two
	for (TMaterialId id = 1; id <= 10; ++id)
		cache.prefetch(id, 1, 16);
	cache.sample(10, 1, 16);
	cache.sample(9, 1, 16);
	EXPECT_EQ(cache.pendingCount(), 10) << "one drawing per material and size";
	cache.flush();
	ASSERT_EQ(order.size(), 10);
	EXPECT_EQ(order.mid(0, 2), (QVector<TMaterialId>() << 10 << 9)) << "the samples shown first, in the order asked";
	EXPECT_EQ(order.mid(2), (QVector<TMaterialId>() << 1 << 2 << 3 << 4 << 5 << 6 << 7 << 8)) << "then the others in the order of the panel";
	EXPECT_EQ(cache.imageCount(), 10);
	EXPECT_EQ(cache.imageBytes(), 10 * 16 * 16 * 4);
	// drawn from the event loop a few milliseconds per turn: a slow driver does not hold the window
	CSampleCache slow;
	int drawn = 0;
	slow.setRenderer([&drawn](TMaterialId, int size, QImage &image, QString &) {
		++drawn;
		QThread::msleep(5);
		image = QImage(size, size, QImage::Format_RGB32);
		image.fill(QColor(10, 10, 10));
		return true;
	});
	for (TMaterialId id = 1; id <= 20; ++id)
		slow.prefetch(id, 1, 16);
	EXPECT_EQ(drawn, 0);
	QElapsedTimer timer;
	timer.start();
	while (slow.hasPending() && timer.elapsed() < 5000)
		QApplication::processEvents(QEventLoop::AllEvents, 50);
	EXPECT_FALSE(slow.hasPending());
	EXPECT_EQ(drawn, 20);
	// 100 ms of drawing in all, in turns of about 12 ms
	EXPECT_LT(slow.longestTurn(), 50) << "a turn of the event loop draws what fits in its time";
}

TEST(CUTMtledSession, preparedDocumentsFirstThenTheLoaders)
{
	CScratchDir scratch;
	CMemorySession loaders;
	CMemoryDocument *loaded = new CMemoryDocument(scratch.filePath("a.max"));
	loaders.addDocument(loaded);
	CMemorySession session;
	CMemoryDocument *prepared = new CMemoryDocument(scratch.filePath("b.max"));
	session.addDocument(prepared);
	session.setFallback(&loaders);
	QStringList finished;
	QStringList failed;
	QObject::connect(&session, &IDocumentSession::loadFinished, [&finished](const QString &path) { finished << path; });
	QObject::connect(&session, &IDocumentSession::loadFailed, [&failed](const QString &path, const QString &) { failed << path; });

	// a model the session prepared is its own; any other goes to the loaders, whose signals pass through
	session.open(scratch.filePath("b.max"));
	session.open(scratch.filePath("a.max"));
	session.open(scratch.filePath("c.max"));
	processEvents();
	EXPECT_TRUE(finished.contains(scratch.filePath("a.max")));
	EXPECT_TRUE(finished.contains(scratch.filePath("b.max")));
	EXPECT_EQ(failed, QStringList() << scratch.filePath("c.max"));
	EXPECT_EQ(session.document(scratch.filePath("a.max")), (IEditorDocument *)loaded);
	EXPECT_EQ(session.document(scratch.filePath("b.max")), (IEditorDocument *)prepared);
	EXPECT_EQ(session.documents().size(), 2);

	// the folders of the Select Texture dialog: the project's, then the model's own
	NLMTLUI::STextureFolder folder;
	folder.AbsolutePath = scratch.filePath("textures");
	folder.DisplayPath = "textures/";
	session.setTextureFolders(QList<NLMTLUI::STextureFolder>() << folder);
	const QList<NLMTLUI::STextureFolder> folders = session.textureFolders(scratch.filePath("b.max"));
	ASSERT_EQ(folders.size(), 2);
	EXPECT_EQ(folders[0].AbsolutePath, scratch.filePath("textures"));
	EXPECT_EQ(QDir::cleanPath(folders[1].AbsolutePath), QDir::cleanPath(scratch.path()));
}
