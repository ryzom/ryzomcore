/**
 * \file ut_mtled_rollouts.test.cpp
 * \brief The Material panel built from the catalogue: the same rollouts as the script, every
 * parameter on one control, and the binding to an edit target both ways.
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

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QUrl>
#include <QPushButton>
#include <QSettings>
#include <QUndoStack>

#include "test_events.h"
#include "widgets/elided_label.h"
#include "test_rollouts.h"
#include "test_tree.h"
#include "ui/material_panel.h"
#include "ui/material_rollouts.h"
#include "memory_document.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/map_button.h"
#include "widgets/rollout.h"
#include "widgets/spinner.h"

#include <gtest/gtest.h>

using namespace NLMTL;

namespace {

/// The chooser of the tests: answers with a fixed file and remembers what it was asked.
class CFakeChooser : public ITextureChooser
{
public:
	QString Answer;
	QString AskedCurrent;
	QString AskedTitle;
	int Asked = 0;
	QStringList Shown;

	bool chooseTexture(QWidget *parent, const QString &title, const QString &currentFile, QString &chosen) override
	{
		Q_UNUSED(parent);
		++Asked;
		AskedTitle = title;
		AskedCurrent = currentFile;
		chosen = Answer;
		return !Answer.isEmpty();
	}
	void showInFolder(const QString &file) override { Shown << file; }
};

/// A panel on a memory document with one material of each kind.
class CPanelFixture
{
public:
	CPanelFixture()
	    : m_Store(m_Scratch.filePath("settings.ini"), QSettings::IniFormat)
	    , m_States(&m_Store)
	    , Document(m_Scratch.filePath("project/graphics/model.max"))
	    , Panel(&m_States)
	{
		makeTestProject(m_Scratch);
		CMaterialParams stone = newMaterialParams("stone");
		stone.Version = ScriptVersion14;
		Stone = Document.addMaterial(stone);
		CMaterialParams standard;
		standard.Kind = MaterialOther;
		standard.Name = "standard";
		Standard = Document.addMaterial(standard);
		CMaterialParams locked = newMaterialParams("locked");
		Locked = Document.addMaterial(locked);
		Document.setReadOnly(Locked, "a file version the editor opens read-only");
		Panel.rollouts()->setTextureChooser(&Chooser);
		Panel.resize(360, 1000);
		Panel.show();
		select(Stone);
	}

	void select(TMaterialId id)
	{
		Panel.setTarget(Document.materials()->editTarget(id));
		processEvents();
	}

	CMaterialRollouts *rollouts() const { return Panel.rollouts(); }
	template <class T>
	T *control(TParamId param) const
	{
		return qobject_cast<T *>(Panel.rollouts()->control(CParamKey(param)));
	}
	template <class T>
	T *field(uint slot, TTexField field) const
	{
		return qobject_cast<T *>(Panel.rollouts()->control(CParamKey(textureParam(slot), field)));
	}
	const CMaterialParams &params(TMaterialId id) const { return *Document.params(id); }
	void openAll()
	{
		for (int i = 0; i < Panel.rolloutStack()->count(); ++i)
			Panel.rolloutStack()->rolloutAt(i)->setOpen(true);
		processEvents();
	}
	const CScratchDir &scratch() const { return m_Scratch; }
	QSettings &store() { return m_Store; }

private:
	CScratchDir m_Scratch;
	QSettings m_Store;
	NLMTLUI::CSettingsRolloutStateStore m_States;

public:
	CMemoryDocument Document;
	CMaterialPanel Panel;
	CFakeChooser Chooser;
	TMaterialId Stone = 0;
	TMaterialId Standard = 0;
	TMaterialId Locked = 0;
};

QString describe(const NLMTLUI::CRolloutLayout::SPlacement &p)
{
	return QString("%1 kind %2 row %3 column %4/%5 group %6").arg(p.Id).arg(p.Kind).arg(p.Row).arg(p.Column).arg(p.Columns).arg(p.GroupIndex);
}

NLMTL::TRollout scriptRollout(const QString &title)
{
	for (int r = 0; r < NLMTL::NumRollouts; ++r)
	{
		if (title == QString::fromUtf8(rolloutTitle((TRollout)r)))
			return (TRollout)r;
	}
	return NLMTL::NumRollouts;
}

} // namespace

TEST(CUTMtledRollouts, generatedRolloutsEqualTheTranscribedOnes)
{
	// the four rollouts the widgets tests transcribed from the script by hand
	for (const QString &title : NLMTLTEST::rolloutTitles())
	{
		SCOPED_TRACE(title.toStdString());
		NLMTLUI::CRolloutLayout *handLayout = nullptr;
		std::unique_ptr<QWidget> hand(NLMTLTEST::createPanel(title, 1.0, &handLayout));
		NLMTLUI::CRolloutLayout *generatedLayout = nullptr;
		std::unique_ptr<QWidget> generated(CMaterialRollouts::buildPanel(scriptRollout(title), 1.0, &generatedLayout));
		ASSERT_TRUE(handLayout && generatedLayout);

		// the same controls in the same order, rows, columns and groups
		const QVector<NLMTLUI::CRolloutLayout::SPlacement> a = handLayout->placements();
		const QVector<NLMTLUI::CRolloutLayout::SPlacement> b = generatedLayout->placements();
		ASSERT_EQ(a.size(), b.size());
		for (int i = 0; i < a.size(); ++i)
		{
			EXPECT_EQ(describe(a[i]), describe(b[i]));
			EXPECT_EQ(a[i].Align, b[i].Align) << a[i].Id.toStdString();
		}
		EXPECT_EQ(handLayout->rowCount(), generatedLayout->rowCount());
		const QVector<NLMTLUI::CRolloutLayout::SGroupPlacement> groupsA = handLayout->groups();
		const QVector<NLMTLUI::CRolloutLayout::SGroupPlacement> groupsB = generatedLayout->groups();
		ASSERT_EQ(groupsA.size(), groupsB.size());
		for (int i = 0; i < groupsA.size(); ++i)
			EXPECT_EQ(groupsA[i].Title, groupsB[i].Title);
		// at the legacy width the panels have the same size
		EXPECT_EQ(handLayout->sizeHint(), generatedLayout->sizeHint());
	}
}

TEST(CUTMtledRollouts, everyParameterOfTheScriptHasOneControl)
{
	CPanelFixture f;
	for (const CParamInfo &info : paramCatalogue())
	{
		SCOPED_TRACE(info.Name);
		const int count = f.rollouts()->bindingCount(CParamKey(info.Id));
		// the parameters with a control in the script, once; the derived flags not at all
		EXPECT_EQ(count, info.Control.empty() ? 0 : 1);
	}
	// the placement of each texture slot: its texmap fields, once
	const TTexField placed[] = { TexFieldUOffset, TexFieldVOffset, TexFieldUTiling, TexFieldVTiling, TexFieldUAngle, TexFieldVAngle, TexFieldWAngle,
		TexFieldWrapU, TexFieldWrapV, TexFieldMapChannel, TexFieldCropApply, TexFieldCropU, TexFieldCropV, TexFieldCropW, TexFieldCropH };
	for (uint slot = 0; slot < NumTextureSlots; ++slot)
	{
		for (TTexField field : placed)
			EXPECT_EQ(f.rollouts()->bindingCount(CParamKey(textureParam(slot), field)), 1) << slot << " " << field;
	}
	// the script's rollouts in its order, the multi bitmap one under the textures
	NLMTLUI::CRolloutStack *stack = f.Panel.rolloutStack();
	ASSERT_EQ(stack->count(), 9);
	const char *titles[] = { "NeL Basic Parameters", "NeL Material", "NeL Textures", "Additional bitmaps", "NeL Slot 1", "NeL Slot 2", "NeL Slot 3",
		"NeL Slot 4" };
	for (int i = 0; i < 8; ++i)
		EXPECT_EQ(stack->rolloutAt(i)->title(), QString(titles[i]));
	// after them the Maps of the page of a Standard material, which no page of a NeL Material shows: its controls
	// are none of the script's (the switch of the Opacity map has no parameter of the script at all)
	EXPECT_EQ(stack->rolloutAt(8)->title(), QString("Maps"));
	EXPECT_EQ(stack->rolloutAt(8), f.rollouts()->standardMapsRollout());
	EXPECT_FALSE(f.rollouts()->standardMapsRollout()->isVisibleTo(&f.Panel));
	EXPECT_EQ(0, f.rollouts()->bindingCount(CParamKey(StandardOpacityMapEnabled)));
	EXPECT_EQ(f.rollouts()->control(CParamKey(StandardOpacityMapEnabled)),
	    (QWidget *)f.rollouts()->standardMapCheck(CMaterialRollouts::StandardMapOpacity));
	EXPECT_FALSE(f.rollouts()->boundKeys().contains(CParamKey(StandardOpacityMapEnabled)));
	EXPECT_NE(f.rollouts()->control(CParamKey(enableSlotParam(0))), (QWidget *)f.rollouts()->standardMapCheck(CMaterialRollouts::StandardMapDiffuse));
	// the slot rollouts have the script's fifth "Texture" in the Arg0 lists of the right slots
	EXPECT_EQ(f.control<QComboBox>(stageParam(0, StageRgbArg0))->count(), 4);
	EXPECT_EQ(f.control<QComboBox>(stageParam(0, StageAlphaArg0))->count(), 5);
	EXPECT_EQ(f.control<QComboBox>(stageParam(1, StageRgbArg0))->count(), 5);
	EXPECT_EQ(f.control<QComboBox>(stageParam(3, StageRgbArg0))->count(), 5);
}

TEST(CUTMtledRollouts, eachControlKindSendsItsKeyAndValue)
{
	CPanelFixture f;
	f.openAll();
	QUndoStack *undo = f.Document.undoStack();

	// a check box: one change
	QCheckBox *twoSided = f.control<QCheckBox>(P_bTwoSided);
	ASSERT_TRUE(twoSided);
	clickAt(twoSided, QPoint(6, twoSided->height() / 2));
	ASSERT_EQ(f.Document.requests().size(), 1);
	EXPECT_EQ(f.Document.requests()[0].Key, CParamKey(P_bTwoSided));
	EXPECT_EQ(f.Document.requests()[0].Value, CParamValue::fromBool(true));
	EXPECT_EQ(f.Document.requests()[0].Interaction.Phase, SInteraction::Single);
	EXPECT_TRUE(f.params(f.Stone).bTwoSided);
	EXPECT_EQ(undo->count(), 1);

	// a percent spinner: shown 0..100, stored 0..1; a drag is one interaction and one undo step
	f.Document.clearRequests();
	NLMTLUI::CSpinner *opacity = f.control<NLMTLUI::CSpinner>(P_pOpacity);
	ASSERT_TRUE(opacity);
	EXPECT_EQ(opacity->value(), 100.0);
	const QPoint down = opacity->downArrowRect().center();
	sendMouse(opacity, QEvent::MouseButtonPress, down, Qt::LeftButton, Qt::LeftButton);
	sendMouse(opacity, QEvent::MouseMove, down + QPoint(0, 10), Qt::NoButton, Qt::LeftButton);
	sendMouse(opacity, QEvent::MouseMove, down + QPoint(0, 30), Qt::NoButton, Qt::LeftButton);
	sendMouse(opacity, QEvent::MouseButtonRelease, down + QPoint(0, 30), Qt::LeftButton, Qt::NoButton);
	const QVector<SEditRequest> &drag = f.Document.requests();
	ASSERT_GE(drag.size(), 4);
	EXPECT_EQ(drag.first().Interaction.Phase, SInteraction::Begin);
	EXPECT_EQ(drag.last().Interaction.Phase, SInteraction::End);
	const quint64 gesture = drag.first().Interaction.Id;
	EXPECT_NE(gesture, 0u);
	for (const SEditRequest &request : drag)
	{
		EXPECT_EQ(request.Key, CParamKey(P_pOpacity));
		EXPECT_EQ(request.Interaction.Id, gesture);
	}
	EXPECT_NEAR(f.params(f.Stone).pOpacity, opacity->value() / 100.0, 1e-5);
	EXPECT_LT(f.params(f.Stone).pOpacity, 0.9f);
	EXPECT_EQ(undo->count(), 2) << "the drag is one undo step";
	undo->undo();
	EXPECT_FLOAT_EQ(f.params(f.Stone).pOpacity, 1.f);
	EXPECT_EQ(opacity->value(), 100.0) << "the spinner follows the undo";
	undo->redo();

	// a typed value: one change
	f.Document.clearRequests();
	NLMTLUI::CSpinner *zbias = f.control<NLMTLUI::CSpinner>(P_fZBias);
	ASSERT_TRUE(zbias);
	zbias->lineEdit()->setFocus();
	zbias->lineEdit()->selectAll();
	typeText(zbias->lineEdit(), "0.25");
	keyClick(zbias->lineEdit(), Qt::Key_Return);
	ASSERT_FALSE(f.Document.requests().isEmpty());
	EXPECT_EQ(f.Document.requests().last().Interaction.Phase, SInteraction::Single);
	EXPECT_EQ(f.Document.requests().last().Key, CParamKey(P_fZBias));
	EXPECT_FLOAT_EQ(f.params(f.Stone).fZBias, 0.25f);

	// a drop-down: the 1-based item
	f.Document.clearRequests();
	QComboBox *operation = f.control<QComboBox>(stageParam(0, StageRgbOperation));
	ASSERT_TRUE(operation);
	operation->setFocus();
	const int before = operation->currentIndex();
	keyClick(operation, Qt::Key_Down);
	ASSERT_EQ(f.Document.requests().size(), 1);
	EXPECT_EQ(f.Document.requests()[0].Key, CParamKey(stageParam(0, StageRgbOperation)));
	EXPECT_EQ(f.Document.requests()[0].Value, CParamValue::fromInt(before + 2));
	EXPECT_EQ(f.params(f.Stone).Stages[0].iRgbOperation, before + 2);

	// a colour: the session of the colour selector is one interaction
	f.Document.clearRequests();
	NLMTLUI::CColorSwatch *diffuse = f.control<NLMTLUI::CColorSwatch>(P_cDiffuse);
	ASSERT_TRUE(diffuse);
	const int undoBefore = undo->count();
	clickAt(diffuse, QPoint(4, 4));
	NLMTLUI::CColorSelectorDialog *dialog = NLMTLUI::CColorSelectorDialog::shared(diffuse->window());
	ASSERT_EQ(dialog->target(), diffuse);
	dialog->setColor(QColor(200, 10, 10));
	dialog->setColor(QColor(10, 200, 10));
	dialog->close();
	processEvents();
	ASSERT_GE(f.Document.requests().size(), 4);
	EXPECT_EQ(f.Document.requests().first().Interaction.Phase, SInteraction::Begin);
	EXPECT_EQ(f.Document.requests().last().Interaction.Phase, SInteraction::End);
	EXPECT_EQ(undo->count(), undoBefore + 1);
	EXPECT_NEAR(f.params(f.Stone).cDiffuse.G, 200.f / 255.f, 1e-5);
	EXPECT_EQ(diffuse->color(), QColor(10, 200, 10));
}

TEST(CUTMtledRollouts, modelChangesUpdateTheControlsWithoutEdits)
{
	CPanelFixture f;
	f.openAll();
	CMaterialParams changed = f.params(f.Stone);
	// values set from outside the panel: through the target's own path (undo of edits made elsewhere)
	IMaterialEditTarget *target = f.Document.materials()->editTarget(f.Stone);
	target->requestEdit(CParamKey(P_pGlossiness), CParamValue::fromFloat(0.5f), SInteraction::single());
	target->requestEdit(CParamKey(P_cAmbient), CParamValue::fromColor(CColorF(1.f, 0.f, 0.f)), SInteraction::single());
	target->requestEdit(CParamKey(P_iBlendSrcFunc), CParamValue::fromInt(7), SInteraction::single());
	target->requestEdit(CParamKey(P_bAlphaTest), CParamValue::fromBool(true), SInteraction::single());
	f.Document.clearRequests();
	f.Document.undoStack()->undo();
	f.Document.undoStack()->redo();
	EXPECT_EQ(f.control<NLMTLUI::CSpinner>(P_pGlossiness)->value(), 50.0);
	EXPECT_EQ(f.control<NLMTLUI::CColorSwatch>(P_cAmbient)->color(), QColor(255, 0, 0));
	EXPECT_EQ(f.control<QComboBox>(P_iBlendSrcFunc)->currentIndex(), 6);
	EXPECT_TRUE(f.control<QCheckBox>(P_bAlphaTest)->isChecked());
	EXPECT_TRUE(f.Document.requests().isEmpty()) << "showing a value sends no edit";

	// another material: every control takes its values
	CMaterialParams other = newMaterialParams("other");
	other.pGlossiness = 0.2f;
	const TMaterialId id = f.Document.addMaterial(other);
	f.select(id);
	EXPECT_EQ(f.control<NLMTLUI::CSpinner>(P_pGlossiness)->value(), 20.0);
	EXPECT_EQ(f.Panel.title(), QString("other"));
	EXPECT_TRUE(f.Document.requests().isEmpty());
}

TEST(CUTMtledRollouts, enableStatesFollowTheShaderType)
{
	CPanelFixture f;
	f.openAll();
	QComboBox *shader = f.control<QComboBox>(P_iShaderType);
	ASSERT_TRUE(shader);
	CMaterialRollouts *r = f.rollouts();
	for (int type = ShaderNormal; type <= ShaderPerPixelLightingNoSpec; ++type)
	{
		SCOPED_TRACE(type);
		f.Document.clearRequests();
		// the drop-down asks for the preset, which sets the derived flags with the type
		shader->setFocus();
		shader->setCurrentIndex(type == ShaderNormal ? 1 : type - 2);
		keyClick(shader, type == ShaderNormal ? Qt::Key_Up : Qt::Key_Down);
		ASSERT_EQ(f.Document.requests().size(), 1);
		EXPECT_EQ(f.Document.requests()[0].Kind, SEditRequest::KindPreset);
		EXPECT_EQ(f.Document.requests()[0].Preset, PresetShaderType);
		ASSERT_EQ(f.params(f.Stone).iShaderType, type);
		const CEnableState state = enableState(f.params(f.Stone));
		for (const CParamKey &key : r->boundKeys())
		{
			// (the rules of the script are about its parameters: not a texmap field, nor a value of a Standard material)
			if (!key.isParam())
				continue;
			EXPECT_EQ(r->control(key)->isEnabled(), state.Enabled[key.Param]) << paramKeyName(key);
		}
		EXPECT_EQ(r->alphaPresetButton(AlphaPresetBlend)->isEnabled(), state.AlphaPresets);
		EXPECT_EQ(r->stagePresetButton()->isEnabled(), state.StagePresets);
		EXPECT_EQ(r->vertexProgramControl()->isEnabled(), state.VertexProgram);
		for (uint slot = 0; slot < NumTextureSlots; ++slot)
			EXPECT_EQ(qobject_cast<QCheckBox *>(r->control(CParamKey(enableSlotParam(slot))))->text(), QString::fromUtf8(state.SlotCaption[slot].c_str()));
	}
}

TEST(CUTMtledRollouts, presetsAreRequested)
{
	CPanelFixture f;
	f.openAll();
	CMaterialRollouts *r = f.rollouts();
	// the alpha presets need Alpha Blend
	EXPECT_FALSE(r->alphaPresetButton(AlphaPresetAdditive)->isEnabled());
	clickAt(f.control<QCheckBox>(P_bAlphaBlend), QPoint(6, 6));
	ASSERT_TRUE(r->alphaPresetButton(AlphaPresetAdditive)->isEnabled());
	f.Document.clearRequests();
	clickAt(r->alphaPresetButton(AlphaPresetAdditive));
	ASSERT_EQ(f.Document.requests().size(), 1);
	EXPECT_EQ(f.Document.requests()[0].Preset, PresetAlpha);
	EXPECT_EQ(f.Document.requests()[0].PresetValue, (sint32)AlphaPresetAdditive);
	EXPECT_EQ(f.params(f.Stone).iBlendSrcFunc, 1);
	EXPECT_EQ(f.params(f.Stone).iBlendDestFunc, 1);
	EXPECT_EQ(f.control<QComboBox>(P_iBlendDestFunc)->currentIndex(), 0);
	clickAt(r->alphaPresetButton(AlphaPresetAlphaAdditive));
	EXPECT_EQ(f.params(f.Stone).iBlendSrcFunc, 3);
	clickAt(r->alphaPresetButton(AlphaPresetBlend));
	EXPECT_EQ(f.params(f.Stone).iBlendDestFunc, 4);

	// Setup Texture Slots with the preset of the list: one undo step for every field it sets
	f.Document.clearRequests();
	QComboBox *presets = f.control<QComboBox>(P_iShader);
	presets->setFocus();
	keyClick(presets, Qt::Key_Down);
	keyClick(presets, Qt::Key_Down);
	EXPECT_EQ(f.params(f.Stone).iShader, 3);
	const int undoBefore = f.Document.undoStack()->count();
	clickAt(r->stagePresetButton());
	ASSERT_FALSE(f.Document.requests().isEmpty());
	EXPECT_EQ(f.Document.requests().last().Preset, PresetStage);
	EXPECT_EQ(f.Document.requests().last().PresetValue, 3);
	EXPECT_TRUE(f.params(f.Stone).Slots[1].Enabled);
	EXPECT_EQ(f.Document.undoStack()->count(), undoBefore + 1);
	EXPECT_TRUE(f.control<QCheckBox>(enableSlotParam(1))->isChecked());
}

TEST(CUTMtledRollouts, readOnlyAndStandardMaterials)
{
	CPanelFixture f;
	f.openAll();
	// a material that cannot be edited: the reason on top, nothing takes edits
	f.select(f.Locked);
	EXPECT_TRUE(f.Panel.messageText().contains("read-only"));
	for (const CParamKey &key : f.rollouts()->boundKeys())
		EXPECT_FALSE(f.rollouts()->control(key)->isEnabled()) << paramKeyName(key);
	EXPECT_TRUE(f.rollouts()->rollout(CMaterialRollouts::RolloutMaterial)->isVisibleTo(&f.Panel));

	// a Standard material: its reason, no rollouts, and the conversion disabled with why it cannot be made, which the
	// message area says too
	f.select(f.Standard);
	EXPECT_TRUE(f.Panel.messageText().contains("Standard"));
	EXPECT_FALSE(f.rollouts()->rollout(CMaterialRollouts::RolloutBasic)->isVisibleTo(&f.Panel));
	QString convertReason;
	ASSERT_FALSE(f.Document.materials()->editTarget(f.Standard)->canConvertToNel(convertReason));
	EXPECT_TRUE(f.Panel.convertButton()->isVisibleTo(&f.Panel));
	EXPECT_FALSE(f.Panel.convertButton()->isEnabled());
	EXPECT_EQ(convertReason, f.Panel.convertButton()->toolTip());
	EXPECT_TRUE(f.Panel.messageText().contains(convertReason)) << f.Panel.messageText().toStdString();

	// back to a NeL material
	f.select(f.Stone);
	EXPECT_TRUE(f.Panel.messageText().isEmpty() || !f.Panel.messageText().contains("Standard"));
	EXPECT_TRUE(f.rollouts()->rollout(CMaterialRollouts::RolloutBasic)->isVisibleTo(&f.Panel));
	EXPECT_TRUE(f.control<QCheckBox>(P_bTwoSided)->isEnabled());
	EXPECT_FALSE(f.Panel.convertButton()->isVisibleTo(&f.Panel));

	// a sub-material names its Multi/Sub-Object and slot in the title
	QVector<CMaterialParams> subs;
	subs << newMaterialParams("roof") << newMaterialParams("door");
	const TMaterialId multi = f.Document.addMultiSub("house", subs);
	f.select(f.Document.subMaterialIds(multi)[1]);
	EXPECT_EQ(f.Panel.title(), QString("door (house, ID 2)"));
	f.Panel.setTarget(nullptr);
	EXPECT_EQ(f.Panel.title(), QString("No material selected"));
}

TEST(CUTMtledRollouts, textureSlotFlows)
{
	CPanelFixture f;
	f.openAll();
	CMaterialRollouts *r = f.rollouts();
	const QString graphics = f.scratch().filePath("project/graphics");
	f.scratch().make(QStringList() << "project/graphics/textures/stone.tga" << "project/graphics/textures/moss.png");
	QString error;
	ASSERT_TRUE(f.Document.setGraphicsFolder(graphics, QStringList() << "textures", error)) << error.toStdString();

	// the new material has the single texture preset: slot 1 enabled and empty
	NLMTLUI::CMapButton *button = r->mapButton(0);
	ASSERT_TRUE(button);
	EXPECT_TRUE(button->isEnabled());
	EXPECT_TRUE(button->isNone());

	// a click opens the dialog; its file goes to the target, which stores the authored path
	f.Chooser.Answer = graphics + "/textures/stone.tga";
	clickAt(button);
	EXPECT_EQ(f.Chooser.Asked, 1);
	ASSERT_FALSE(f.Document.requests().isEmpty());
	const SEditRequest &request = f.Document.requests().last();
	EXPECT_EQ(request.Kind, SEditRequest::KindTexture);
	EXPECT_EQ(request.Texture.Kind, STextureChange::SetFile);
	EXPECT_EQ(request.Texture.Slot, 0u);
	EXPECT_EQ(request.Texture.AbsolutePath, f.Chooser.Answer);
	EXPECT_EQ(f.params(f.Stone).Slots[0].Kind, TexMapBitmap);
	EXPECT_EQ(QString::fromUtf8(f.params(f.Stone).Slots[0].File.c_str()), QString("R:\\graphics\\textures\\stone.tga"));
	EXPECT_FALSE(button->isNone());
	EXPECT_TRUE(button->displayText().contains("stone.tga"));
	EXPECT_FALSE(button->hasError());

	// the dialog opens on the current file the next time
	f.Chooser.Answer.clear();
	clickAt(button);
	EXPECT_EQ(QDir::fromNativeSeparators(f.Chooser.AskedCurrent), graphics + "/textures/stone.tga");

	// an authored path that does not resolve shows the error with the resolver's message
	IMaterialEditTarget *target = f.Document.materials()->editTarget(f.Stone);
	target->requestEdit(CParamKey(textureParam(0), TexFieldFile), CParamValue::fromString("R:\\graphics\\textures\\missing.tga"), SInteraction::single());
	EXPECT_TRUE(button->hasError());
	EXPECT_TRUE(button->errorMessage().contains("missing"));

	// the menu: clear, and the switch to a multi bitmap
	std::unique_ptr<QMenu> menu(button->createMenu());
	QAction *multi = nullptr;
	QAction *clear = nullptr;
	for (QAction *action : menu->actions())
	{
		if (action->text() == "Multi Bitmap")
			multi = action;
		if (action->text() == "Clear")
			clear = action;
	}
	ASSERT_TRUE(multi && clear);
	EXPECT_TRUE(multi->isEnabled());
	multi->trigger();
	EXPECT_EQ(f.params(f.Stone).Slots[0].Kind, TexMapMultiBitmap);
	EXPECT_EQ(r->multiBitmapSlot(), 0);
	EXPECT_TRUE(r->rollout(CMaterialRollouts::RolloutMultiBitmap)->isVisibleTo(&f.Panel));
	EXPECT_EQ(r->multiFileField(0)->text(), QString("R:\\graphics\\textures\\missing.tga"));

	// the Get of an ID of the multi bitmap
	f.Chooser.Answer = graphics + "/textures/moss.png";
	clickAt(r->multiFileGetButton(2));
	EXPECT_EQ(f.Document.requests().last().Texture.Kind, STextureChange::SetMultiFile);
	EXPECT_EQ(f.Document.requests().last().Texture.MultiIndex, 2);
	EXPECT_EQ(QString::fromUtf8(f.params(f.Stone).Slots[0].MultiFiles[2].c_str()), QString("R:\\graphics\\textures\\moss.png"));
	EXPECT_EQ(r->multiFileField(2)->text(), QString("R:\\graphics\\textures\\moss.png"));

	// a texture file dropped on the field of an ID is that ID's, as Get makes it; another file is not taken
	{
		QWidget *field = r->multiFileField(3)->parentWidget();
		ASSERT_TRUE(field);
		const auto drop = [field](const QString &path) {
			QMimeData data;
			data.setUrls(QList<QUrl>() << QUrl::fromLocalFile(path));
			QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
			QApplication::sendEvent(field, &enter);
			if (!enter.isAccepted())
				return false;
			QDropEvent dropped(QPointF(5, 5), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
			QApplication::sendEvent(field, &dropped);
			return dropped.isAccepted();
		};
		f.Document.clearRequests();
		EXPECT_FALSE(drop(graphics + "/textures/notes.txt"));
		EXPECT_TRUE(f.Document.requests().isEmpty());
		EXPECT_TRUE(drop(graphics + "/textures/moss.png"));
		ASSERT_FALSE(f.Document.requests().isEmpty());
		EXPECT_EQ(f.Document.requests().last().Texture.Kind, STextureChange::SetMultiFile);
		EXPECT_EQ(f.Document.requests().last().Texture.MultiIndex, 3);
		EXPECT_EQ(r->multiFileField(3)->text(), QString("R:\\graphics\\textures\\moss.png"));
	}

	// the menu of an ID: Clear, Copy and Paste as on a map button, with the reason where the file cannot change
	{
		const auto entry = [](const std::unique_ptr<QMenu> &of, const char *text) -> QAction * {
			for (QAction *action : of->actions())
				if (action->text() == QLatin1String(text))
					return action;
			return nullptr;
		};
		std::unique_ptr<QMenu> withFile(r->createMultiFileMenu(3));
		ASSERT_TRUE(withFile && entry(withFile, "Clear") && entry(withFile, "Copy") && entry(withFile, "Paste"));
		EXPECT_TRUE(entry(withFile, "Clear")->isEnabled());
		ASSERT_TRUE(entry(withFile, "Copy")->isEnabled());
		entry(withFile, "Copy")->trigger();
		std::unique_ptr<QMenu> withoutFile(r->createMultiFileMenu(4));
		ASSERT_TRUE(withoutFile);
		EXPECT_FALSE(entry(withoutFile, "Clear")->isEnabled());
		EXPECT_FALSE(entry(withoutFile, "Copy")->isEnabled());
		ASSERT_TRUE(entry(withoutFile, "Paste")->isEnabled()) << QApplication::clipboard()->text().toStdString();
		f.Document.clearRequests();
		entry(withoutFile, "Paste")->trigger();
		ASSERT_FALSE(f.Document.requests().isEmpty());
		EXPECT_EQ(f.Document.requests().last().Texture.Kind, STextureChange::SetMultiFile);
		EXPECT_EQ(f.Document.requests().last().Texture.MultiIndex, 4);
		EXPECT_EQ(r->multiFileField(4)->text(), QString("R:\\graphics\\textures\\moss.png"));
		withFile.reset(r->createMultiFileMenu(4));
		entry(withFile, "Clear")->trigger();
		EXPECT_EQ(f.Document.requests().last().Texture.Kind, STextureChange::ClearMultiFile);
		EXPECT_TRUE(r->multiFileField(4)->text().isEmpty());
		const QString reason("The file is read-only.");
		f.Document.setReadOnly(f.Stone, reason);
		withFile.reset(r->createMultiFileMenu(3));
		ASSERT_TRUE(withFile);
		EXPECT_FALSE(entry(withFile, "Clear")->isEnabled());
		EXPECT_EQ(reason, entry(withFile, "Clear")->toolTip());
		EXPECT_FALSE(entry(withFile, "Paste")->isEnabled());
		EXPECT_EQ(reason, entry(withFile, "Paste")->toolTip());
		EXPECT_TRUE(withFile->toolTipsVisible());
		EXPECT_TRUE(entry(withFile, "Copy")->isEnabled());
		f.Document.setReadOnly(f.Stone, QString());
	}

	// the backend says the kind cannot change: the entries are disabled with the reason
	f.Document.setTextureKindChangeable(false);
	emit target->stateChanged();
	menu.reset(button->createMenu());
	for (QAction *action : menu->actions())
	{
		if (action->text() == "Bitmap")
		{
			EXPECT_FALSE(action->isEnabled());
			EXPECT_FALSE(action->toolTip().isEmpty());
		}
	}
	f.Document.setTextureKindChangeable(true);

	// the placement: the triangle of the map button opens the panel under the row
	EXPECT_TRUE(button->isExpandable());
	EXPECT_FALSE(r->isPlacementOpen(0));
	EXPECT_FALSE(r->placementPanel(0)->isVisibleTo(&f.Panel));
	clickAt(button, button->expanderRect().center());
	EXPECT_TRUE(r->isPlacementOpen(0));
	processEvents();
	EXPECT_TRUE(r->placementPanel(0)->isVisibleTo(&f.Panel));
	EXPECT_EQ(f.Chooser.Asked, 3) << "the triangle does not open the dialog";
	// a placement value goes to the slot's texmap; the angles are shown in degrees
	f.Document.clearRequests();
	NLMTLUI::CSpinner *angle = f.field<NLMTLUI::CSpinner>(0, TexFieldWAngle);
	ASSERT_TRUE(angle);
	EXPECT_TRUE(angle->isEnabled());
	angle->lineEdit()->setFocus();
	angle->lineEdit()->selectAll();
	typeText(angle->lineEdit(), "90");
	keyClick(angle->lineEdit(), Qt::Key_Return);
	ASSERT_FALSE(f.Document.requests().isEmpty());
	EXPECT_EQ(f.Document.requests().last().Key, CParamKey(textureParam(0), TexFieldWAngle));
	EXPECT_NEAR(f.params(f.Stone).Slots[0].WAngle, 3.14159265f / 2.f, 1e-4f);
	QCheckBox *wrapU = f.field<QCheckBox>(0, TexFieldWrapU);
	ASSERT_TRUE(wrapU);
	EXPECT_TRUE(wrapU->isChecked());
	clickAt(wrapU, QPoint(6, wrapU->height() / 2));
	EXPECT_FALSE(f.params(f.Stone).Slots[0].WrapU);

	// clear: the slot is empty, the placement closes
	f.Document.clearRequests();
	emit button->clearRequested();
	EXPECT_EQ(f.Document.requests().last().Texture.Kind, STextureChange::Clear);
	EXPECT_EQ(f.params(f.Stone).Slots[0].Kind, TexMapNone);
	EXPECT_TRUE(button->isNone());
	EXPECT_FALSE(button->isExpandable());
	EXPECT_FALSE(r->placementPanel(0)->isVisibleTo(&f.Panel));
	EXPECT_FALSE(r->rollout(CMaterialRollouts::RolloutMultiBitmap)->isVisibleTo(&f.Panel));
}

// The button of a texture slot that holds a cube map says "Cube Map", and its tooltip lists the bitmaps by the faces as the
// Reflect/Refract texmap names them (up, down, left, right, front, back: the faces +Z, -Z, -X, +X, -Y, +Y), with no
// bitmap where a face has none, and that the panel has no field to change them; it opens no placement
TEST(CUTMtledRollouts, aCubeMapListsItsBitmaps)
{
	CPanelFixture f;
	f.openAll();
	CMaterialParams cubed = newMaterialParams("cubed");
	cubed.Version = ScriptVersion14;
	cubed.Slots[1].Enabled = true;
	cubed.Slots[1].Kind = TexMapCube;
	cubed.Slots[1].Name = "Map #27";
	const char *files[NumCubeFaces] = { "R:\\t\\rt.png", "R:\\t\\lf.png", "R:\\t\\bk.png", "R:\\t\\fr.png", "R:\\t\\up.png", "" };
	for (uint face = 0; face < NumCubeFaces; ++face)
		cubed.Slots[1].CubeFiles[face] = files[face];
	f.select(f.Document.addMaterial(cubed));
	NLMTLUI::CMapButton *button = f.rollouts()->mapButton(1);
	ASSERT_TRUE(button);
	EXPECT_TRUE(button->displayText().contains("Map #27")) << button->displayText().toStdString();
	EXPECT_TRUE(button->displayText().contains("Cube Map")) << button->displayText().toStdString();
	EXPECT_EQ(QString("Up: up.png\nDown: no bitmap\nLeft: lf.png\nRight: rt.png\nFront: fr.png\nBack: bk.png\n"
	                  "The panel shows the bitmaps of a cube map; it has no field to change them."),
	    button->note());
	EXPECT_TRUE(button->toolTip().endsWith(button->note())) << button->toolTip().toStdString();
	EXPECT_FALSE(button->isExpandable());
	EXPECT_FALSE(button->hasError());
}

// A coordinate of a placement with keys is greyed, and the reason says whether View > Play Animation moves it: only
// where the material exports its texture matrix, on a node that exports its animated materials
TEST(CUTMtledRollouts, anAnimatedCoordinateSaysWhetherPlayMovesIt)
{
	CPanelFixture f;
	CMaterialParams moving = newMaterialParams("moving");
	moving.Version = ScriptVersion14;
	moving.Slots[0].Enabled = true;
	moving.Slots[0].Kind = TexMapBitmap;
	moving.Slots[0].File = "a.png";
	moving.Slots[0].Tracks[TexMatUOffset].Keys.push_back(CTrackKey(0, 0.f));
	moving.Slots[0].Tracks[TexMatUOffset].Keys.push_back(CTrackKey(4800, 1.f));
	moving.bExportTextureMatrix = true;
	CMaterialParams still = moving;
	still.Name = "still";
	still.bExportTextureMatrix = false;
	const TMaterialId movingId = f.Document.addMaterial(moving);
	const TMaterialId stillId = f.Document.addMaterial(still);

	f.select(movingId);
	QWidget *offset = f.field<QWidget>(0, TexFieldUOffset);
	ASSERT_TRUE(offset);
	EXPECT_FALSE(offset->isEnabled());
	EXPECT_TRUE(offset->toolTip().startsWith("U Offset is animated in the file (2 keys): View > Play Animation plays it on a node that exports its animated "
	                                         "materials (Export animated materials, and in a .max file Allow automatic animation)"))
	    << offset->toolTip().toStdString();

	f.select(stillId);
	offset = f.field<QWidget>(0, TexFieldUOffset);
	ASSERT_TRUE(offset);
	EXPECT_FALSE(offset->isEnabled());
	EXPECT_TRUE(offset->toolTip().startsWith("U Offset is animated in the file (2 keys), but the material exports no texture matrix: View > Play Animation "
	                                         "does not move it, nor does the game"))
	    << offset->toolTip().toStdString();
	EXPECT_FALSE(offset->toolTip().contains("plays it")) << offset->toolTip().toStdString();
}

TEST(CUTMtledRollouts, aReadOnlyStandardMaterialSaysItsReasonOnce)
{
	CPanelFixture f;
	const QString reason("The model is read-only on disk in this test.");
	f.Document.setReadOnly(f.Standard, reason);
	f.select(f.Standard);
	QString convert;
	ASSERT_FALSE(f.Document.materials()->editTarget(f.Standard)->canConvertToNel(convert));
	ASSERT_EQ(convert, reason);
	EXPECT_EQ(f.Panel.messageText().count(reason), 1) << f.Panel.messageText().toStdString();
	EXPECT_TRUE(f.Panel.convertButton()->isVisibleTo(&f.Panel));
	EXPECT_FALSE(f.Panel.convertButton()->isEnabled());
	EXPECT_EQ(reason, f.Panel.convertButton()->toolTip());
}

TEST(CUTMtledRollouts, theTitleSaysWhereASubMaterialWithoutANameIs)
{
	CPanelFixture f;
	QVector<CMaterialParams> subs;
	subs << newMaterialParams("") << newMaterialParams("named");
	const TMaterialId multi = f.Document.addMultiSub("multi", subs);
	const QVector<TMaterialId> ids = f.Document.subMaterialIds(multi);
	ASSERT_EQ(ids.size(), 2);
	f.select(ids[0]);
	EXPECT_EQ(f.Panel.title(), QString("(no name) (multi, ID 1)"));
	EXPECT_TRUE(f.Panel.nameEdit()->text().isEmpty());
	EXPECT_EQ(f.Panel.nameEdit()->placeholderText(), QString("(no name)"));
	EXPECT_EQ(f.Panel.titleContext()->text(), QString("(multi, ID 1)"));
	EXPECT_FALSE(f.Panel.titleContext()->isHidden());
	f.select(ids[1]);
	EXPECT_EQ(f.Panel.nameEdit()->text(), QString("named"));
	EXPECT_EQ(f.Panel.titleContext()->text(), QString("(multi, ID 2)"));
	f.select(f.Stone);
	EXPECT_EQ(f.Panel.nameEdit()->text(), QString("stone"));
	EXPECT_TRUE(f.Panel.titleContext()->isHidden());
}

// Names of any length leave the panel its width: where a sub-material is and where it is used are cut or wrapped, whole in their
// tooltips
TEST(CUTMtledRollouts, longNamesDoNotWidenThePanel)
{
	CPanelFixture f;
	const TMaterialId plain = f.Document.addMultiSub("multi", QVector<CMaterialParams>() << newMaterialParams("part"));
	const std::string name = "a_multi_sub_object_whose_name_goes_on_and_on_without_a_single_space_in_it_to_wrap_at";
	const TMaterialId multi = f.Document.addMultiSub(name.c_str(), QVector<CMaterialParams>() << newMaterialParams("part"));
	// (in the use line: what holds a material no node uses)
	const QString holder = "sub-material 1 of '" + QString::fromStdString(name) + "'";
	const TMaterialId held = f.Document.addHeldMaterial(newMaterialParams("held"), holder);
	f.select(f.Document.subMaterialIds(plain)[0]);
	processEvents();
	const int width = f.Panel.minimumSizeHint().width();
	f.select(f.Document.subMaterialIds(multi)[0]);
	processEvents();
	EXPECT_EQ(width, f.Panel.minimumSizeHint().width());
	EXPECT_EQ(QString("(%1, ID 1)").arg(QString::fromStdString(name)), f.Panel.titleContext()->text());
	EXPECT_TRUE(f.Panel.titleContext()->isElided());
	EXPECT_TRUE(f.Panel.titleContext()->displayedText().endsWith("ID 1)")) << f.Panel.titleContext()->displayedText().toStdString();
	f.select(held);
	processEvents();
	EXPECT_EQ(width, f.Panel.minimumSizeHint().width());
	EXPECT_TRUE(f.Panel.useLabel()->text().contains("held by sub-material 1 of 'a_multi_sub_obj")) << f.Panel.useLabel()->text().toStdString();
	EXPECT_FALSE(f.Panel.useLabel()->text().contains(holder)) << f.Panel.useLabel()->text().toStdString();
	EXPECT_TRUE(f.Panel.useLabel()->toolTip().contains(holder)) << f.Panel.useLabel()->toolTip().toStdString();
}

TEST(CUTMtledRollouts, widerPanelsShowTheLongerTexts)
{
	CPanelFixture f;
	f.openAll();
	NLMTLUI::CRolloutLayout *layout = f.rollouts()->layout(CMaterialRollouts::RolloutMaterial);
	f.Panel.resize(360, 1000);
	processEvents();
	const int narrow = layout->placement("btSetAlphaAdd").ControlRect.width();
	f.Panel.resize(520, 1000);
	processEvents();
	const int wide = layout->placement("btSetAlphaAdd").ControlRect.width();
	EXPECT_GT(wide, narrow + 30);
	// up to the width where the longest texts fit, and no further: the rollouts stay dense
	EXPECT_GE(layout->parentWidget()->width(), 440);
	EXPECT_LE(layout->parentWidget()->width(), qRound(NLMTLUI::CRolloutLayout::LegacyWidth * CMaterialPanel::MaximumWidthFactor) + 8);
	f.Panel.resize(900, 1000);
	processEvents();
	EXPECT_LE(layout->parentWidget()->width(), qRound(NLMTLUI::CRolloutLayout::LegacyWidth * CMaterialPanel::MaximumWidthFactor) + 8);
	// never narrower than the legacy rollout
	f.Panel.resize(240, 1000);
	processEvents();
	EXPECT_GE(layout->parentWidget()->width(), NLMTLUI::CRolloutLayout::LegacyWidth);
}

TEST(CUTMtledRollouts, openRolloutsAreRemembered)
{
	CScratchDir scratch;
	QSettings settings(scratch.filePath("settings.ini"), QSettings::IniFormat);
	NLMTLUI::CSettingsRolloutStateStore store(&settings);
	{
		CMaterialPanel panel(&store);
		NLMTLUI::CRolloutStack *stack = panel.rolloutStack();
		// the script's initial states: the basic parameters open, the others rolled up
		EXPECT_TRUE(stack->rollout("NeL Basic Parameters")->isOpen());
		EXPECT_FALSE(stack->rollout("NeL Material")->isOpen());
		clickAt(stack->rollout("NeL Material")->titleButton());
		EXPECT_TRUE(stack->rollout("NeL Material")->isOpen());
		clickAt(stack->rollout("NeL Basic Parameters")->titleButton());
	}
	CMaterialPanel again(&store);
	EXPECT_TRUE(again.rolloutStack()->rollout("NeL Material")->isOpen());
	EXPECT_FALSE(again.rolloutStack()->rollout("NeL Basic Parameters")->isOpen());
}
