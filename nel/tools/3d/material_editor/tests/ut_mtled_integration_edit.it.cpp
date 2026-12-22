/**
 * \file ut_mtled_integration_edit.it.cpp
 * \brief The editor end to end on real files: selecting materials in the grid, in the
 * Multi/Sub-Object panel and in the view; edits through the controls of the Material panel with the
 * model, the view and the sample following; shader types, presets, textures; undo and redo across
 * all of it; two models with their own histories.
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
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QToolButton>
#include <QSortFilterProxyModel>
#include <QTreeWidget>
#include <QUndoGroup>
#include <QUndoStack>
#include <QWheelEvent>

#include "integration_support.h"
#include "review_support.h"
#include "test_events.h"
#include "ui/document_binding.h"
#include "ui/main_window.h"
#include "ui/material_list_model.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/messages_panel.h"
#include "ui/multi_sub_panel.h"
#include "ui/note_list.h"
#include "ui/scene_panel.h"
#include "ui/sample_cache.h"
#include "ui/session_controller.h"
#include "viewport/preview_material.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/map_button.h"
#include "widgets/spinner.h"
#include "widgets/texture_browser.h"
#include "widgets/texture_select_dialog.h"

#include "doc/document.h"
#include "doc/material_node.h"
#include "doc/session.h"

#include <nel/3d/mesh_base_instance.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>

using namespace NLMTL;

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

/// Clicks a material in the Materials panel (its first place; the section opened when it is closed).
bool clickInGrid(CEditorFixture &f, TMaterialId id)
{
	CMaterialsPanel *panel = f.window()->materialsPanel();
	QList<QPair<CSampleGridView *, int>> places = panel->placesOf(id);
	if (places.isEmpty())
		return false;
	if (!places.first().first->isVisibleTo(panel))
	{
		panel->setSectionOpen(CMaterialsPanel::SectionNotOnNode, true);
		processEvents();
	}
	CSampleGridView *grid = places.first().first;
	const QModelIndex index = grid->slotModel()->index(places.first().second);
	clickAt(grid->viewport(), grid->visualRect(index).center());
	processEvents();
	return true;
}

/// The sample of a material at its current revision, drawn.
QImage sampleOf(CEditorFixture &f, TMaterialId id)
{
	SMaterialEntry entry;
	if (!f.active()->materials()->entry(id, entry))
		return QImage();
	CSampleCache *cache = f.controller()->samples();
	cache->sample(id, entry.Revision, 64);
	cache->flush();
	return cache->sample(id, entry.Revision, 64);
}

/// A pixel of the view where a material is drawn, as near to the middle of its area as found.
bool pixelOf(CEditorFixture &f, TMaterialId id, QPoint &pixel)
{
	const std::vector<TMaterialId> map = f.controller()->scene()->pickAll();
	const int width = (int)f.window()->viewport()->core().width();
	if (map.empty() || width <= 0)
		return false;
	qint64 sx = 0, sy = 0, count = 0;
	for (size_t i = 0; i < map.size(); ++i)
	{
		if (map[i] == id)
		{
			sx += (qint64)i % width;
			sy += (qint64)i / width;
			++count;
		}
	}
	if (count == 0)
		return false;
	// the pixel of the material nearest to the centre of its pixels
	const QPoint centre((int)(sx / count), (int)(sy / count));
	int best = -1;
	for (size_t i = 0; i < map.size(); ++i)
	{
		if (map[i] != id)
			continue;
		const QPoint p((int)i % width, (int)i / width);
		const int distance = (p - centre).manhattanLength();
		if (best < 0 || distance < best)
		{
			best = distance;
			pixel = p;
		}
	}
	return true;
}

/// A left click in the view at a pixel (device pixels), with the keys held.
void clickView(CEditorFixture &f, const QPoint &pixel, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	CViewportWidget *view = f.window()->viewport();
	const qreal ratio = view->devicePixelRatioF();
	const QPoint at(qRound(pixel.x() / ratio), qRound(pixel.y() / ratio));
	sendMouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, modifiers);
	sendMouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, modifiers);
	processEvents();
}

/// Types a value into a spinner's field and confirms it.
void typeInto(NLMTLUI::CSpinner *spinner, const QString &text)
{
	QLineEdit *edit = spinner->lineEdit();
	edit->setFocus();
	edit->selectAll();
	keyClick(edit, Qt::Key_Delete);
	typeText(edit, text);
	keyClick(edit, Qt::Key_Return);
	processEvents();
}

/// Moves a drop-down to an item with the keyboard, as a user does.
void chooseItem(QComboBox *combo, int index)
{
	combo->setFocus();
	while (combo->currentIndex() < index)
		keyClick(combo, Qt::Key_Down);
	while (combo->currentIndex() > index)
		keyClick(combo, Qt::Key_Up);
	processEvents();
}

/// The texture the view's material of a document material has in a stage, for its first place.
NL3D::ITexture *viewTexture(CEditorFixture &f, TMaterialId id, uint stage)
{
	const QVector<QPair<uint32, uint>> places = f.controller()->scene()->placesOf(id);
	if (places.isEmpty())
		return nullptr;
	NL3D::UInstance handle = f.window()->viewport()->core().instance(places.first().first);
	NL3D::CMeshBaseInstance *instance = handle.empty() ? nullptr : dynamic_cast<NL3D::CMeshBaseInstance *>(handle.getObjectPtr());
	if (!instance || places.first().second >= instance->Materials.size())
		return nullptr;
	return instance->Materials[places.first().second].getTexture((uint8)stage);
}

QString undoText(CEditorFixture &f)
{
	QString text = f.window()->undoAction()->text();
	text.remove('&');
	return text;
}

/// The values the controls of the Material panel show for a few keys.
struct SControlState
{
	bool Unlighted = false;
	double SelfIllum = 0.0;
	QColor Diffuse;
	int Operation = -1;
	QString MapFile;

	bool operator==(const SControlState &o) const
	{
		return Unlighted == o.Unlighted && SelfIllum == o.SelfIllum && Diffuse == o.Diffuse && Operation == o.Operation && MapFile == o.MapFile;
	}
};

SControlState controls(CEditorFixture &f)
{
	CMaterialRollouts *r = f.rollouts();
	SControlState s;
	s.Unlighted = static_cast<QCheckBox *>(r->control(CParamKey(P_bUnlighted)))->isChecked();
	s.SelfIllum = static_cast<NLMTLUI::CSpinner *>(r->control(CParamKey(P_pSelfIllumAmount)))->value();
	s.Diffuse = static_cast<NLMTLUI::CColorSwatch *>(r->control(CParamKey(P_cDiffuse)))->color();
	s.Operation = static_cast<QComboBox *>(r->control(CParamKey(stageParam(0, StageRgbOperation))))->currentIndex();
	s.MapFile = r->mapButton(0)->file();
	return s;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Selection

TEST(CUTMtledIntegration, selectsByTheGridAndByPicking)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	const TMaterialId wood = f.material("Wood");
	const TMaterialId stone = f.material("Stone");
	ASSERT_NE(wood, 0u);
	ASSERT_NE(stone, 0u);

	// the grid
	ASSERT_TRUE(clickInGrid(f, stone));
	EXPECT_EQ(f.controller()->editedMaterial(), stone);
	EXPECT_EQ(f.window()->materialPanel()->title(), QString("Stone"));
	ASSERT_TRUE(clickInGrid(f, wood));
	EXPECT_EQ(f.controller()->editedMaterial(), wood);
	EXPECT_FALSE(f.window()->isMultiSubVisible());

	// the view: a click on the top of the crate selects Stone, on a side Wood
	QPoint top, side;
	ASSERT_TRUE(pixelOf(f, stone, top));
	ASSERT_TRUE(pixelOf(f, wood, side));
	clickView(f, top);
	EXPECT_EQ(f.controller()->editedMaterial(), stone);
	quint64 selected = 0;
	ASSERT_TRUE(f.window()->materialsPanel()->selectedMaterial(selected));
	EXPECT_EQ(selected, stone);
	clickView(f, side);
	EXPECT_EQ(f.controller()->editedMaterial(), wood);
	// the background selects nothing new
	clickView(f, QPoint(2, 2));
	EXPECT_EQ(f.controller()->editedMaterial(), wood);
}

TEST(CUTMtledIntegration, selectsTheSlotsOfAMultiSubObject)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(NLMTLCORPUS::Building, error)) << error.toStdString();
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_TRUE(doc);
	ASSERT_EQ(doc->topLevel().size(), 1u);
	const TMaterialId multi = doc->topLevel()[0];
	ASSERT_EQ(doc->node(multi)->kind(), NLMTLDOC::NodeMultiSub);
	const std::vector<NLMTLDOC::SSubSlot> &slots_ = doc->node(multi)->subSlots();
	ASSERT_GE(slots_.size(), 3u);

	// the grid shows the Multi/Sub-Object; selecting it opens its panel on the first slot
	ASSERT_TRUE(clickInGrid(f, multi));
	CMultiSubPanel *panel = f.controller()->multiSubPanel();
	EXPECT_TRUE(f.window()->isMultiSubVisible());
	ASSERT_EQ(panel->rowCount(), (int)slots_.size());
	EXPECT_EQ(f.controller()->editedMaterial(), slots_[0].Child);
	// the count and the switches wait for structural edits, with the reason; the switches show what
	// the file stores, the ids the stored material ids
	EXPECT_FALSE(panel->countSpinner()->isEnabled());
	EXPECT_TRUE(panel->countSpinner()->toolTip().contains("3ds Max")) << panel->countSpinner()->toolTip().toStdString();
	for (int i = 0; i < panel->rowCount(); ++i)
	{
		SCOPED_TRACE(i);
		EXPECT_FALSE(panel->enableCheck(i)->isHidden()) << "the file stores the switch";
		EXPECT_EQ(panel->enableCheck(i)->isChecked(), slots_[i].Enabled);
		EXPECT_FALSE(panel->enableCheck(i)->isEnabled());
		EXPECT_EQ(panel->enableCheck(i)->toolTip(), panel->countSpinner()->toolTip());
		EXPECT_EQ(panel->idLabel(i)->text(), QString::number(slots_[i].MaterialId + 1));
	}

	// a slot's button
	clickAt(panel->slotButton(2));
	EXPECT_EQ(panel->selectedSlot(), 2);
	EXPECT_EQ(f.controller()->editedMaterial(), slots_[2].Child);
	EXPECT_TRUE(f.window()->materialPanel()->title().contains(doc->node(multi)->name()));

	// picking a sub-material in the view selects the node and the sub-material: its slot in the group of its
	// Multi/Sub-Object, its place in the Multi/Sub-Object panel
	QPoint pixel;
	ASSERT_TRUE(pixelOf(f, slots_[1].Child, pixel));
	clickView(f, pixel);
	EXPECT_EQ(f.controller()->editedMaterial(), slots_[1].Child);
	EXPECT_EQ(panel->selectedSlot(), 1);
	quint64 selected = 0;
	ASSERT_TRUE(f.window()->materialsPanel()->selectedMaterial(selected));
	EXPECT_EQ(selected, slots_[1].Child);
	EXPECT_EQ(f.window()->materialsPanel()->placesOf(selected).first().first->parentWidget(), f.window()->materialsPanel()->groupOf(multi));
	ASSERT_EQ(f.controller()->activeScene()->selectedNodes().size(), 1u);
	EXPECT_EQ(f.window()->scenePanel()->selectedNodes(), f.controller()->activeScene()->selectedNodes());
	saveReview(f.window()->grabWindow(), "integration_building_slot.png");

	// Ctrl takes the node away (the current material stays) and adds it again with the sub-material of the
	// face clicked
	const std::vector<quint32> node = f.controller()->activeScene()->selectedNodes();
	ASSERT_TRUE(clickInGrid(f, slots_[2].Child));
	clickView(f, pixel, Qt::ControlModifier);
	EXPECT_TRUE(f.controller()->activeScene()->selectedNodes().empty());
	EXPECT_EQ(f.controller()->editedMaterial(), slots_[2].Child);
	clickView(f, pixel, Qt::ControlModifier);
	EXPECT_EQ(f.controller()->activeScene()->selectedNodes(), node);
	EXPECT_EQ(f.controller()->editedMaterial(), slots_[1].Child) << "the sub-material of the face clicked";
}

// ---------------------------------------------------------------------------------------------
// Edits through the controls

TEST(CUTMtledIntegration, everyKindOfControlEditsTheModelTheViewAndTheSample)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	const QString blue = f.Project.writeTexture("textures/blue_checks.png", QColor(30, 60, 220), QColor(240, 240, 250));
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	const TMaterialId wood = f.material("Wood");
	ASSERT_TRUE(clickInGrid(f, wood));
	ASSERT_EQ(f.controller()->editedMaterial(), wood);
	f.settle();
	CMaterialRollouts *r = f.rollouts();
	QUndoStack *stack = f.active()->undoStack();

	const CMaterialParams initialParams = f.params();
	const SControlState initialControls = controls(f);
	const QImage initialFrame = f.frame();
	const QImage initialSample = sampleOf(f, wood);
	ASSERT_FALSE(initialFrame.isNull());
	ASSERT_FALSE(initialSample.isNull());

	QImage lastFrame = initialFrame;
	QImage lastSample = initialSample;
	QStringList steps;
	auto checkStep = [&](const char *what, const QString &step) {
		SCOPED_TRACE(what);
		f.settle();
		steps << step;
		EXPECT_EQ(stack->count(), steps.size()) << "one undo step";
		EXPECT_EQ(undoText(f), "Undo " + step);
		EXPECT_TRUE(f.active()->isDirty());
		const QImage frame = f.frame();
		EXPECT_GT(differingPixels(frame, lastFrame), 200) << "the view follows";
		const QImage sample = sampleOf(f, wood);
		EXPECT_GT(differingPixels(sample, lastSample), 20) << "the sample follows";
		lastFrame = frame;
		lastSample = sample;
	};

	// a check box
	QCheckBox *unlighted = static_cast<QCheckBox *>(r->control(CParamKey(P_bUnlighted)));
	ASSERT_TRUE(unlighted && unlighted->isEnabled());
	clickAt(unlighted, QPoint(6, unlighted->height() / 2));
	EXPECT_TRUE(f.params().bUnlighted);
	EXPECT_TRUE(unlighted->isChecked());
	checkStep("check box", "Unlighted");
	clickAt(unlighted, QPoint(6, unlighted->height() / 2));
	checkStep("check box back", "Unlighted");

	// a spinner (percent)
	NLMTLUI::CSpinner *selfIllum = static_cast<NLMTLUI::CSpinner *>(r->control(CParamKey(P_pSelfIllumAmount)));
	ASSERT_TRUE(selfIllum && selfIllum->isEnabled() && selfIllum->isVisible());
	typeInto(selfIllum, "70");
	EXPECT_FLOAT_EQ(f.params().pSelfIllumAmount, 0.7f);
	EXPECT_DOUBLE_EQ(selfIllum->value(), 70.0);
	checkStep("spinner", "Self Illum");

	// a colour swatch: the Colour Selector, one step for the whole session
	NLMTLUI::CColorSwatch *diffuse = static_cast<NLMTLUI::CColorSwatch *>(r->control(CParamKey(P_cDiffuse)));
	ASSERT_TRUE(diffuse && diffuse->isEnabled());
	clickAt(diffuse);
	NLMTLUI::CColorSelectorDialog *selector = NLMTLUI::CColorSelectorDialog::shared(f.window());
	ASSERT_TRUE(selector->isVisible());
	EXPECT_EQ(selector->target(), diffuse);
	typeInto(selector->spinner(0), "30");
	typeInto(selector->spinner(1), "200");
	typeInto(selector->spinner(2), "40");
	clickAt(selector->closeButton());
	processEvents();
	EXPECT_FALSE(selector->isVisible());
	EXPECT_EQ(f.params().cDiffuse, CColorF(30.f / 255.f, 200.f / 255.f, 40.f / 255.f));
	EXPECT_EQ(diffuse->color(), QColor(30, 200, 40));
	checkStep("colour swatch", "Diffuse color");

	// a drop-down
	QComboBox *operation = static_cast<QComboBox *>(r->control(CParamKey(stageParam(0, StageRgbOperation))));
	ASSERT_TRUE(operation);
	ASSERT_TRUE(operation->isEnabled()) << operation->toolTip().toStdString();
	const int before = operation->currentIndex();
	chooseItem(operation, before == 1 ? 0 : 1);
	EXPECT_EQ(f.params().Stages[0].iRgbOperation, operation->currentIndex() + 1);
	checkStep("drop-down", QString("RGB Operation of NeL Slot 1"));

	// a map button: the texture through the chooser
	NLMTLUI::CMapButton *map = r->mapButton(0);
	ASSERT_TRUE(map && map->isEnabled());
	f.chooser().Answer = blue;
	clickAt(map, QPoint(map->width() - 12, map->height() / 2));
	EXPECT_EQ(f.chooser().Asked, 1);
	EXPECT_TRUE(f.chooser().LastCurrent.endsWith("props/wood.png")) << f.chooser().LastCurrent.toStdString();
	EXPECT_EQ(f.params().Slots[0].File, std::string("R:\\graphics\\textures\\blue_checks.png"));
	EXPECT_TRUE(map->file().endsWith("blue_checks.png")) << map->file().toStdString();
	checkStep("map button", "Bitmap of texture slot 1");
	// the view's material loads exactly that file
	CPreviewTextureFile *texture = dynamic_cast<CPreviewTextureFile *>(viewTexture(f, wood, 0));
	ASSERT_TRUE(texture);
	EXPECT_EQ(QString::fromStdString(texture->path()).compare(blue, Qt::CaseInsensitive), 0) << texture->path();

	const CMaterialParams finalParams = f.params();
	const SControlState finalControls = controls(f);
	const QImage finalFrame = f.frame();
	saveReview(f.window()->grabWindow(), "integration_crate_edited.png");

	// undo all: the model, the controls and the view as they were
	for (int i = steps.size() - 1; i >= 0; --i)
	{
		EXPECT_EQ(undoText(f), "Undo " + steps[i]);
		f.window()->undoAction()->trigger();
	}
	f.settle();
	EXPECT_FALSE(f.window()->undoAction()->isEnabled());
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_TRUE(f.params() == initialParams);
	EXPECT_TRUE(controls(f) == initialControls);
	EXPECT_EQ(differingPixels(f.frame(), initialFrame, 0), 0) << "the view as it was";
	EXPECT_EQ(differingPixels(sampleOf(f, wood), initialSample, 0), 0) << "the sample as it was";

	// redo all
	for (int i = 0; i < steps.size(); ++i)
		f.window()->redoAction()->trigger();
	f.settle();
	EXPECT_TRUE(f.params() == finalParams);
	EXPECT_TRUE(controls(f) == finalControls);
	EXPECT_EQ(differingPixels(f.frame(), finalFrame, 0), 0) << "the view as edited";
}

TEST(CUTMtledIntegration, theShaderTypeEnablesTheRightControls)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	const TMaterialId wood = f.material("Wood");
	ASSERT_TRUE(clickInGrid(f, wood));
	CMaterialRollouts *r = f.rollouts();
	QComboBox *shader = static_cast<QComboBox *>(r->control(CParamKey(P_iShaderType)));
	ASSERT_TRUE(shader && shader->isEnabled());
	QUndoStack *stack = f.active()->undoStack();
	const QVector<CParamKey> keys = r->boundKeys();
	for (int type = 1; type <= shader->count(); ++type)
	{
		SCOPED_TRACE(type);
		const int steps = stack->count();
		const bool change = shader->currentIndex() != type - 1;
		chooseItem(shader, type - 1);
		f.settle(30);
		EXPECT_EQ(f.params().iShaderType, type);
		CMaterialParams expected = f.params();
		applyShaderType(expected, type);
		EXPECT_TRUE(expected == f.params()) << "the derived flags follow";
		EXPECT_EQ(stack->count(), steps + (change ? 1 : 0)) << "one step per shader type";
		const CEnableState state = enableState(f.params());
		for (const CParamKey &key : keys)
		{
			// (the rules of the script are about its parameters other than the texmaps)
			if (!key.isParam() || paramInfo(key.Param).Type == ParamTexMap)
				continue;
			QWidget *control = r->control(key);
			QString reason;
			const bool expectedEnabled = state.Enabled[key.Param] && f.target()->canEditParam(key, reason);
			EXPECT_EQ(control->isEnabled(), expectedEnabled) << paramKeyName(key);
		}
	}
	// the water parameters take edits under the water shader only
	chooseItem(shader, ShaderWater - 1);
	EXPECT_TRUE(r->control(CParamKey(P_fBumpUScale))->isEnabled());
	chooseItem(shader, ShaderNormal - 1);
	EXPECT_FALSE(r->control(CParamKey(P_fBumpUScale))->isEnabled());
	EXPECT_EQ(undoText(f), QString("Undo Shader type %1").arg(shader->itemText(ShaderNormal - 1)));
}

TEST(CUTMtledIntegration, everyPresetIsOneStep)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(clickInGrid(f, f.material("Stone")));
	CMaterialRollouts *r = f.rollouts();
	QUndoStack *stack = f.active()->undoStack();
	// the alpha presets are for a blended material
	EXPECT_FALSE(r->alphaPresetButton(AlphaPresetBlend)->isEnabled());
	QCheckBox *blend = static_cast<QCheckBox *>(r->control(CParamKey(P_bAlphaBlend)));
	ASSERT_TRUE(blend && blend->isEnabled());
	clickAt(blend, QPoint(6, blend->height() / 2));
	EXPECT_TRUE(f.params().bAlphaBlend);
	const char *names[] = { "Setup Blend", "Setup Additive", "Setup Alpha Additive" };
	// each one changes what the one before set
	for (int preset = AlphaPresetAlphaAdditive; preset >= AlphaPresetBlend; --preset)
	{
		SCOPED_TRACE(names[preset]);
		QPushButton *button = r->alphaPresetButton((TAlphaPreset)preset);
		ASSERT_TRUE(button && button->isEnabled());
		CMaterialParams expected = f.params();
		applyAlphaPreset(expected, (TAlphaPreset)preset);
		const int steps = stack->count();
		clickAt(button);
		EXPECT_TRUE(expected == f.params());
		EXPECT_EQ(stack->count(), steps + 1);
		EXPECT_EQ(undoText(f), QString("Undo %1").arg(names[preset]));
	}
	// the texture slot presets: the drop-down applies one, the button applies it again
	QComboBox *slotPreset = static_cast<QComboBox *>(r->control(CParamKey(P_iShader)));
	ASSERT_TRUE(slotPreset && slotPreset->isEnabled());
	for (int preset = StagePresetSingleTexture + 1; preset <= StagePresetMixTwoTextures; ++preset)
	{
		SCOPED_TRACE(preset);
		CMaterialParams expected = f.params();
		expected.iShader = preset;
		applyStagePreset(expected, preset);
		const int steps = stack->count();
		chooseItem(slotPreset, preset - 1);
		EXPECT_TRUE(expected == f.params());
		EXPECT_EQ(stack->count(), steps + 1);
		EXPECT_TRUE(undoText(f).startsWith("Undo Setup Texture Slots: ")) << undoText(f).toStdString();
	}
	ASSERT_TRUE(r->stagePresetButton() && r->stagePresetButton()->isEnabled());
	clickAt(r->stagePresetButton());
	// undo all of it
	while (f.window()->undoAction()->isEnabled())
		f.window()->undoAction()->trigger();
	EXPECT_FALSE(f.active()->isDirty());
}

// ---------------------------------------------------------------------------------------------
// Blending: the passes of the view

namespace {

int pixelsOf(const std::vector<TMaterialId> &map, TMaterialId id)
{
	return (int)std::count(map.begin(), map.end(), id);
}

/// Of the pixels where a pick map had a material, how many a frame shows in the background colour:
/// the surfaces of the material that are gone from the view.
int vanishedPixels(const QImage &frame, const std::vector<TMaterialId> &map, TMaterialId id, const QColor &background)
{
	int count = 0;
	for (size_t i = 0; i < map.size(); ++i)
	{
		if (map[i] != id)
			continue;
		const QColor p = frame.pixelColor((int)(i % (size_t)frame.width()), (int)(i / (size_t)frame.width()));
		if (qAbs(p.red() - background.red()) <= 6 && qAbs(p.green() - background.green()) <= 6 && qAbs(p.blue() - background.blue()) <= 6)
			++count;
	}
	return count;
}

} // namespace

TEST(CUTMtledIntegration, aMaterialThatStartsOrStopsBlendingStaysInTheView)
{
	// NL3D puts an instance in the opaque pass for the materials that do not blend and in the
	// transparent pass for those that do, when it makes the instance: a material that starts or
	// stops blending in the editor must move its surfaces to the other pass, and picking must hit a
	// mesh whose materials all blend
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	const TMaterialId wood = f.material("Wood");
	const TMaterialId stone = f.material("Stone");
	CSceneBinding *scene = f.controller()->scene();
	const NLMISC::CRGBA backgroundColour = f.window()->viewport()->core().options().Background;
	const QColor background(backgroundColour.R, backgroundColour.G, backgroundColour.B);
	ASSERT_TRUE(clickInGrid(f, stone));
	f.settle();
	CMaterialRollouts *r = f.rollouts();
	QCheckBox *blend = static_cast<QCheckBox *>(r->control(CParamKey(P_bAlphaBlend)));
	ASSERT_TRUE(blend && blend->isEnabled());
	const QImage before = f.frame();
	const std::vector<TMaterialId> beforeMap = scene->pickAll();
	const int stonePixels = pixelsOf(beforeMap, stone);
	const int woodPixels = pixelsOf(beforeMap, wood);
	ASSERT_GT(stonePixels, 200);
	ASSERT_GT(woodPixels, 200);
	ASSERT_EQ(vanishedPixels(before, beforeMap, stone, background), 0);

	// Stone blends (with the blend functions of a new NeL Material, one and one: it adds to what is
	// behind): its surfaces are drawn, in the transparent pass
	clickAt(blend, QPoint(6, blend->height() / 2));
	ASSERT_TRUE(f.params().bAlphaBlend);
	f.settle();
	const QImage stoneBlended = f.frame();
	saveReview(stoneBlended, "integration_blend_stone.png");
	EXPECT_LT(vanishedPixels(stoneBlended, beforeMap, stone, background), stonePixels / 100)
	    << "the surfaces of a material that starts blending stay in the view";
	EXPECT_EQ(pixelsOf(scene->pickAll(), stone), stonePixels) << "picking hits a blended material";
	// Setup Blend (source alpha, inverse source alpha) at full opacity: the picture of before
	clickAt(r->alphaPresetButton(AlphaPresetBlend));
	f.settle();
	EXPECT_LT(differingPixels(before, f.frame()), stonePixels / 50);

	// Wood too: every material of the mesh blends, the instance is in the transparent pass only
	ASSERT_TRUE(clickInGrid(f, wood));
	clickAt(blend, QPoint(6, blend->height() / 2));
	ASSERT_TRUE(f.params().bAlphaBlend);
	clickAt(r->alphaPresetButton(AlphaPresetBlend));
	f.settle();
	const QImage allBlended = f.frame();
	saveReview(allBlended, "integration_blend_all.png");
	EXPECT_LT(vanishedPixels(allBlended, beforeMap, wood, background), woodPixels / 100);
	EXPECT_LT(differingPixels(before, allBlended), (stonePixels + woodPixels) / 50);
	const std::vector<TMaterialId> map = scene->pickAll();
	EXPECT_EQ(pixelsOf(map, stone), stonePixels) << "picking hits a mesh whose materials all blend";
	EXPECT_EQ(pixelsOf(map, wood), woodPixels);
	QPoint top;
	ASSERT_TRUE(pixelOf(f, stone, top));
	clickView(f, top);
	EXPECT_EQ(f.controller()->editedMaterial(), stone);

	// Wood stops blending again (undo), then Stone: the view as it was
	f.window()->undoAction()->trigger();
	f.window()->undoAction()->trigger();
	f.settle();
	EXPECT_LT(vanishedPixels(f.frame(), beforeMap, wood, background), woodPixels / 100) << "the surfaces of a material that stops blending stay in the view";
	f.window()->undoAction()->trigger();
	f.window()->undoAction()->trigger();
	// the click in the view selected the crate: its outline was not in the picture of before
	f.controller()->selectNodes(std::vector<quint32>());
	f.settle();
	EXPECT_EQ(differingPixels(before, f.frame(), 0), 0);
	EXPECT_FALSE(f.active()->isDirty());
}

// ---------------------------------------------------------------------------------------------
// Two models

TEST(CUTMtledIntegration, aCancelledSpinnerDragLeavesTheDocumentAsItWas)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	const TMaterialId wood = f.material("Wood");
	ASSERT_TRUE(clickInGrid(f, wood));
	f.settle();
	NLMTLUI::CSpinner *selfIllum = static_cast<NLMTLUI::CSpinner *>(f.rollouts()->control(CParamKey(P_pSelfIllumAmount)));
	ASSERT_TRUE(selfIllum && selfIllum->isEnabled() && selfIllum->isVisible());
	const CMaterialParams before = f.params();
	const double shownBefore = selfIllum->value();
	QUndoStack *stack = f.active()->undoStack();

	// a drag up the arrows edits the document as it goes
	const QPoint arrow = selfIllum->arrowRect().center();
	sendMouse(selfIllum, QEvent::MouseButtonPress, arrow, Qt::LeftButton, Qt::LeftButton);
	for (int i = 1; i <= 8; ++i)
		sendMouse(selfIllum, QEvent::MouseMove, arrow - QPoint(0, 6 * i), Qt::NoButton, Qt::LeftButton);
	processEvents();
	EXPECT_NE(before.pSelfIllumAmount, f.params().pSelfIllumAmount) << "the drag edits live";
	// Escape cancels it: the document, the stack and the control as before
	keyClick(selfIllum, Qt::Key_Escape);
	sendMouse(selfIllum, QEvent::MouseButtonRelease, arrow - QPoint(0, 48), Qt::LeftButton, Qt::NoButton);
	f.settle();
	EXPECT_TRUE(f.params() == before) << "exactly the parameters from before the drag";
	EXPECT_EQ(0, stack->count());
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_DOUBLE_EQ(shownBefore, selfIllum->value());
}

TEST(CUTMtledIntegration, theColourSelectorEndsWithItsMaterialAsOneStep)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	const TMaterialId wood = f.material("Wood");
	const TMaterialId stone = f.material("Stone");
	ASSERT_TRUE(clickInGrid(f, stone));
	f.settle();
	const CMaterialParams stoneBefore = f.params();
	ASSERT_TRUE(clickInGrid(f, wood));
	f.settle();
	const CMaterialParams woodBefore = f.params();
	QUndoStack *stack = f.active()->undoStack();

	// Reset puts the opening colour back exactly, and the session leaves nothing behind
	NLMTLUI::CColorSwatch *diffuse = static_cast<NLMTLUI::CColorSwatch *>(f.rollouts()->control(CParamKey(P_cDiffuse)));
	ASSERT_TRUE(diffuse && diffuse->isEnabled());
	clickAt(diffuse);
	NLMTLUI::CColorSelectorDialog *selector = NLMTLUI::CColorSelectorDialog::shared(f.window());
	ASSERT_TRUE(selector->isVisible());
	typeInto(selector->spinner(0), "11");
	typeInto(selector->spinner(1), "22");
	EXPECT_NE(woodBefore.cDiffuse, f.params().cDiffuse) << "the session edits live";
	clickAt(selector->resetButton());
	EXPECT_EQ(woodBefore.cDiffuse, f.params().cDiffuse);
	clickAt(selector->closeButton());
	f.settle();
	EXPECT_TRUE(f.params() == woodBefore);
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_EQ(0, stack->count()) << "a session that ends where it began leaves no step";

	// another material chosen while the selector is open: the session ends as one step of Wood, and
	// Stone is not touched
	const int steps = stack->count();
	clickAt(diffuse);
	ASSERT_TRUE(selector->isVisible());
	typeInto(selector->spinner(0), "30");
	typeInto(selector->spinner(1), "200");
	typeInto(selector->spinner(2), "40");
	ASSERT_TRUE(clickInGrid(f, stone));
	f.settle();
	EXPECT_FALSE(selector->isVisible()) << "the selector does not edit the newly chosen material";
	EXPECT_TRUE(f.params() == stoneBefore);
	EXPECT_EQ(steps + 1, stack->count());
	EXPECT_EQ(undoText(f), QString("Undo Diffuse color"));
	ASSERT_TRUE(clickInGrid(f, wood));
	f.settle();
	EXPECT_EQ(CColorF(30.f / 255.f, 200.f / 255.f, 40.f / 255.f), f.params().cDiffuse);
	f.window()->undoAction()->trigger();
	f.settle();
	EXPECT_TRUE(f.params() == woodBefore);
}

TEST(CUTMtledIntegration, theSelectTextureDialogOfTheSessionChoosesByAClick)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	f.Project.writeTexture("props/stone.png", QColor(120, 120, 120), QColor(200, 200, 200));
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	const TMaterialId wood = f.material("Wood");
	ASSERT_TRUE(clickInGrid(f, wood));
	f.settle();
	// the session's own chooser: the real Select Texture dialog, driven by a mouse click on a thumbnail
	f.controller()->setTextureChooser(nullptr);
	int shown = 0;
	QString clicked;
	f.controller()->setTextureDialogObserver([&](NLMTLUI::CTextureSelectDialog &dialog) {
		++shown;
		NLMTLUI::CTextureBrowser *browser = dialog.browser();
		QAbstractItemModel *model = browser->filterModel();
		QModelIndex target;
		const auto listed = [&]() {
			for (int row = 0; row < model->rowCount() && !target.isValid(); ++row)
				if (model->index(row, 0).data(Qt::DisplayRole).toString() == "stone.png")
					target = model->index(row, 0);
			return target.isValid() && !browser->visualRect(target).isEmpty();
		};
		waitUntil(listed, 20000);
		if (!target.isValid())
		{
			dialog.reject();
			return;
		}
		const QPoint at = browser->visualRect(target).center();
		sendMouse(browser->viewport(), QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		sendMouse(browser->viewport(), QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		clicked = browser->selectedFile();
		if (dialog.selectButton()->isEnabled())
			dialog.selectButton()->click();
		else
			dialog.reject();
	});
	NLMTLUI::CMapButton *map = f.rollouts()->mapButton(0);
	ASSERT_TRUE(map && map->isEnabled());
	clickAt(map, QPoint(map->width() - 12, map->height() / 2));
	f.settle();
	f.controller()->setTextureDialogObserver(nullptr);
	EXPECT_EQ(1, shown);
	EXPECT_TRUE(clicked.endsWith("props/stone.png")) << clicked.toStdString();
	EXPECT_TRUE(map->file().endsWith("stone.png")) << map->file().toStdString();
	EXPECT_TRUE(QString::fromStdString(f.params().Slots[0].File).endsWith("props\\stone.png")) << f.params().Slots[0].File;
	EXPECT_EQ(undoText(f), QString("Undo Bitmap of texture slot 1"));
}

namespace {

/// What the session's Select Texture dialog showed when a map button opened it (it is cancelled then).
struct SDialogSeen
{
	int Shown = 0;
	QStringList Groups;
	QStringList Texts;
	QStringList Marks;
	QStringList RowGroups;
	QString FirstGroupMark;
	QString Notes;
	QStringList Details;
	int Current = -1;
	QString Directory;
};

SDialogSeen seeTheDialog(CEditorFixture &f, const std::function<void(NLMTLUI::CTextureSelectDialog &)> &more = nullptr)
{
	SDialogSeen seen;
	f.controller()->setTextureChooser(nullptr);
	f.controller()->setTextureDialogObserver([&](NLMTLUI::CTextureSelectDialog &dialog) {
		++seen.Shown;
		seen.Groups = dialog.groups();
		for (int row = 0; row < dialog.folderRowCount(); ++row)
		{
			seen.Texts << dialog.folderText(row);
			seen.Marks << dialog.folderMarks(row);
			seen.RowGroups << dialog.folderGroup(row);
		}
		if (dialog.folderList()->topLevelItemCount() > 0)
			seen.FirstGroupMark = dialog.folderList()->topLevelItem(0)->text(1);
		seen.Notes = dialog.notes().join("\n");
		seen.Details = dialog.noteDetails();
		seen.Current = dialog.currentFolderRow();
		seen.Directory = dialog.currentDirectory();
		if (more)
			more(dialog);
		dialog.reject();
	});
	NLMTLUI::CMapButton *map = f.rollouts()->mapButton(0);
	if (map && map->isEnabled())
		clickAt(map, QPoint(map->width() - 12, map->height() / 2));
	f.settle();
	f.controller()->setTextureDialogObserver(nullptr);
	return seen;
}

} // namespace

TEST(CUTMtledIntegration, theSelectTextureDialogListsTheFoldersOfTheBuildWorkspace)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	f.Project.writeTexture("Maps/Shared/m.png", QColor(10, 20, 30), QColor(40, 50, 60));
	// the project that exports the model, another one, the case of the disk resolved by the path rules
	f.Project.writeWorkspaceProject("common/props", "ShapeSourceDirectories = [ ]\n"
	                                                "ShapeSourceDirectories += [ \"PROPS\" ]\n"
	                                                "MapSourceDirectories = [ \"props\", \"maps/shared\" ]\n"
	                                                "MapUncompressedSourceDirectories = [ \"stuff/gone\" ]\n");
	f.Project.writeWorkspaceProject("common/another", "MapSourceDirectories = [ \"maps/shared\" ]\n"
	                                                  "WaterMapSourceDirectories = [ \"maps/\" + EcosystemName ]\n");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(clickInGrid(f, f.material("Wood")));
	f.settle();

	QStringList filtered;
	const SDialogSeen seen = seeTheDialog(f, [&filtered](NLMTLUI::CTextureSelectDialog &dialog) {
		// the filter of the folders: by the name of a project
		dialog.folderFilterEdit()->setText("another");
		for (int row = 0; row < dialog.folderRowCount(); ++row)
			if (!dialog.isFolderRowHidden(row))
				filtered << dialog.folderGroup(row) + ":" + dialog.folderText(row);
		dialog.folderFilterEdit()->clear();
	});
	ASSERT_EQ(seen.Shown, 1);
	EXPECT_EQ(filtered, QStringList() << "common/another:Maps/Shared/"
	                                  << ":Browse folders...");
	// the model's project first and marked, then the other projects by name
	EXPECT_EQ(seen.Groups, QStringList() << "common/props"
	                                     << "common/another" << CIntegrationProject::TextureWorkspaceProject);
	EXPECT_EQ(seen.FirstGroupMark, QString("exports this scene"));
	ASSERT_GE(seen.Texts.size(), 6) << seen.Texts.join(" | ").toStdString();
	EXPECT_EQ(seen.Texts[0], QString("props/"));
	EXPECT_EQ(seen.Marks[0], QString("map"));
	EXPECT_EQ(seen.Texts[1], QString("Maps/Shared/")) << "the case of the disk";
	EXPECT_EQ(seen.Texts[2], QString("stuff/gone/"));
	EXPECT_EQ(seen.Marks[2], QString("uncompressed, missing"));
	EXPECT_EQ(seen.RowGroups[3], QString("common/another"));
	EXPECT_EQ(seen.Texts[3], QString("Maps/Shared/")) << "a folder of two projects is under each";
	EXPECT_EQ(seen.Texts[4], QString("textures/"));
	EXPECT_EQ(seen.RowGroups[4], QString(CIntegrationProject::TextureWorkspaceProject));
	// the folder of the model is one of the project's: no entry of its own; the browse entry last
	EXPECT_EQ(seen.Texts.size(), 6);
	EXPECT_EQ(seen.Texts[5], QString("Browse folders..."));
	// the entry with a name the file does not assign, said once with its file, line and the name
	EXPECT_TRUE(seen.Notes.contains("1 entry of the build workspace was not understood")) << seen.Notes.toStdString();
	EXPECT_FALSE(seen.Notes.contains("plain string literals")) << seen.Notes.toStdString();
	ASSERT_EQ(seen.Details.size(), 1);
	EXPECT_TRUE(seen.Details[0].startsWith("common/another/directories.py:2: WaterMapSourceDirectories")) << seen.Details[0].toStdString();
	EXPECT_TRUE(seen.Details[0].contains("EcosystemName is unknown")) << seen.Details[0].toStdString();
	// the slot has no file: the first folder of the list
	EXPECT_EQ(seen.Current, 0);

	// the endpoint's listing reports the same groups
	const QList<NLMTLUI::STextureFolder> folders = f.app()->session()->textureFolders(f.active()->path());
	ASSERT_EQ(folders.size(), 5);
	EXPECT_EQ(folders[0].Group, QString("common/props"));
	EXPECT_TRUE(folders[0].ModelProject);
	EXPECT_TRUE(folders[2].Missing);
	EXPECT_TRUE(folders[2].ToolTip.contains("cannot be used")) << folders[2].ToolTip.toStdString();
	EXPECT_TRUE(folders[0].ToolTip.contains("common/props/directories.py:3, MapSourceDirectories")) << folders[0].ToolTip.toStdString();
}

// Refresh of the dialog reads the build workspace again, for the lookup of the textures too: a texture that no folder had is found
// in the folder of a project that is new to the workspace, by the view, the material and the messages, without a selection made
TEST(CUTMtledIntegration, theRefreshOfTheDialogLooksTheTexturesUpAgain)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	QDir().mkpath(f.Project.file("stuff/maps"));
	ASSERT_TRUE(QFile::rename(f.Project.file("props/wood.png"), f.Project.file("stuff/maps/wood.png")));
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(clickInGrid(f, f.material("Wood")));
	f.settle();
	const auto notFound = [&f]() {
		for (const SLoadMessage &message : f.window()->messagesPanel()->messages())
			if (message.Text.contains("'wood.png' is not found"))
				return true;
		return false;
	};
	EXPECT_TRUE(notFound());
	EXPECT_FALSE(f.target()->resolveTexture("wood.png").ok());
	const QImage without = f.frame();
	f.Project.writeWorkspaceProject("common/new", "MapSourceDirectories = [ \"stuff/maps\" ]\n");
	const SDialogSeen seen = seeTheDialog(f, [](NLMTLUI::CTextureSelectDialog &dialog) { dialog.refreshButton()->click(); });
	ASSERT_EQ(seen.Shown, 1);
	f.settle(200);
	EXPECT_FALSE(notFound());
	const STextureResolution found = f.target()->resolveTexture("wood.png");
	EXPECT_TRUE(found.Path.endsWith("stuff/maps/wood.png")) << found.Message.toStdString();
	EXPECT_NE(without, f.frame()) << "the view shows the placeholder still";
	EXPECT_FALSE(f.active()->isDirty());
}

TEST(CUTMtledIntegration, withoutABuildWorkspaceTheDialogSaysSoOnce)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	ASSERT_TRUE(QDir(f.Project.workspace()).removeRecursively());
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(clickInGrid(f, f.material("Wood")));
	f.settle();
	const SDialogSeen seen = seeTheDialog(f);
	ASSERT_EQ(seen.Shown, 1);
	EXPECT_TRUE(seen.Groups.isEmpty());
	EXPECT_EQ(seen.Texts, QStringList() << "props/"
	                                    << "Browse folders...");
	EXPECT_EQ(seen.Marks[0], QString("folder of the model"));
	EXPECT_TRUE(seen.Notes.contains("No build workspace")) << seen.Notes.toStdString();
	EXPECT_TRUE(seen.Notes.contains(QDir::toNativeSeparators(f.Project.root() + "/leveldesign/workspace"))) << seen.Notes.toStdString();
	EXPECT_EQ(seen.Notes.count('\n'), 0) << "one message";
}

TEST(CUTMtledIntegration, aBurstOfWheelNotchesOrKeysOnASpinnerIsOneUndoStep)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(clickInGrid(f, f.material("Wood")));
	f.settle();
	NLMTLUI::CSpinner *spinners[2] = { static_cast<NLMTLUI::CSpinner *>(f.rollouts()->control(CParamKey(P_pOpacity))),
		static_cast<NLMTLUI::CSpinner *>(f.rollouts()->control(CParamKey(P_pSpecularLevel))) };
	QCheckBox *twoSided = static_cast<QCheckBox *>(f.rollouts()->control(CParamKey(P_bTwoSided)));
	ASSERT_TRUE(spinners[0] && spinners[1] && twoSided);
	for (NLMTLUI::CSpinner *spinner : spinners)
	{
		ASSERT_TRUE(spinner->isEnabled());
		spinner->setBurstPause(30);
	}
	QUndoStack *stack = f.active()->undoStack();
	ASSERT_EQ(stack->count(), 0);
	f.window()->activateWindow();
	processEvents();

	// bursts of random steps on one spinner or the other, each ended by a pause, by the focus going to the other
	// spinner, or by another control (a check box, a step of its own); every committed state is kept
	std::vector<CMaterialParams> committed;
	committed.push_back(f.params());
	const auto commit = [&]() {
		if (!(f.params() == committed.back()))
			committed.push_back(f.params());
	};
	quint32 seed = 20261130u;
	const auto random = [&seed](quint32 range) {
		seed = seed * 1664525u + 1013904223u;
		return (seed >> 8) % range;
	};
	int current = 0;
	spinners[current]->lineEdit()->setFocus();
	processEvents();
	for (int burst = 0; burst < 30; ++burst)
	{
		SCOPED_TRACE(burst);
		NLMTLUI::CSpinner *spinner = spinners[current];
		ASSERT_TRUE(spinner->hasFocus());
		const int steps = 1 + (int)random(5);
		for (int step = 0; step < steps; ++step)
		{
			const int direction = random(3) == 0 ? -1 : 1;
			if (random(2) == 0)
			{
				const QPointF at(spinner->width() / 2, spinner->height() / 2);
				QWheelEvent wheel(at, spinner->mapToGlobal(at.toPoint()), QPoint(), QPoint(0, 120 * direction), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
				QCoreApplication::sendEvent(spinner, &wheel);
			}
			else
			{
				keyClick(spinner->lineEdit(), direction > 0 ? Qt::Key_Up : Qt::Key_Down);
			}
		}
		// the edits of a burst land at once, as one step that grows
		EXPECT_LE(stack->count(), (int)committed.size());
		switch (random(3))
		{
		case 0:
			// a pause
			ASSERT_TRUE(waitUntil([spinner]() { return !spinner->isInBurst(); }, 30000));
			commit();
			break;
		case 1:
			// the other spinner
			current = 1 - current;
			spinners[current]->lineEdit()->setFocus();
			processEvents();
			EXPECT_FALSE(spinner->isInBurst());
			commit();
			break;
		default: {
			// another control, which keeps the focus where it was: the burst and the check box are two steps
			CMaterialParams afterBurst = f.params();
			emit twoSided->clicked(!twoSided->isChecked());
			EXPECT_FALSE(spinner->isInBurst());
			if (!(afterBurst == committed.back()))
				committed.push_back(afterBurst);
			commit();
			break;
		}
		}
		ASSERT_EQ(stack->count(), (int)committed.size() - 1);
	}
	ASSERT_GT(committed.size(), 10u);
	// undo returns every committed state in order, redo goes forth again
	for (int i = (int)committed.size() - 2; i >= 0; --i)
	{
		f.window()->undoAction()->trigger();
		ASSERT_TRUE(f.params() == committed[i]) << "undo to the state " << i;
	}
	EXPECT_FALSE(f.active()->isDirty());
	for (size_t i = 1; i < committed.size(); ++i)
	{
		f.window()->redoAction()->trigger();
		ASSERT_TRUE(f.params() == committed[i]) << "redo to the state " << i;
	}

	// a burst across an undo: the undo ends it, and an Escape after it takes nothing back over the undo
	NLMTLUI::CSpinner *spinner = spinners[0];
	spinner->setBurstPause(100000);
	spinner->lineEdit()->setFocus();
	processEvents();
	const int steps = stack->count();
	const int key = spinner->value() < spinner->maximum() - 2 ? Qt::Key_Up : Qt::Key_Down;
	keyClick(spinner->lineEdit(), key);
	keyClick(spinner->lineEdit(), key);
	ASSERT_TRUE(spinner->isInBurst());
	ASSERT_EQ(stack->count(), steps + 1);
	f.window()->undoAction()->trigger();
	EXPECT_FALSE(spinner->isInBurst());
	EXPECT_TRUE(f.params() == committed.back());
	keyClick(spinner->lineEdit(), Qt::Key_Escape);
	EXPECT_TRUE(f.params() == committed.back());
	EXPECT_EQ(stack->count(), steps + 1);
	EXPECT_TRUE(stack->canRedo()) << "the burst can be redone";
}

TEST(CUTMtledIntegration, eachSceneHasItsOwnHistory)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	f.Project.writeGltfModel("props/pair.gltf");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(clickInGrid(f, f.material("Wood")));
	typeInto(static_cast<NLMTLUI::CSpinner *>(f.rollouts()->control(CParamKey(P_pSelfIllumAmount))), "40");
	EXPECT_EQ(undoText(f), QString("Undo Self Illum"));
	EXPECT_TRUE(f.window()->isWindowModified());

	// another scene (its edits dropped by the fixture's answer): a history of its own, nothing to undo
	OPEN_OR_FAIL(f, "props/pair.gltf");
	IEditorDocument *pair = f.active();
	EXPECT_EQ(f.window()->undoGroup()->activeStack(), pair->undoStack());
	EXPECT_EQ(f.window()->undoGroup()->stacks().size(), 1);
	EXPECT_FALSE(f.window()->undoAction()->isEnabled()) << "the pair has no step";
	EXPECT_FALSE(f.window()->isWindowModified());
	ASSERT_TRUE(clickInGrid(f, f.material("Red")));
	QCheckBox *twoSided = static_cast<QCheckBox *>(f.rollouts()->control(CParamKey(P_bTwoSided)));
	clickAt(twoSided, QPoint(6, twoSided->height() / 2));
	EXPECT_EQ(undoText(f), QString("Undo 2-Sided"));
	EXPECT_TRUE(f.window()->windowTitle().contains("pair.gltf"));
	EXPECT_TRUE(f.window()->isWindowModified());

	// the undo keys act on the scene, also from a spinner's field
	NLMTLUI::CSpinner *selfIllum = static_cast<NLMTLUI::CSpinner *>(f.rollouts()->control(CParamKey(P_pSelfIllumAmount)));
	selfIllum->lineEdit()->setFocus();
	QKeyEvent undoKey(QEvent::ShortcutOverride, Qt::Key_Z, Qt::ControlModifier);
	QApplication::sendEvent(selfIllum->lineEdit(), &undoKey);
	EXPECT_FALSE(undoKey.isAccepted()) << "the field does not keep the undo key";
	f.window()->undoAction()->trigger();
	EXPECT_FALSE(pair->isDirty());
	EXPECT_FALSE(f.window()->isWindowModified());
	f.window()->redoAction()->trigger();
	EXPECT_TRUE(pair->isDirty());

	// the crate again: as on disk, with no history
	OPEN_OR_FAIL(f, "props/crate.obj");
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_EQ(f.window()->undoGroup()->activeStack(), f.active()->undoStack());
	EXPECT_FALSE(f.window()->undoAction()->isEnabled());
}

// ---------------------------------------------------------------------------------------------
// Where the NeL data is saved

TEST(CUTMtledIntegration, theNelDataSelectorOfTheMaterialPanel)
{
	CEditorFixture f;
	const QString gltf = f.Project.writeGltfModel("props/quads.gltf");
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	// a glTF without NeL data starts with the setting's place, the sidecar by default
	EXPECT_FALSE(f.settings().nelDataInFile());
	OPEN_OR_FAIL(f, "props/quads.gltf");
	CMaterialPanel *panel = f.window()->materialPanel();
	QComboBox *selector = panel->storageSelector();
	ASSERT_TRUE(selector->isVisibleTo(panel));
	EXPECT_TRUE(selector->isEnabled()) << selector->toolTip().toStdString();
	EXPECT_EQ(1, selector->currentIndex());
	EXPECT_FALSE(f.document()->metadataStorage().InFile);

	// the user chooses the file: one step of the model, remembered for the next glTF
	selector->setCurrentIndex(0);
	emit selector->activated(0);
	EXPECT_TRUE(f.document()->metadataStorage().InFile);
	EXPECT_TRUE(f.document()->isDirty());
	EXPECT_TRUE(f.settings().nelDataInFile());
	EXPECT_TRUE(selector->toolTip().contains("The materials assigned to its nodes are always written into the model file.")) << selector->toolTip().toStdString();
	// undone: the selector follows the model, the default goes back with the choice; redone: chosen again
	f.window()->undoAction()->trigger();
	EXPECT_EQ(1, selector->currentIndex());
	EXPECT_FALSE(f.document()->isDirty());
	EXPECT_FALSE(f.settings().nelDataInFile());
	f.window()->redoAction()->trigger();
	EXPECT_EQ(0, selector->currentIndex());
	EXPECT_TRUE(f.settings().nelDataInFile());
	// undone, then another edit takes the place of the step in the history: the choice is gone with its step, and the
	// default stays as its undo put it, through undo and redo of the edit
	f.window()->undoAction()->trigger();
	EXPECT_FALSE(f.settings().nelDataInFile());
	{
		const TMaterialId other = f.material("Red");
		ASSERT_NE(0u, other);
		QString edited;
		ASSERT_TRUE(f.document()->setParam((NLMTLDOC::TNodeId)other, CParamKey(P_pSelfIllumAmount), CParamValue::fromFloat(0.25f), 0, &edited))
		    << edited.toStdString();
	}
	EXPECT_FALSE(f.window()->redoAction()->isEnabled()) << "the edit took the place of the undone choice";
	EXPECT_FALSE(f.settings().nelDataInFile());
	EXPECT_EQ(1, selector->currentIndex());
	f.window()->undoAction()->trigger();
	EXPECT_FALSE(f.settings().nelDataInFile());
	f.window()->redoAction()->trigger();
	EXPECT_FALSE(f.settings().nelDataInFile());
	f.window()->undoAction()->trigger();
	EXPECT_FALSE(f.settings().nelDataInFile());
	f.window()->redoAction()->trigger();
	// the model's own place is chosen again for the rest of the test
	selector->setCurrentIndex(0);
	emit selector->activated(0);
	EXPECT_TRUE(f.document()->metadataStorage().InFile);
	EXPECT_TRUE(f.settings().nelDataInFile());

	// an edit saved goes into the file, not into a sidecar
	const TMaterialId red = f.material("Red");
	ASSERT_NE(0u, red);
	QString error;
	ASSERT_TRUE(f.document()->setParam((NLMTLDOC::TNodeId)red, CParamKey(P_bUnlighted), CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(f.controller()->saveActive(error)) << error.toStdString();
	QFile file(gltf);
	ASSERT_TRUE(file.open(QIODevice::ReadOnly));
	EXPECT_TRUE(file.readAll().contains("nel_material_script"));
	file.close();
	EXPECT_FALSE(QFileInfo::exists(f.Project.file("props/quads.nel.gltf")));
	// the move is done: nothing is left to say of it, the save writes one file
	EXPECT_FALSE(panel->storageNote()->isVisibleTo(panel));
	EXPECT_FALSE(f.window()->saveAction()->toolTip().contains("sidecar")) << f.window()->saveAction()->toolTip().toStdString();
	// back to the sidecar: Save names both files
	selector->setCurrentIndex(1);
	emit selector->activated(1);
	ASSERT_TRUE(f.controller()->saveActive(error)) << error.toStdString();
	EXPECT_TRUE(f.window()->saveAction()->toolTip().contains("into the sidecar 'quads.nel.gltf' and the material assignments into the model file 'quads.gltf'"))
	    << f.window()->saveAction()->toolTip().toStdString();

	// an OBJ keeps its data in the sidecar: the selector is shown disabled, with the reason
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(selector->isVisibleTo(panel));
	EXPECT_FALSE(selector->isEnabled());
	EXPECT_EQ(1, selector->currentIndex());
	EXPECT_TRUE(selector->toolTip().contains("Only a glTF model")) << selector->toolTip().toStdString();
}
