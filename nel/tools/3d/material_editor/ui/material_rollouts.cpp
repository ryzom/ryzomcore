/**
 * \file material_rollouts.cpp
 * \brief The rollouts of the NeL Material script, built from the parameter catalogue and a layout
 * description per rollout, and bound both ways to the material being edited.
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
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QToolTip>

#include "ui/material_rollouts.h"
#include "doc/path_text.h"
#include "doc/param_diff.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/derived_palette.h"
#include "widgets/elided_label.h"
#include "widgets/map_button.h"
#include "widgets/rollout.h"
#include "widgets/severity_colours.h"
#include "widgets/spinner.h"

#include <nel/misc/common.h>
#include <nel/misc/debug.h>

#include <cmath>
#include <functional>
#include <memory>

using namespace NLMTLUI;

const char *CMaterialRollouts::MultiBitmapTitle = "Additional bitmaps";

namespace {

const double s_RadiansToDegrees = 180.0 / 3.14159265358979323846;

/// What a view shows when no material is bound.
const NLMTL::CMaterialParams &emptyParams()
{
	static const NLMTL::CMaterialParams s_Empty;
	return s_Empty;
}

QString fromStd(const std::string &text)
{
	return QString::fromUtf8(text.c_str());
}

QColor toQColor(const NLMTL::CColorF &colour)
{
	return QColor(qBound(0, (int)std::floor(colour.R * 255.f + 0.5f), 255), qBound(0, (int)std::floor(colour.G * 255.f + 0.5f), 255),
	    qBound(0, (int)std::floor(colour.B * 255.f + 0.5f), 255));
}

NLMTL::CColorF toColorF(const QColor &colour)
{
	return NLMTL::CColorF((float)colour.red() / 255.f, (float)colour.green() / 255.f, (float)colour.blue() / 255.f);
}

// ---------------------------------------------------------------------------------------------
// The layout descriptions: what the catalogue does not say about the controls of a rollout

enum TEntryKind
{
	EntryParam, ///< the control of a parameter, captioned with its catalogue label
	EntryParamNoCaption, ///< the same, where the script's caption is "" (a label in front names it)
	EntryLabel, ///< a plain label of the script
	EntryLabelOf, ///< the label in front of a control: the catalogue label of that parameter
	EntryRowLabelOf, ///< the label heading a row: the catalogue row label of that parameter
	EntryButton,
	EntryGroup,
	EntryEnd,
	EntryVertexProgram, ///< the "Vertex Program" drop-down, which has no parameter
	EntryPlacement ///< the placement panel of a texture slot, collapsed until opened
};

struct SEntry
{
	TEntryKind Kind = EntryParam;
	QString Id;
	QString Text;
	QString Of;
	SAttrs Attrs;
	uint Slot = 0;
};

class CDescription
{
public:
	QVector<SEntry> Entries;

	CDescription &param(const QString &id, const SAttrs &a = SAttrs()) { return add(EntryParam, id, QString(), QString(), a); }
	CDescription &paramNoCaption(const QString &id, const SAttrs &a = SAttrs()) { return add(EntryParamNoCaption, id, QString(), QString(), a); }
	CDescription &label(const QString &id, const QString &text, const SAttrs &a = SAttrs()) { return add(EntryLabel, id, text, QString(), a); }
	CDescription &labelOf(const QString &id, const QString &of, const SAttrs &a = SAttrs()) { return add(EntryLabelOf, id, QString(), of, a); }
	CDescription &rowLabelOf(const QString &id, const QString &of, const SAttrs &a = SAttrs()) { return add(EntryRowLabelOf, id, QString(), of, a); }
	CDescription &button(const QString &id, const QString &text, const SAttrs &a = SAttrs()) { return add(EntryButton, id, text, QString(), a); }
	CDescription &group(const QString &title) { return add(EntryGroup, QString(), title, QString(), SAttrs()); }
	CDescription &end() { return add(EntryEnd, QString(), QString(), QString(), SAttrs()); }
	CDescription &vertexProgram(const QString &id, const QString &caption, const SAttrs &a) { return add(EntryVertexProgram, id, caption, QString(), a); }
	CDescription &placement(uint slot)
	{
		add(EntryPlacement, QString("placement_%1").arg(slot + 1), QString(), QString(), SAttrs());
		Entries.last().Slot = slot;
		return *this;
	}

private:
	CDescription &add(TEntryKind kind, const QString &id, const QString &text, const QString &of, const SAttrs &a)
	{
		SEntry entry;
		entry.Kind = kind;
		entry.Id = id;
		entry.Text = text;
		entry.Of = of;
		entry.Attrs = a;
		Entries.append(entry);
		return *this;
	}
};

/// "NeL Basic Parameters" (the script's nelBasicParameters)
CDescription basicDescription()
{
	CDescription d;
	d.label("lblNlbpA", "NeL Material", attrs().center().across(3));
	d.label("lblNlbpB", "https://wiki.ryzom.dev/", attrs().center());
	d.param("cbTwoSided", attrs().right());
	d.group("Standard Lighting");
	d.param("cpAmbient", attrs().left().across(3));
	d.param("cpDiffuse", attrs().left());
	d.param("spOpacity", attrs().left());
	d.end();
	d.group("Specular");
	d.param("cpSpecular", attrs().left().across(3));
	d.param("spSpecularLevel", attrs().left());
	d.param("spGlossiness", attrs().left());
	d.end();
	d.group("Self Illumination");
	d.param("cpSelfIllumColor", attrs().left().across(3));
	d.param("spSelfIllumAmount", attrs().left());
	d.param("cbUseSelfIllumColor", attrs().right());
	d.end();
	return d;
}

/// "NeL Material" (NelParams)
CDescription materialDescription()
{
	CDescription d;
	d.param("dlShaderType");
	d.group("Light");
	d.param("cbUnlighted");
	d.labelOf("lLightMapChannel", "ciLightMapChannel", attrs().left().across(2));
	d.paramNoCaption("ciLightMapChannel", attrs().left().width(50));
	d.param("cbStainedGlassWindow");
	d.param("cbColorVertex");
	d.end();
	d.group("Alpha");
	d.param("cbAlphaBlend");
	d.button("btSetBlend", "Setup Blend", attrs().left().across(3));
	d.button("btSetAdd", "Setup Additive", attrs().left());
	d.button("btSetAlphaAdd", "Setup Alpha Additive", attrs().left());
	d.param("dlBlendSrcFunc", attrs().across(2));
	d.param("dlBlendDestFunc");
	d.param("cbAlphaTest");
	d.param("cbAlphaVertex", attrs().across(2));
	d.param("ciAlphaVertexChannel", attrs().right());
	d.end();
	d.group("Z buffer");
	d.labelOf("cfZBiasLabel", "cfZBias", attrs().left().across(2));
	d.paramNoCaption("cfZBias", attrs().left().width(70));
	d.param("cbForceZWrite", attrs().across(2));
	d.param("cbForceNoZWrite");
	d.end();
	d.group("Water");
	d.labelOf("lbWaterPoolID", "ciWaterPoolID", attrs().left().across(2));
	d.paramNoCaption("ciWaterPoolID", attrs().left().width(70));
	d.labelOf("lbWaterHeightFactor", "cfWaterHeightFactor", attrs().left().across(2));
	d.paramNoCaption("cfWaterHeightFactor", attrs().left().width(70));
	d.param("cbWaterUseSceneEnvMapAbove", attrs().across(2));
	d.param("cbWaterUseSceneEnvMapUnder", attrs().right());
	d.rowLabelOf("cfBumpScaleLabel", "cfBumpUScale", attrs().left().across(3));
	d.param("cfBumpUScale", attrs().right().width(70));
	d.param("cfBumpVScale", attrs().right().width(70));
	d.rowLabelOf("cfBumpSpeedLabel", "cfBumpUSpeed", attrs().left().across(3));
	d.param("cfBumpUSpeed", attrs().right().width(70));
	d.param("cfBumpVSpeed", attrs().right().width(70));
	d.rowLabelOf("lbDisplaceMapScale", "cfDisplaceMapUScale", attrs().left().across(3));
	d.param("cfDisplaceMapUScale", attrs().right().width(70));
	d.param("cfDisplaceMapVScale", attrs().right().width(70));
	d.rowLabelOf("lbDisplaceMapSpeed", "cfDisplaceMapUSpeed", attrs().left().across(3));
	d.param("cfDisplaceMapUSpeed", attrs().right().width(70));
	d.param("cfDisplaceMapVSpeed", attrs().right().width(70));
	d.param("cbCalcWaterLightmap", attrs().across(2));
	d.param("cbEnableWaterSplash");
	d.param("cbWaterRealtimeReflection", attrs().across(2));
	d.param("cbWaterEnvMapCalcReflectivity");
	d.rowLabelOf("lbWaterFresnel", "cfWaterFresnelBias", attrs().left().across(4));
	d.paramNoCaption("cfWaterFresnelBias", attrs().right().width(70));
	d.paramNoCaption("cfWaterFresnelScale", attrs().right().width(70));
	d.paramNoCaption("cfWaterFresnelPower", attrs().right().width(70));
	d.end();
	d.group("Extended");
	d.vertexProgram("dlVertexProgram", "Vertex Program", attrs().across(2));
	d.param("cpUserColor", attrs().right().height(40));
	d.param("cbExportTextureMatrix");
	d.end();
	return d;
}

/// "NeL Textures" (NelTexture)
CDescription texturesDescription()
{
	CDescription d;
	d.group("Textures");
	d.label("lblNttA", "Texture format must be TGA or DDS for ingame usage.", attrs().right());
	d.label("lblNttBl", "Enabled", attrs().left().across(4));
	d.label("lblNttBcA", "", attrs().center());
	d.label("lblNttBcB", "Texture    ", attrs().center());
	d.label("lblNttBr", "EnvMap", attrs().right());
	for (uint slot = 0; slot < NLMTL::NumTextureSlots; ++slot)
	{
		const QString n = QString::number(slot + 1);
		d.param("cbEnableSlot_" + n, attrs().width(110).left().across(3));
		d.param("mbTexture_" + n, attrs().width(160).left());
		d.paramNoCaption("cbTexGen_" + n, attrs().right());
		d.placement(slot);
	}
	d.end();
	d.group("Setup Stage");
	d.rowLabelOf("lblNtssA", "dlShader", attrs().right());
	d.paramNoCaption("dlShader");
	d.button("btLoadShader", "Setup Texture Slots", attrs().left());
	d.end();
	return d;
}

/// "NeL Slot N" (NelMultitextureSlotN)
CDescription slotDescription()
{
	CDescription d;
	const char *channels[2] = { "Rgb", "Alpha" };
	const char *titles[2] = { "RGB", "Alpha" };
	for (int c = 0; c < 2; ++c)
	{
		const QString p = QString("dl") + channels[c];
		d.group(titles[c]);
		d.param(p + "Operation", attrs().across(2));
		d.param(p + "BlendSource");
		d.param(p + "Arg0", attrs().across(6));
		d.param(p + "Arg0Operand");
		d.param(p + "Arg1");
		d.param(p + "Arg1Operand");
		d.param(p + "Arg2");
		d.param(p + "Arg2Operand");
		d.end();
	}
	d.group("Extended");
	d.param("dlTextureShader", attrs().width(100).across(2));
	d.param("cpConstant", attrs().right().height(40));
	d.labelOf("ldConstantAlpha", "sdConstantAlpha", attrs().left().across(2));
	d.paramNoCaption("sdConstantAlpha", attrs().left().width(50));
	d.end();
	return d;
}

CDescription descriptionOf(NLMTL::TRollout rollout)
{
	switch (rollout)
	{
	case NLMTL::RolloutBasic:
		return basicDescription();
	case NLMTL::RolloutMaterial:
		return materialDescription();
	case NLMTL::RolloutTextures:
		return texturesDescription();
	default:
		return slotDescription();
	}
}

/// The parameter whose script control has this name in a rollout; null when none.
const NLMTL::CParamInfo *paramOfControl(NLMTL::TRollout rollout, const QString &control)
{
	const std::string name = control.toUtf8().constData();
	for (const NLMTL::CParamInfo &info : NLMTL::paramCatalogue())
	{
		if (info.Rollout == rollout && info.Control == name)
			return &info;
	}
	return nullptr;
}

/// The spinner of a parameter: the shown range of a percent is 0..100, a float on an integer
/// spinner (fWaterHeightFactor) shows whole numbers.
SSpinnerSpec spinnerSpec(const NLMTL::CParamInfo &info, double &factor, bool &integerFloat)
{
	factor = 1.0;
	integerFloat = false;
	if (info.Type == NLMTL::ParamPercent)
	{
		factor = 100.0;
		return SSpinnerSpec::integer((int)std::floor(info.RangeMin * 100.f + 0.5f), (int)std::floor(info.RangeMax * 100.f + 0.5f),
		    (int)std::floor(info.Default.asFloat() * 100.f + 0.5f), std::max(1, (int)std::floor(info.Step * 100.f + 0.5f)));
	}
	if (info.Type == NLMTL::ParamInt)
		return SSpinnerSpec::integer((int)info.RangeMin, (int)info.RangeMax, info.Default.asInt(), std::max(1, (int)info.Step));
	if ((info.Flags & NLMTL::FlagIntegerSpinner) != 0)
	{
		integerFloat = true;
		return SSpinnerSpec::integer((int)info.RangeMin, (int)info.RangeMax, (int)std::floor(info.Default.asFloat() + 0.5f),
		    std::max(1, (int)info.Step));
	}
	return SSpinnerSpec::floating(info.RangeMin, info.RangeMax, info.Default.asFloat(), info.Step);
}

QStringList itemsOf(const NLMTL::CParamInfo &info)
{
	QStringList items;
	for (const std::string &item : info.Items)
		items << fromStd(item);
	return items;
}

/// One control made from an entry of a description.
struct SBuilt
{
	const SEntry *Entry = nullptr;
	QWidget *Widget = nullptr;
	const NLMTL::CParamInfo *Param = nullptr;
	double Factor = 1.0;
	bool IntegerFloat = false;
};

/// Makes the controls of a description in a layout; the placement panels come from the callback.
QVector<SBuilt> buildDescription(const CDescription &description, NLMTL::TRollout rollout, CRolloutLayout *layout,
    const std::function<QWidget *(uint slot)> &placement)
{
	QVector<SBuilt> built;
	for (const SEntry &entry : description.Entries)
	{
		SBuilt result;
		result.Entry = &entry;
		switch (entry.Kind)
		{
		case EntryGroup:
			layout->beginGroup(entry.Text);
			break;
		case EntryEnd:
			layout->endGroup();
			break;
		case EntryLabel:
			result.Widget = layout->addLabel(entry.Id, entry.Text, entry.Attrs);
			break;
		case EntryLabelOf:
		case EntryRowLabelOf: {
			const NLMTL::CParamInfo *info = paramOfControl(rollout, entry.Of);
			nlassert(info);
			result.Widget = layout->addLabel(entry.Id, fromStd(entry.Kind == EntryLabelOf ? info->Label : info->RowLabel), entry.Attrs);
			break;
		}
		case EntryButton:
			result.Widget = layout->addButton(entry.Id, entry.Text, entry.Attrs);
			break;
		case EntryVertexProgram:
			// the vertex program is a property of the node: the list only offers Disable, as in the script
			result.Widget = layout->addDropDown(entry.Id, entry.Text, QStringList() << QStringLiteral("Disable"), entry.Attrs);
			result.Widget->setToolTip(QStringLiteral("The vertex program is a property of the node, not of the material."));
			break;
		case EntryPlacement:
			if (placement)
			{
				result.Widget = layout->addWidget(entry.Id, placement(entry.Slot), entry.Attrs);
				layout->setCollapsed(entry.Id, true);
			}
			break;
		case EntryParam:
		case EntryParamNoCaption: {
			const NLMTL::CParamInfo *info = paramOfControl(rollout, entry.Id);
			nlassert(info);
			result.Param = info;
			QString caption = entry.Kind == EntryParam ? fromStd(info->Label) : QString();
			const bool enableSlot = info->Id >= NLMTL::P_bEnableSlot_1 && info->Id < NLMTL::P_bEnableSlot_1 + (int)NLMTL::NumTextureSlots;
			if (enableSlot)
				caption = fromStd(NLMTL::slotCaption(NLMTL::ShaderNormal, (uint)info->Slot));
			switch (info->Type)
			{
			case NLMTL::ParamBool:
				result.Widget = layout->addCheckBox(entry.Id, caption, entry.Attrs);
				break;
			case NLMTL::ParamColor: {
				CColorSwatch *swatch = layout->addColorSwatch(entry.Id, caption, toQColor(info->Default.asColor()), entry.Attrs);
				swatch->setLabel(fromStd(info->Label));
				result.Widget = swatch;
				break;
			}
			case NLMTL::ParamTexMap: {
				CMapButton *button = layout->addMapButton(entry.Id, entry.Attrs);
				button->setHint(fromStd(info->Tooltip));
				result.Widget = button;
				break;
			}
			default:
				if (info->isDropDown())
					result.Widget = layout->addDropDown(entry.Id, caption, itemsOf(*info), entry.Attrs);
				else
					result.Widget = layout->addSpinner(entry.Id, caption, spinnerSpec(*info, result.Factor, result.IntegerFloat), entry.Attrs);
				break;
			}
			if (!info->Tooltip.empty() && info->Type != NLMTL::ParamTexMap)
				result.Widget->setToolTip(fromStd(info->Tooltip));
			break;
		}
		}
		built.append(result);
	}
	return built;
}

QWidget *newPanel(double scale, CRolloutLayout **layout)
{
	QWidget *panel = new QWidget();
	CRolloutLayout *l = new CRolloutLayout(panel, scale);
	l->setFillWidth(true);
	if (layout)
		*layout = l;
	return panel;
}

/// The caption and the file of one of the eight sets of a multi bitmap. A texture file dropped on it from the file
/// manager is handed to Dropped, as the map buttons take theirs.
class CMultiFileField : public QWidget
{
public:
	CMultiFileField(const QString &caption, QWidget *parent = nullptr)
	    : QWidget(parent)
	{
		QHBoxLayout *layout = new QHBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(4);
		m_Caption = new QLabel(caption, this);
		m_Edit = new QLineEdit(this);
		m_Edit->setReadOnly(true);
		m_Edit->setContextMenuPolicy(Qt::CustomContextMenu);
		// the field is read-only: a drop on it is the field's, not a text for the line edit
		m_Edit->setAcceptDrops(false);
		setAcceptDrops(true);
		layout->addWidget(m_Caption);
		layout->addWidget(m_Edit, 1);
	}

	QLineEdit *edit() const { return m_Edit; }
	QSize sizeHint() const override { return QSize(220, m_Edit->sizeHint().height()); }
	QSize minimumSizeHint() const override { return QSize(80, m_Edit->sizeHint().height()); }

	std::function<void(const QString &)> Dropped;

protected:
	void dragEnterEvent(QDragEnterEvent *event) override { CMapButton::takeDrag(event, isEnabled(), CMapButton::defaultExtensions()); }
	void dragMoveEvent(QDragMoveEvent *event) override { CMapButton::takeDrag(event, isEnabled(), CMapButton::defaultExtensions()); }
	void dropEvent(QDropEvent *event) override
	{
		const QString file = CMapButton::takeDrag(event, isEnabled(), CMapButton::defaultExtensions());
		if (Dropped && !file.isEmpty())
			Dropped(file);
	}

private:
	QLabel *m_Caption;
	QLineEdit *m_Edit;
};

} // namespace

// ---------------------------------------------------------------------------------------------

CMaterialRollouts::CMaterialRollouts(CRolloutStack *stack, double scale, QObject *parent)
    : QObject(parent)
{
	for (uint i = 0; i < NLMTL::NumTextureSlots; ++i)
	{
		m_MapButtons[i] = nullptr;
		m_Placements[i] = nullptr;
		m_PlacementOpen[i] = false;
	}
	for (uint i = 0; i < NLMTL::NumMultiBitmapFiles; ++i)
	{
		m_MultiFields[i] = nullptr;
		m_MultiGet[i] = nullptr;
		m_MultiView[i] = nullptr;
	}
	buildRollouts(stack, scale);
	setTarget(nullptr);
}

CMaterialRollouts::~CMaterialRollouts()
{
}

QWidget *CMaterialRollouts::buildPanel(NLMTL::TRollout rollout, double scale, CRolloutLayout **layout)
{
	CRolloutLayout *l = nullptr;
	QWidget *panel = newPanel(scale, &l);
	const CDescription description = descriptionOf(rollout);
	buildDescription(description, rollout, l, [](uint slot) {
		QWidget *placement = new QWidget();
		placement->setObjectName(QString("placement_%1").arg(slot + 1));
		return placement;
	});
	// at the legacy width, as the script lays it out
	panel->resize(l->sizeHint());
	l->activate();
	if (layout)
		*layout = l;
	return panel;
}

void CMaterialRollouts::buildRollouts(CRolloutStack *stack, double scale)
{
	const NLMTL::TRollout scriptRollouts[RolloutCount] = { NLMTL::RolloutBasic, NLMTL::RolloutMaterial, NLMTL::RolloutTextures, NLMTL::NumRollouts,
		NLMTL::RolloutSlot1, NLMTL::RolloutSlot2, NLMTL::RolloutSlot3, NLMTL::RolloutSlot4 };
	for (int id = 0; id < RolloutCount; ++id)
	{
		SRolloutPanel &entry = m_Rollouts[id];
		entry.Panel = newPanel(scale, &entry.Layout);
		if (id == RolloutMultiBitmap)
		{
			buildMultiBitmap(entry.Layout);
			entry.Rollout = stack->addRollout(QString::fromLatin1(MultiBitmapTitle), entry.Panel, true);
			entry.Rollout->hide();
			continue;
		}
		const NLMTL::TRollout rollout = scriptRollouts[id];
		const CDescription description = descriptionOf(rollout);
		const QVector<SBuilt> built = buildDescription(description, rollout, entry.Layout, [this, scale](uint slot) {
			// the placement of each slot: a panel of its own under the slot's row
			QFrame *frame = new QFrame();
			frame->setObjectName(QString("placement_%1").arg(slot + 1));
			frame->setFrameShape(QFrame::StyledPanel);
			frame->setFrameShadow(QFrame::Sunken);
			CRolloutLayout *inner = new CRolloutLayout(frame, scale);
			inner->setFillWidth(true);
			inner->setRolloutWidth(qRound((CRolloutLayout::LegacyWidth - 24) * inner->scale()));
			buildPlacement(slot, inner, QString::number(slot + 1));
			m_Placements[slot] = frame;
			return frame;
		});
		for (const SBuilt &item : built)
		{
			if (item.Param)
			{
				SBinding binding;
				binding.Key = NLMTL::CParamKey(item.Param->Id);
				binding.Widget = item.Widget;
				binding.Caption = entry.Layout->caption(item.Entry->Id);
				binding.Factor = item.Factor;
				binding.IntegerFloat = item.IntegerFloat;
				switch (item.Param->Type)
				{
				case NLMTL::ParamBool:
					binding.Kind = BindCheck;
					break;
				case NLMTL::ParamColor:
					binding.Kind = BindColor;
					break;
				case NLMTL::ParamTexMap:
					binding.Kind = BindMapButton;
					m_MapButtons[item.Param->Slot] = static_cast<CMapButton *>(item.Widget);
					break;
				default:
					if (item.Param->Id == NLMTL::P_iShaderType)
						binding.Kind = BindShaderType;
					else
						binding.Kind = item.Param->isDropDown() ? BindDropDown : BindSpinner;
					break;
				}
				const int index = addBinding(binding);
				if (binding.Kind == BindMapButton)
					connectMapButton((uint)item.Param->Slot, m_MapButtons[item.Param->Slot]);
				else
					connectBinding(index);
				continue;
			}
			if (!item.Entry || item.Entry->Kind != EntryButton)
			{
				if (item.Entry && item.Entry->Kind == EntryVertexProgram)
					m_VertexProgram = item.Widget;
				continue;
			}
			QPushButton *button = static_cast<QPushButton *>(item.Widget);
			const QString &buttonId = item.Entry->Id;
			if (buttonId == QLatin1String("btLoadShader"))
			{
				m_StagePreset = button;
				connect(button, &QPushButton::clicked, this, [this, button]() {
					request(button, [this]() { m_Target->requestPreset(PresetStage, m_Target->params().iShader); });
				});
				continue;
			}
			NLMTL::TAlphaPreset preset = NLMTL::AlphaPresetBlend;
			if (buttonId == QLatin1String("btSetAdd"))
				preset = NLMTL::AlphaPresetAdditive;
			else if (buttonId == QLatin1String("btSetAlphaAdd"))
				preset = NLMTL::AlphaPresetAlphaAdditive;
			m_AlphaPresets[preset] = button;
			connect(button, &QPushButton::clicked, this, [this, preset, button]() {
				request(button, [this, preset]() { m_Target->requestPreset(PresetAlpha, (sint32)preset); });
			});
		}
		// the script: the basic parameters open, the others rolled up
		entry.Rollout = stack->addRollout(QString::fromUtf8(NLMTL::rolloutTitle(rollout)), entry.Panel, rollout == NLMTL::RolloutBasic);
	}
	// (after the rollouts of the script: the first control of a key is the one of the script's rollout)
	buildStandardMaps(stack, scale);
}

void CMaterialRollouts::buildStandardMaps(CRolloutStack *stack, double scale)
{
	// The maps the export reads of a Standard material. The Diffuse map is the texture: it is edited with the controls
	// of texture slot 1 of a NeL Material, where the document holds it. Of the Opacity and the Specular map the export
	// reads only that there is one, switched on: the page has the switch, and says what the slot holds.
	m_StandardMaps.Panel = newPanel(scale, &m_StandardMaps.Layout);
	CRolloutLayout *l = m_StandardMaps.Layout;
	m_BuildingStandardMaps = true;
	auto check = [this, l](TStandardMap map, const QString &id, const QString &caption, const NLMTL::CParamKey &key, const QString &tip, const SAttrs &a) {
		SBinding binding;
		binding.Key = key;
		binding.Kind = BindCheck;
		binding.Widget = l->addCheckBox(id, caption, a);
		binding.Widget->setToolTip(tip);
		binding.OwnToolTip = true;
		m_StandardChecks[map] = static_cast<QCheckBox *>(binding.Widget);
		connectBinding(addBinding(binding));
	};
	l->addLabel("lblStdMapsFormat", "Texture format must be TGA or DDS for ingame usage.", attrs().right());
	check(StandardMapDiffuse, "cbStdDiffuseMap", "Diffuse", NLMTL::CParamKey(NLMTL::enableSlotParam(0)),
	    "The Diffuse map, switched on, is exported as the texture of the material when it is a Bitmap or a NeL Multi Bitmap.",
	    attrs().width(90).left().across(2));
	m_StandardDiffuse = l->addMapButton("mbStdDiffuseMap", attrs().width(200).left());
	{
		// (the control of the texmap of texture slot 1 on this page, as the map button of the NeL Textures is on a page
		// of a NeL Material)
		SBinding binding;
		binding.Key = NLMTL::CParamKey(NLMTL::textureParam(0));
		binding.Kind = BindMapButton;
		binding.Widget = m_StandardDiffuse;
		addBinding(binding);
	}
	connectMapButton(0, m_StandardDiffuse);
	QFrame *frame = new QFrame();
	frame->setObjectName("placement_std");
	frame->setFrameShape(QFrame::StyledPanel);
	frame->setFrameShadow(QFrame::Sunken);
	CRolloutLayout *inner = new CRolloutLayout(frame, scale);
	inner->setFillWidth(true);
	inner->setRolloutWidth(qRound((CRolloutLayout::LegacyWidth - 24) * inner->scale()));
	buildPlacement(0, inner, QStringLiteral("std"));
	m_StandardPlacement = frame;
	l->addWidget("placement_std", frame, attrs());
	l->setCollapsed("placement_std", true);
	check(StandardMapOpacity, "cbStdOpacityMap", "Opacity", NLMTL::CParamKey(NLMTL::StandardOpacityMapEnabled),
	    "An Opacity map, switched on, makes the export alpha test the material when its Diffuse map is exported as the texture: the alpha "
	    "tested is that of the diffuse texture. The Opacity map itself is not exported.",
	    attrs().width(90).left().across(2));
	m_StandardHolds[StandardMapOpacity] = l->addLabel("lblStdOpacityMap", QString(), attrs().left());
	check(StandardMapSpecular, "cbStdSpecularMap", "Specular", NLMTL::CParamKey(NLMTL::enableSlotParam(1)),
	    "A Specular map, switched on, makes the export give the material the Specular shader. The Specular map itself is not exported.",
	    attrs().width(90).left().across(2));
	m_StandardHolds[StandardMapSpecular] = l->addLabel("lblStdSpecularMap", QString(), attrs().left());
	m_BuildingStandardMaps = false;
	m_StandardMaps.Rollout = stack->addRollout(QStringLiteral("Maps"), m_StandardMaps.Panel, true);
	m_StandardMaps.Rollout->hide();
}

void CMaterialRollouts::buildPlacement(uint slot, CRolloutLayout *l, const QString &n)
{
	// the texmap's Coordinates rollout in compact form, with the crop of its Bitmap Parameters
	struct SField
	{
		NLMTL::TTexField Field;
		const char *Caption;
		double Minimum, Maximum, Step;
		bool Angle;
	};
	auto add = [this, slot, l](const QString &id, NLMTL::TTexField field, const QString &caption, double minimum, double maximum, double step,
	               bool angle, const SAttrs &a) {
		const NLMTL::CTexFieldInfo &info = NLMTL::texFieldInfo(field);
		SBinding binding;
		binding.Key = NLMTL::CParamKey(NLMTL::textureParam(slot), field);
		if (info.Type == NLMTL::CParamValue::TypeBool)
		{
			binding.Kind = BindCheck;
			binding.Widget = l->addCheckBox(id, caption, a);
		}
		else
		{
			binding.Kind = BindSpinner;
			SSpinnerSpec spec;
			if (info.Type == NLMTL::CParamValue::TypeInt)
				spec = SSpinnerSpec::integer((int)minimum, (int)maximum, info.Default.asInt(), (int)step);
			else
				spec = SSpinnerSpec::floating(minimum, maximum, info.Default.asFloat() * (angle ? s_RadiansToDegrees : 1.0), step, angle ? 1 : 3);
			binding.Factor = angle ? s_RadiansToDegrees : 1.0;
			binding.Widget = l->addSpinner(id, caption, spec, a);
			binding.Caption = l->caption(id);
		}
		binding.Widget->setToolTip(fromStd(info.Label) + (angle ? QStringLiteral(" (degrees)") : QString()));
		connectBinding(addBinding(binding));
	};
	l->addLabel("lblPlaceHead_" + n, QString(), attrs().across(4));
	l->addLabel("lblOffset_" + n, QStringLiteral("Offset"), attrs().center());
	l->addLabel("lblTiling_" + n, QStringLiteral("Tiling"), attrs().center());
	l->addLabel("lblAngle_" + n, QStringLiteral("Angle"), attrs().center());
	l->addLabel("lblU_" + n, QStringLiteral("U:"), attrs().right().across(4));
	add("spUOffset_" + n, NLMTL::TexFieldUOffset, QString(), -1000.0, 1000.0, 0.001, false, attrs());
	add("spUTiling_" + n, NLMTL::TexFieldUTiling, QString(), -1000.0, 1000.0, 0.01, false, attrs());
	add("spUAngle_" + n, NLMTL::TexFieldUAngle, QString(), -3600.0, 3600.0, 0.1, true, attrs());
	l->addLabel("lblV_" + n, QStringLiteral("V:"), attrs().right().across(4));
	add("spVOffset_" + n, NLMTL::TexFieldVOffset, QString(), -1000.0, 1000.0, 0.001, false, attrs());
	add("spVTiling_" + n, NLMTL::TexFieldVTiling, QString(), -1000.0, 1000.0, 0.01, false, attrs());
	add("spVAngle_" + n, NLMTL::TexFieldVAngle, QString(), -3600.0, 3600.0, 0.1, true, attrs());
	l->addLabel("lblW_" + n, QStringLiteral("W:"), attrs().right().across(4));
	l->addLabel("lblWOffset_" + n, QString(), attrs());
	l->addLabel("lblWTiling_" + n, QString(), attrs());
	add("spWAngle_" + n, NLMTL::TexFieldWAngle, QString(), -3600.0, 3600.0, 0.1, true, attrs());
	add("cbWrapU_" + n, NLMTL::TexFieldWrapU, QStringLiteral("U Tile"), 0, 0, 0, false, attrs().across(3));
	add("cbWrapV_" + n, NLMTL::TexFieldWrapV, QStringLiteral("V Tile"), 0, 0, 0, false, attrs());
	add("spMapChannel_" + n, NLMTL::TexFieldMapChannel, QStringLiteral("Map Channel"), 1, 99, 1, false, attrs().right().width(36));
	add("cbCropApply_" + n, NLMTL::TexFieldCropApply, QStringLiteral("Crop"), 0, 0, 0, false, attrs().across(5));
	add("spCropU_" + n, NLMTL::TexFieldCropU, QStringLiteral("U"), 0.0, 1.0, 0.001, false, attrs());
	add("spCropV_" + n, NLMTL::TexFieldCropV, QStringLiteral("V"), 0.0, 1.0, 0.001, false, attrs());
	add("spCropW_" + n, NLMTL::TexFieldCropW, QStringLiteral("W"), 0.0, 1.0, 0.001, false, attrs());
	add("spCropH_" + n, NLMTL::TexFieldCropH, QStringLiteral("H"), 0.0, 1.0, 0.001, false, attrs());
}

void CMaterialRollouts::buildMultiBitmap(CRolloutLayout *l)
{
	m_MultiCaption = l->addLabel(QStringLiteral("lblMultiSlot"), QString(), attrs().left());
	for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
	{
		const QString n = QString::number(k + 1);
		CMultiFileField *field = new CMultiFileField(QString("ID %1:").arg(k + 1));
		l->addWidget("cBitmap" + n + "_FileName", field, attrs().width(220).left().across(3));
		m_MultiFields[k] = field->edit();
		m_MultiFields[k]->setObjectName("multiFile_" + n);
		field->setObjectName("multiFileField_" + n);
		// a file dropped on the field is that ID's, with the checks of Get
		field->Dropped = [this, k](const QString &path) { changeMultiFile((int)k, STextureChange::SetMultiFile, path); };
		m_MultiGet[k] = l->addButton("browse" + n, QStringLiteral("Get"), attrs().left().width(34));
		m_MultiView[k] = l->addButton("view" + n, QStringLiteral("View"), attrs().width(40));
		m_MultiView[k]->setToolTip(QStringLiteral("Show the file in the file manager of the system"));
		const int index = (int)k;
		connect(m_MultiGet[k], &QPushButton::clicked, this, [this, index]() {
			if (m_MultiSlot >= 0)
				selectTexture((uint)m_MultiSlot, index);
		});
		connect(m_MultiView[k], &QPushButton::clicked, this, [this, index]() {
			const QString file = m_MultiFields[index]->property("resolvedPath").toString();
			if (m_Chooser && !file.isEmpty())
				m_Chooser->showInFolder(file);
		});
		connect(m_MultiFields[k], &QWidget::customContextMenuRequested, this, [this, index](const QPoint &pos) {
			const std::unique_ptr<QMenu> menu(createMultiFileMenu(index));
			if (menu)
				menu->exec(m_MultiFields[index]->mapToGlobal(pos));
		});
	}
}

void CMaterialRollouts::changeMultiFile(int index, STextureChange::TKind kind, const QString &file)
{
	if (m_MultiSlot < 0 || !m_Target)
		return;
	STextureChange change;
	change.Kind = kind;
	change.Slot = (uint)m_MultiSlot;
	change.MultiIndex = index;
	change.AbsolutePath = file;
	changeTexture(change);
}

QMenu *CMaterialRollouts::createMultiFileMenu(int index)
{
	if (m_MultiSlot < 0 || !m_Target)
		return nullptr;
	QString clearReason, setReason;
	const bool clearable = m_Target->canChangeTexture((uint)m_MultiSlot, STextureChange::ClearMultiFile, clearReason);
	const bool settable = m_Target->canChangeTexture((uint)m_MultiSlot, STextureChange::SetMultiFile, setReason);
	const QString file = m_MultiFields[index]->property("resolvedPath").toString();
	QMenu *menu = new QMenu(m_MultiFields[index]);
	const CMapButton::SFileActions actions = CMapButton::addFileActions(menu, !m_MultiFields[index]->text().isEmpty(), clearable, clearReason,
	    file.isEmpty() ? QString() : NLMTLDOC::pathInText(file), CMapButton::defaultExtensions());
	if (!settable)
	{
		actions.Paste->setEnabled(false);
		actions.Paste->setToolTip(setReason);
		menu->setToolTipsVisible(true);
	}
	connect(actions.Clear, &QAction::triggered, this, [this, index]() { changeMultiFile(index, STextureChange::ClearMultiFile); });
	connect(actions.Paste, &QAction::triggered, this, [this, index]() {
		const QString pasted = CMapButton::clipboardFile(CMapButton::defaultExtensions());
		if (!pasted.isEmpty())
			changeMultiFile(index, STextureChange::SetMultiFile, pasted);
	});
	return menu;
}

int CMaterialRollouts::addBinding(const SBinding &binding)
{
	const int index = m_Bindings.size();
	m_Bindings.append(binding);
	if (binding.Widget)
		m_Bindings.last().ToolTip = binding.Widget->toolTip();
	m_Bindings.last().StandardMaps = m_BuildingStandardMaps;
	QHash<NLMTL::CParamKey, int> &byKey = m_BuildingStandardMaps ? m_StandardByKey : m_ByKey;
	if (!byKey.contains(binding.Key))
		byKey.insert(binding.Key, index);
	return index;
}

void CMaterialRollouts::sendEdit(int index, const NLMTL::CParamValue &value, const SInteraction &interaction)
{
	if (!m_Target)
		return;
	const NLMTL::CParamKey key = m_Bindings[index].Key;
	request(m_Bindings[index].Widget, [this, key, value, interaction]() { m_Target->requestEdit(key, value, interaction); });
}

void CMaterialRollouts::request(QWidget *control, const std::function<void()> &send)
{
	if (!m_Target)
		return;
	// another control is used: a burst of wheel notches or keys of a spinner ends as one step first
	endBursts(control);
	const QPointer<QWidget> previous = m_Requesting;
	m_Requesting = control;
	send();
	m_Requesting = previous;
}

void CMaterialRollouts::endBursts(QWidget *except)
{
	// the ends send their edits through request(), which must not end bursts again
	if (m_EndingBursts)
		return;
	m_EndingBursts = true;
	for (const SBinding &binding : m_Bindings)
	{
		if (binding.Kind == BindSpinner && binding.Widget != except)
			static_cast<CSpinner *>(binding.Widget)->finishBurst();
	}
	m_EndingBursts = false;
}

void CMaterialRollouts::onEditRefused(const QString &error)
{
	emit hint(error);
	// the controls show what the document kept (a refused value is not left on its control), and
	// the control that asked says why
	const QPointer<QWidget> control = m_Requesting;
	refresh();
	if (control && control->isVisible() && !error.isEmpty())
		QToolTip::showText(control->mapToGlobal(control->rect().center()), error, control);
}

void CMaterialRollouts::finishColourSession()
{
	NLMTLUI::CColorSelectorDialog *dialog = NLMTLUI::CColorSelectorDialog::current();
	if (!dialog || !dialog->target())
		return;
	for (const SBinding &binding : m_Bindings)
	{
		if (binding.Kind == BindColor && binding.Widget == dialog->target())
		{
			// as Close: what the session changed stays, as one step of the material it was opened for
			dialog->accept();
			return;
		}
	}
}

NLMTL::CParamValue CMaterialRollouts::gestureValueOfSpinner(const SBinding &binding, double shown) const
{
	if (binding.Gesture != 0 && binding.GestureStart.type() != NLMTL::CParamValue::TypeNone && shown == binding.GestureShown)
		return binding.GestureStart;
	return valueOfSpinner(binding, shown);
}

NLMTL::CParamValue CMaterialRollouts::gestureValueOfColour(const SBinding &binding, const QColor &colour) const
{
	if (binding.Gesture != 0 && binding.GestureStart.type() == NLMTL::CParamValue::TypeColor && colour == binding.GestureColour)
		return binding.GestureStart;
	return NLMTL::CParamValue::fromColor(toColorF(colour));
}

NLMTL::CParamValue CMaterialRollouts::valueOfSpinner(const SBinding &binding, double shown) const
{
	const NLMTL::CParamValue::TType type = NLMTL::paramKeyValueType(binding.Key);
	if (type == NLMTL::CParamValue::TypeInt)
		return NLMTL::CParamValue::fromInt((sint32)std::floor(shown + 0.5));
	if (binding.IntegerFloat)
		return NLMTL::CParamValue::fromFloat((float)std::floor(shown + 0.5));
	return NLMTL::CParamValue::fromFloat((float)(shown / binding.Factor));
}

void CMaterialRollouts::connectBinding(int index)
{
	SBinding &binding = m_Bindings[index];
	switch (binding.Kind)
	{
	case BindCheck:
		connect(static_cast<QCheckBox *>(binding.Widget), &QCheckBox::clicked, this,
		    [this, index](bool checked) { sendEdit(index, NLMTL::CParamValue::fromBool(checked), SInteraction::single()); });
		break;
	case BindDropDown:
		connect(static_cast<QComboBox *>(binding.Widget), QOverload<int>::of(&QComboBox::activated), this,
		    [this, index](int item) { sendEdit(index, NLMTL::CParamValue::fromInt(item + 1), SInteraction::single()); });
		break;
	case BindShaderType: {
		QComboBox *combo = static_cast<QComboBox *>(binding.Widget);
		connect(combo, QOverload<int>::of(&QComboBox::activated), this, [this, combo](int item) {
			request(combo, [this, item]() { m_Target->requestPreset(PresetShaderType, item + 1); });
		});
		break;
	}
	case BindSpinner: {
		CSpinner *spinner = static_cast<CSpinner *>(binding.Widget);
		connect(spinner, &CSpinner::interactionStarted, this, [this, index, spinner]() {
			SBinding &b = m_Bindings[index];
			b.Gesture = SInteraction::newId();
			b.GestureStart = m_Target ? NLMTL::getValue(m_Target->params(), b.Key) : NLMTL::CParamValue();
			b.GestureShown = spinner->value();
			if (m_Target)
				sendEdit(index, b.GestureStart, SInteraction::make(SInteraction::Begin, b.Gesture));
		});
		connect(spinner, &CSpinner::valueChanging, this, [this, index](double value) {
			sendEdit(index, gestureValueOfSpinner(m_Bindings[index], value), SInteraction::make(SInteraction::Update, m_Bindings[index].Gesture));
		});
		connect(spinner, &CSpinner::interactionFinished, this, [this, index, spinner](bool committed) {
			sendEdit(index, gestureValueOfSpinner(m_Bindings[index], spinner->value()),
			    SInteraction::make(committed ? SInteraction::End : SInteraction::Cancel, m_Bindings[index].Gesture));
			m_Bindings[index].Gesture = 0;
			m_Bindings[index].GestureStart = NLMTL::CParamValue();
		});
		connect(spinner, &CSpinner::valueEdited, this,
		    [this, index](double value) { sendEdit(index, valueOfSpinner(m_Bindings[index], value), SInteraction::single()); });
		break;
	}
	case BindColor: {
		CColorSwatch *swatch = static_cast<CColorSwatch *>(binding.Widget);
		connect(swatch, &CColorSwatch::interactionStarted, this, [this, index, swatch]() {
			SBinding &b = m_Bindings[index];
			b.Gesture = SInteraction::newId();
			b.GestureStart = m_Target ? NLMTL::getValue(m_Target->params(), b.Key) : NLMTL::CParamValue();
			b.GestureColour = swatch->color();
			if (m_Target)
				sendEdit(index, b.GestureStart, SInteraction::make(SInteraction::Begin, b.Gesture));
		});
		connect(swatch, &CColorSwatch::valueChanging, this, [this, index](const QColor &colour) {
			sendEdit(index, gestureValueOfColour(m_Bindings[index], colour), SInteraction::make(SInteraction::Update, m_Bindings[index].Gesture));
		});
		connect(swatch, &CColorSwatch::interactionFinished, this, [this, index, swatch](bool committed) {
			sendEdit(index, gestureValueOfColour(m_Bindings[index], swatch->color()),
			    SInteraction::make(committed ? SInteraction::End : SInteraction::Cancel, m_Bindings[index].Gesture));
			m_Bindings[index].Gesture = 0;
			m_Bindings[index].GestureStart = NLMTL::CParamValue();
		});
		// a drop (and a swap of two swatches) is one step
		connect(swatch, &CColorSwatch::dropStarted, this, [this, index]() {
			m_DropGesture = SInteraction::newId();
			if (m_Target)
				sendEdit(index, NLMTL::getValue(m_Target->params(), m_Bindings[index].Key), SInteraction::make(SInteraction::Begin, m_DropGesture));
		});
		connect(swatch, &CColorSwatch::valueEdited, this, [this, index](const QColor &colour) {
			if (m_DropGesture != 0)
				sendEdit(index, NLMTL::CParamValue::fromColor(toColorF(colour)), SInteraction::make(SInteraction::Update, m_DropGesture));
			else
				sendEdit(index, NLMTL::CParamValue::fromColor(toColorF(colour)), SInteraction::single());
		});
		connect(swatch, &CColorSwatch::dropFinished, this, [this, index, swatch]() {
			if (m_DropGesture == 0)
				return;
			sendEdit(index, NLMTL::CParamValue::fromColor(toColorF(swatch->color())), SInteraction::make(SInteraction::End, m_DropGesture));
			m_DropGesture = 0;
		});
		break;
	}
	default:
		break;
	}
}

void CMaterialRollouts::connectMapButton(uint slot, CMapButton *button)
{
	connect(button, &CMapButton::selectRequested, this, [this, slot]() {
		if (!m_Target)
			return;
		if (m_Target->params().Slots[slot].Kind == NLMTL::TexMapMultiBitmap)
		{
			// a multi bitmap is edited in its own rollout, as the texmap's rollout opened in the old tooling
			setMultiBitmapSlot((int)slot);
			CRollout *rollout = m_Rollouts[RolloutMultiBitmap].Rollout;
			rollout->setOpen(true);
			emit hint(QString("%1 is a Multi Bitmap: its files are in the %2 rollout.").arg(slotWords(slot), QString::fromLatin1(MultiBitmapTitle)));
			return;
		}
		selectTexture(slot, -1);
	});
	connect(button, &CMapButton::clearRequested, this, [this, slot]() {
		STextureChange change;
		change.Kind = STextureChange::Clear;
		change.Slot = slot;
		changeTexture(change);
	});
	connect(button, &CMapButton::fileDropped, this, [this, slot](const QString &path) {
		if (!m_Target)
			return;
		if (m_Target->params().Slots[slot].Kind == NLMTL::TexMapMultiBitmap)
		{
			emit hint(QString("%1 is a Multi Bitmap: drop the file on the field of one of its IDs in the %2 rollout, or use its Get.")
			        .arg(slotWords(slot), QString::fromLatin1(MultiBitmapTitle)));
			return;
		}
		STextureChange change;
		change.Kind = STextureChange::SetFile;
		change.Slot = slot;
		change.AbsolutePath = path;
		changeTexture(change);
	});
	connect(button, &CMapButton::kindRequested, this, [this, slot](bool multi) {
		STextureChange change;
		change.Kind = STextureChange::SetKind;
		change.Slot = slot;
		change.NewKind = multi ? NLMTL::TexMapMultiBitmap : NLMTL::TexMapBitmap;
		changeTexture(change);
		if (multi)
			setMultiBitmapSlot((int)slot);
	});
	connect(button, &CMapButton::expandedChanged, this, [this, slot](bool open) { setPlacementOpen(slot, open); });
	connect(button, &CMapButton::showInFolderRequested, this, [this](const QString &file) {
		if (m_Chooser)
			m_Chooser->showInFolder(file);
	});
}

void CMaterialRollouts::changeTexture(const STextureChange &change)
{
	if (!m_Target)
		return;
	QString reason;
	if (!m_Target->canChangeTexture(change.Slot, change.Kind, reason))
	{
		emit hint(reason);
		return;
	}
	request(shownMapButton(change.Slot), [this, change]() { m_Target->requestTextureChange(change); });
}

CMapButton *CMaterialRollouts::shownMapButton(uint slot) const
{
	return m_StandardOnly && slot == 0 && m_StandardDiffuse ? m_StandardDiffuse : m_MapButtons[slot];
}

QString CMaterialRollouts::slotWords(uint slot) const
{
	return m_StandardOnly && slot == 0 ? QString("The Diffuse map") : QString("Texture %1").arg(slot + 1);
}

QString CMaterialRollouts::resolvedFile(const std::string &authored, QString *error) const
{
	if (!m_Target || authored.empty())
		return QString();
	const STextureResolution resolution = m_Target->resolveTexture(authored);
	if (error)
		*error = resolution.ok() ? QString() : resolution.Message;
	return resolution.Path;
}

void CMaterialRollouts::selectTexture(uint slot, int multiIndex)
{
	if (!m_Target)
		return;
	const NLMTL::CTextureSlot &texture = m_Target->params().Slots[slot];
	const STextureChange::TKind kind = multiIndex >= 0 ? STextureChange::SetMultiFile : STextureChange::SetFile;
	QString reason;
	if (!m_Target->canChangeTexture(slot, kind, reason))
	{
		emit hint(reason);
		return;
	}
	if (!m_Chooser)
	{
		emit hint(QStringLiteral("No texture dialog is connected."));
		return;
	}
	const std::string &authored = multiIndex >= 0 ? texture.MultiFiles[multiIndex] : texture.File;
	const QString current = resolvedFile(authored, nullptr);
	const QString what = m_StandardOnly && slot == 0 ? QString("Diffuse map") : QString("Texture %1").arg(slot + 1);
	const QString title = multiIndex >= 0 ? QString("Select Texture: %1, ID %2").arg(what).arg(multiIndex + 1) : QString("Select Texture: %1").arg(what);
	QString chosen;
	QWidget *parent = m_MapButtons[slot] ? m_MapButtons[slot]->window() : nullptr;
	if (!m_Chooser->chooseTexture(parent, title, current, chosen) || chosen.isEmpty())
		return;
	// the target may have changed while the dialog was open
	if (!m_Target)
		return;
	STextureChange change;
	change.Kind = kind;
	change.Slot = slot;
	change.MultiIndex = multiIndex;
	change.AbsolutePath = chosen;
	changeTexture(change);
}

void CMaterialRollouts::setTarget(IMaterialEditTarget *target)
{
	// The Colour Selector edits a swatch of the material it was opened for: when the panel moves on
	// to another material (or to none), the session ends first, as Close ends it, so that it never
	// edits the next material and stays one step of its own
	if (target != m_Target || !target)
	{
		finishColourSession();
		// a burst of a spinner is a step of the material it began on
		endBursts(nullptr);
	}
	if (m_Target)
		disconnect(m_Target, nullptr, this, nullptr);
	m_Target = target;
	if (target)
	{
		connect(target, &IMaterialEditTarget::paramsChanged, this, &CMaterialRollouts::onParamsChanged);
		connect(target, &IMaterialEditTarget::stateChanged, this, &CMaterialRollouts::onStateChanged);
		connect(target, &IMaterialEditTarget::editRefused, this, &CMaterialRollouts::onEditRefused);
		connect(target, &QObject::destroyed, this, [this]() { setTarget(nullptr); });
	}
	// a slot that holds a multi bitmap: the first one, unless the one shown before still does
	int multi = -1;
	if (target)
	{
		if (m_MultiSlot >= 0 && target->params().Slots[m_MultiSlot].Kind == NLMTL::TexMapMultiBitmap)
			multi = m_MultiSlot;
		for (uint i = 0; i < NLMTL::NumTextureSlots && multi < 0; ++i)
		{
			if (target->params().Slots[i].Kind == NLMTL::TexMapMultiBitmap)
				multi = (int)i;
		}
	}
	m_MultiSlot = multi;
	refresh();
}

void CMaterialRollouts::setRolloutsVisible(bool visible)
{
	m_RolloutsVisible = visible;
	for (int id = 0; id < RolloutCount; ++id)
	{
		if (m_StandardOnly)
			m_Rollouts[id].Rollout->setVisible(visible && id == RolloutBasic);
		else if (id == RolloutMultiBitmap)
			m_Rollouts[id].Rollout->setVisible(visible && m_MultiSlot >= 0);
		else
			m_Rollouts[id].Rollout->setVisible(visible);
	}
	m_StandardMaps.Rollout->setVisible(visible && m_StandardOnly);
	// (the files of a Diffuse map that is a NeL Multi Bitmap, on the page of a Standard material too)
	refreshMultiBitmap();
}

void CMaterialRollouts::setStandardOnly(bool standardOnly)
{
	if (m_BasicTitle.isEmpty())
		m_BasicTitle = m_Rollouts[RolloutBasic].Rollout->title();
	m_StandardOnly = standardOnly;
	m_Rollouts[RolloutBasic].Rollout->setTitle(standardOnly ? QString("Standard Material") : m_BasicTitle);
	// the first line of the rollout names the NeL Material and its documentation: not on the page of a Standard material
	for (const char *name : { "lblNlbpA", "lblNlbpB" })
		if (QWidget *label = layout(RolloutBasic)->widget(QString::fromLatin1(name)))
			label->setVisible(!standardOnly);
	// the percent spinners of the rollout take the ranges of the material shown: a Standard material has those of
	// the modelling program (a Specular Level up to 999), a NeL Material those of its script
	for (NLMTL::TParamId id : { NLMTL::P_pOpacity, NLMTL::P_pSpecularLevel, NLMTL::P_pGlossiness, NLMTL::P_pSelfIllumAmount })
	{
		const NLMTL::CParamInfo &info = NLMTL::paramInfo(id);
		float lowest = info.RangeMin, highest = info.RangeMax;
		if (standardOnly && m_Target)
			m_Target->paramRange(NLMTL::CParamKey(id), lowest, highest);
		if (NLMTLUI::CSpinner *spinner = qobject_cast<NLMTLUI::CSpinner *>(layout(RolloutBasic)->widget(fromStd(info.Control))))
			spinner->setRange(std::floor(lowest * 100.f + 0.5f), std::floor(highest * 100.f + 0.5f));
	}
	// (the values were put into the controls with the ranges of the material shown before)
	if (m_Target)
		refresh();
	setRolloutsVisible(m_RolloutsVisible);
}

void CMaterialRollouts::refresh()
{
	for (const SBinding &binding : m_Bindings)
		refreshBinding(binding);
	refreshMultiBitmap();
	refreshStandardMaps();
	updateEnabled();
}

void CMaterialRollouts::onParamsChanged(const QVector<NLMTL::CParamKey> &keys)
{
	// a change that no control of the panel asked for (undo, redo, the endpoint, a revert) ends a burst of a spinner
	// first: its Escape could otherwise take the value back over that change
	if (!m_Requesting)
		endBursts(nullptr);
	if (keys.isEmpty())
	{
		refresh();
		return;
	}
	bool slotFields = false;
	for (const SBinding &binding : m_Bindings)
	{
		for (const NLMTL::CParamKey &key : keys)
		{
			if (binding.Key == key || (binding.Kind == BindMapButton && key.Param == binding.Key.Param))
			{
				refreshBinding(binding);
				break;
			}
		}
	}
	bool shader = false;
	for (const NLMTL::CParamKey &key : keys)
	{
		slotFields = slotFields || key.isTexField();
		shader = shader || key.Param == NLMTL::P_iShaderType;
	}
	if (shader)
	{
		// the caption of slot 2 under the user colour shader follows slot 1
		for (uint slot = 0; slot < NLMTL::NumTextureSlots; ++slot)
			refreshMapButton(slot);
	}
	if (slotFields)
	{
		// a slot that became a multi bitmap is shown in its rollout
		if (m_Target && (m_MultiSlot < 0 || m_Target->params().Slots[m_MultiSlot].Kind != NLMTL::TexMapMultiBitmap))
		{
			int multi = -1;
			for (const NLMTL::CParamKey &key : keys)
			{
				if (!key.isTexField())
					continue;
				const NLMTL::CParamInfo &info = NLMTL::paramInfo(key.Param);
				if (info.Slot >= 0 && m_Target->params().Slots[info.Slot].Kind == NLMTL::TexMapMultiBitmap)
					multi = info.Slot;
			}
			for (uint i = 0; i < NLMTL::NumTextureSlots && multi < 0; ++i)
			{
				if (m_Target->params().Slots[i].Kind == NLMTL::TexMapMultiBitmap)
					multi = (int)i;
			}
			m_MultiSlot = multi;
		}
		refreshMultiBitmap();
	}
	refreshStandardMaps();
	updateEnabled();
}

void CMaterialRollouts::onStateChanged()
{
	for (uint slot = 0; slot < NLMTL::NumTextureSlots; ++slot)
		refreshMapButton(slot);
	refreshMultiBitmap();
	refreshStandardMaps();
	updateEnabled();
}

QCheckBox *CMaterialRollouts::standardMapCheck(TStandardMap map) const
{
	return map >= 0 && map < StandardMapCount ? m_StandardChecks[map] : nullptr;
}

QString CMaterialRollouts::standardMapHolds(TStandardMap map) const
{
	return map >= 0 && map < StandardMapCount && m_StandardHolds[map] ? m_StandardHolds[map]->text() : QString();
}

void CMaterialRollouts::refreshStandardMaps()
{
	if (!m_StandardHolds[StandardMapOpacity])
		return;
	// what the Opacity and the Specular slot hold: the export reads only that there is a map
	QString opacity, specular;
	if (m_Target && m_StandardOnly)
	{
		const NLMTL::CMaterialParams &params = m_Target->params();
		auto holds = [](bool present, const QString &kind, const std::string &name) {
			if (!present)
				return QString("No map");
			return name.empty() ? kind : QString("%1 (%2)").arg(fromStd(name), kind);
		};
		opacity = holds(params.OpacityMap.Present, fromStd(params.OpacityMap.ClassName), params.OpacityMap.Name);
		const NLMTL::CTextureSlot &slot = params.Slots[1];
		const QString kind = slot.Kind == NLMTL::TexMapBitmap ? QString("Bitmap")
		                                                      : (slot.Kind == NLMTL::TexMapMultiBitmap ? QString("NeL Multi Bitmap") : fromStd(slot.ClassName));
		specular = holds(slot.Kind != NLMTL::TexMapNone, kind, slot.Name);
	}
	m_StandardHolds[StandardMapOpacity]->setText(opacity);
	m_StandardHolds[StandardMapSpecular]->setText(specular);
}

void CMaterialRollouts::refreshBinding(const SBinding &binding)
{
	if (binding.Kind == BindMapButton)
	{
		refreshMapButton((uint)NLMTL::paramInfo(binding.Key.Param).Slot);
		return;
	}
	const NLMTL::CMaterialParams &params = m_Target ? m_Target->params() : emptyParams();
	const NLMTL::CParamValue value = NLMTL::getValue(params, binding.Key);
	switch (binding.Kind)
	{
	case BindCheck:
		static_cast<QCheckBox *>(binding.Widget)->setChecked(value.asBool());
		break;
	case BindDropDown:
	case BindShaderType: {
		QComboBox *combo = static_cast<QComboBox *>(binding.Widget);
		const int item = value.asInt() - 1;
		combo->setCurrentIndex(item >= 0 && item < combo->count() ? item : -1);
		break;
	}
	case BindSpinner: {
		CSpinner *spinner = static_cast<CSpinner *>(binding.Widget);
		if (value.type() == NLMTL::CParamValue::TypeInt)
			spinner->setValue(value.asInt());
		else
			spinner->setValue(value.asFloat() * binding.Factor);
		break;
	}
	case BindColor:
		static_cast<CColorSwatch *>(binding.Widget)->setColor(toQColor(value.asColor()));
		break;
	default:
		break;
	}
	// a parameter that is not a stored constant says why it cannot be edited
	if (binding.Key.isParam() && !binding.OwnToolTip)
	{
		QString tooltip = fromStd(NLMTL::paramInfo(binding.Key.Param).Tooltip);
		for (const NLMTL::CParamNote &note : params.Notes)
		{
			if (note.Param == binding.Key.Param)
				tooltip = fromStd(note.Text);
		}
		binding.Widget->setToolTip(tooltip);
	}
}

void CMaterialRollouts::refreshMapButton(uint slot)
{
	refreshMapButtonWidget(m_MapButtons[slot], slot);
	if (slot == 0)
		refreshMapButtonWidget(m_StandardDiffuse, slot);
}

void CMaterialRollouts::refreshMapButtonWidget(CMapButton *button, uint slot)
{
	if (!button)
		return;
	if (!m_Target)
	{
		button->setNone();
		button->setError(QString());
		button->setNote(QString());
		button->setKind(CMapButton::KindOther, false);
		button->setExpandable(false);
		return;
	}
	const NLMTL::CMaterialParams &params = m_Target->params();
	const NLMTL::CTextureSlot &texture = params.Slots[slot];
	// (what the texts of the button call the slot: the button of the Maps of a Standard material shows its Diffuse map)
	const QString slotWords = button == m_StandardDiffuse ? QString("The Diffuse map") : QString("Texture %1").arg(slot + 1);
	QString note;
	QString error;
	QString kindReason;
	const bool kindChangeable = m_Target->canChangeTexture(slot, STextureChange::SetKind, kindReason);
	QString clearReason;
	const bool clearable = m_Target->canChangeTexture(slot, STextureChange::Clear, clearReason);
	button->setClearable(clearable, clearReason);
	switch (texture.Kind)
	{
	case NLMTL::TexMapBitmap: {
		const QString path = resolvedFile(texture.File, &error);
		const QString authored = fromStd(texture.File);
		const QString fileName = QFileInfo(QString(authored).replace('\\', '/')).fileName();
		button->setMap(fromStd(texture.Name), fileName, path.isEmpty() ? QString() : NLMTLDOC::pathInText(path));
		button->setError(texture.File.empty() ? QString("%1 has a bitmap without a file.").arg(slotWords) : error);
		button->setKind(CMapButton::KindBitmap, kindChangeable, kindReason);
		if (m_TextureNote && !path.isEmpty())
			note = m_TextureNote(path);
		break;
	}
	case NLMTL::TexMapMultiBitmap: {
		QString first;
		QStringList errors;
		bool firstFound = false;
		for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
		{
			if (texture.MultiFiles[k].empty())
				continue;
			QString fileError;
			const QString path = resolvedFile(texture.MultiFiles[k], &fileError);
			if (first.isEmpty())
				first = path;
			if (k == 0)
				firstFound = fileError.isEmpty();
			if (m_TextureNote && !path.isEmpty())
			{
				const QString line = m_TextureNote(path);
				if (!line.isEmpty())
					note += (note.isEmpty() ? QString() : QString("\n")) + QString("ID %1: %2").arg(k + 1).arg(line);
			}
			if (fileError.isEmpty())
				continue;
			// what the view draws for that texture set instead: as the game, the file of ID 1 (and
			// NeL's dummy texture when that one is missing too)
			const QString instead = k == 0 || !firstFound ? QString("The view shows NeL's dummy texture for this set.")
			                                              : QString("The view shows ID 1 for this set, as the game does.");
			errors << QString("ID %1: %2 %3").arg(k + 1).arg(fileError, instead);
		}
		button->setMap(fromStd(texture.Name), QStringLiteral("NeL Multi Bitmap"), first.isEmpty() ? QString() : NLMTLDOC::pathInText(first));
		button->setError(errors.join("\n"));
		button->setKind(CMapButton::KindMultiBitmap, kindChangeable, kindReason);
		break;
	}
	case NLMTL::TexMapCube: {
		// the bitmaps of the faces, named as the Reflect/Refract texmap names them (up, down, left, right, front, back: the
		// faces +Z, -Z, -X, +X, -Y, +Y of NL3D::CTextureCube)
		static const struct
		{
			uint Face;
			const char *Name;
		} faces[] = { { 4, "Up" }, { 5, "Down" }, { 1, "Left" }, { 0, "Right" }, { 3, "Front" }, { 2, "Back" } };
		QStringList lines;
		for (const auto &f : faces)
		{
			const QString authored = fromStd(texture.CubeFiles[f.Face]);
			const QString fileName = QFileInfo(QString(authored).replace('\\', '/')).fileName();
			lines << QString("%1: %2").arg(QString::fromLatin1(f.Name), fileName.isEmpty() ? QString("no bitmap") : fileName);
		}
		lines << QString("The panel shows the bitmaps of a cube map; it has no field to change them.");
		note = lines.join("\n");
		button->setMap(fromStd(texture.Name), QStringLiteral("Cube Map"));
		button->setError(QString());
		button->setKind(CMapButton::KindOther, false);
		break;
	}
	case NLMTL::TexMapUnsupported: {
		// (a .max file gives the id of the class, "(0x230, 0x0)": the messages of the material have its name)
		const QString className = fromStd(texture.ClassName);
		const bool named = !className.isEmpty() && !className.startsWith('(');
		button->setMap(fromStd(texture.Name), named ? className : QString("not supported"));
		button->setError(QString("%1 is %2, which the export does not support: the slot draws nothing in the game.")
		        .arg(slotWords, named ? "a " + className : QString("a texmap of another kind")));
		button->setKind(CMapButton::KindOther, false);
		break;
	}
	default:
		// the user colour mask of slot 2 is not a texmap: NeL takes it from beside the texture of slot 1
		if (slot == 1 && params.iShaderType == NLMTL::ShaderUserColor && params.Slots[0].Kind == NLMTL::TexMapBitmap && !params.Slots[0].File.empty())
		{
			const QString file = QFileInfo(fromStd(params.Slots[0].File).replace('\\', '/')).fileName();
			const QString suffix = QFileInfo(file).suffix();
			const QString mask = QFileInfo(file).completeBaseName() + "_usercolor" + (suffix.isEmpty() ? QString() : "." + suffix);
			button->setMap(QString(), mask);
		}
		else
		{
			button->setNone();
		}
		button->setError(QString());
		button->setKind(CMapButton::KindOther, false);
		break;
	}
	// an empty slot that takes no file (one of a .max file) says why on its button, the others the hint of the script
	QString why;
	const bool explain = texture.Kind == NLMTL::TexMapNone && m_Target->readOnlyReason().isEmpty() && !m_Target->canChangeTexture(slot, STextureChange::SetFile, why);
	button->setHint(explain ? why : fromStd(NLMTL::paramInfo(NLMTL::textureParam(slot)).Tooltip));
	button->setNote(note);
	const bool placeable = texture.Kind == NLMTL::TexMapBitmap || texture.Kind == NLMTL::TexMapMultiBitmap;
	button->setExpandable(placeable);
	button->setExpanded(placeable && m_PlacementOpen[slot]);
	updatePlacementRows();
}

void CMaterialRollouts::refreshTextureNotes()
{
	for (uint slot = 0; slot < NLMTL::NumTextureSlots; ++slot)
		refreshMapButton(slot);
	refreshMultiBitmap();
}

void CMaterialRollouts::refreshMultiBitmap()
{
	CRollout *rollout = m_Rollouts[RolloutMultiBitmap].Rollout;
	if (!rollout)
		return;
	const bool shown = m_Target && m_MultiSlot >= 0 && m_Target->params().Slots[m_MultiSlot].Kind == NLMTL::TexMapMultiBitmap;
	// (of a Standard material the Diffuse map alone is edited, which is slot 1 there)
	rollout->setVisible(shown && m_RolloutsVisible && (!m_StandardOnly || m_MultiSlot == 0));
	if (!shown)
		return;
	const NLMTL::CTextureSlot &texture = m_Target->params().Slots[m_MultiSlot];
	static_cast<CElidedLabel *>(m_MultiCaption)->setText(QString("%1: %2").arg(slotWords((uint)m_MultiSlot), fromStd(texture.Name)));
	QString reason;
	const bool editable = m_Target->canChangeTexture((uint)m_MultiSlot, STextureChange::SetMultiFile, reason);
	for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
	{
		QLineEdit *field = m_MultiFields[k];
		const QString authored = fromStd(texture.MultiFiles[k]);
		field->setText(authored);
		// the files of a multi bitmap share their folder: the field shows the end, the file name
		field->setCursorPosition(authored.size());
		QString error;
		const QString path = resolvedFile(texture.MultiFiles[k], &error);
		field->setProperty("resolvedPath", path);
		// a file that is not found in the color of an error (of the theme in force: made again at a change of the palette)
		const bool missing = !authored.isEmpty() && path.isEmpty();
		NLMTLUI::setDerivedPalette(field, missing ? [](const QPalette &inherited, QPalette &own) { own.setColor(QPalette::Text, NLMTLUI::severityColour(inherited, NLMTLUI::TSeverity::Error)); } : NLMTLUI::TDerivePalette());
		const QString note = m_TextureNote && !path.isEmpty() ? m_TextureNote(path) : QString();
		field->setToolTip(authored.isEmpty() ? QString("ID %1 has no file: Get chooses one, or drop a texture file here").arg(k + 1)
		                                     : (path.isEmpty() ? error : NLMTLDOC::pathInText(path) + (note.isEmpty() ? QString() : "\n" + note)));
		m_MultiGet[k]->setEnabled(editable);
		m_MultiGet[k]->setToolTip(editable ? QString("Select the texture of ID %1").arg(k + 1) : reason);
		m_MultiView[k]->setEnabled(!path.isEmpty());
	}
}

void CMaterialRollouts::updatePlacementRows()
{
	CRolloutLayout *layout = m_Rollouts[RolloutTextures].Layout;
	if (!layout)
		return;
	for (uint slot = 0; slot < NLMTL::NumTextureSlots; ++slot)
	{
		const bool open = m_PlacementOpen[slot] && m_MapButtons[slot] && m_MapButtons[slot]->isExpandable();
		layout->setCollapsed(QString("placement_%1").arg(slot + 1), !open);
	}
	// the placement of the Diffuse map of a Standard material is that of slot 1, open or closed with it
	if (m_StandardMaps.Layout && m_StandardDiffuse)
		m_StandardMaps.Layout->setCollapsed("placement_std", !(m_PlacementOpen[0] && m_StandardDiffuse->isExpandable()));
}

void CMaterialRollouts::updateEnabled()
{
	const NLMTL::CEnableState state = m_Target ? m_Target->enableState() : NLMTL::CEnableState();
	const NLMTL::CMaterialParams &params = m_Target ? m_Target->params() : emptyParams();
	for (const SBinding &binding : m_Bindings)
	{
		bool enabled;
		bool visible = true;
		QString reason;
		if (binding.Key.isStandardField())
		{
			// no rule of the script is about it: the document says whether it takes an edit
			enabled = true;
		}
		else if (binding.Key.isTexField())
		{
			const int slot = NLMTL::paramInfo(binding.Key.Param).Slot;
			const NLMTL::CTextureSlot &texture = params.Slots[slot];
			enabled = state.Enabled[binding.Key.Param] && (texture.Kind == NLMTL::TexMapBitmap || texture.Kind == NLMTL::TexMapMultiBitmap);
			// an animated coordinate is edited on the timeline; its constant is not what plays
			const sint coord = NLMTL::texFieldInfo(binding.Key.Field).TrackCoord;
			if (coord >= 0 && !texture.Tracks[coord].Keys.empty())
			{
				enabled = false;
				// the default animation of a node (in a .max file one with Allow automatic animation) has the tracks of a
				// material only where the material exports its texture matrix (SHAPEANIM::buildNodeAnim, the assimp backend's
				// buildAnimation), and only for a node that exports its animated materials: without the matrix nothing of it
				// plays, in the view as in the game
				const QString field = fromStd(NLMTL::texFieldInfo(binding.Key.Field).Label);
				const QString keys = QString::number(texture.Tracks[coord].Keys.size());
				if (params.Kind == NLMTL::MaterialNel && params.bExportTextureMatrix)
					reason = QString("%1 is animated in the file (%2 keys): View > Play Animation plays it on a node that exports its animated materials "
					                 "(Export animated materials, and in a .max file Allow automatic animation); its keys cannot be edited here.")
					             .arg(field, keys);
				else
					reason = QString("%1 is animated in the file (%2 keys), but the material exports no texture matrix: View > Play Animation does not move "
					                 "it, nor does the game; its keys cannot be edited here.")
					             .arg(field, keys);
			}
		}
		else
		{
			enabled = state.Enabled[binding.Key.Param];
			visible = state.Visible[binding.Key.Param];
		}
		// what the document or its backend refuses for this parameter, with the reason
		// (a map button asks canChangeTexture for each of its actions)
		const bool mapButton = binding.Key.isParam() && NLMTL::paramInfo(binding.Key.Param).Type == NLMTL::ParamTexMap;
		if (enabled && m_Target && !mapButton && !m_Target->canEditParam(binding.Key, reason))
			enabled = false;
		// what the export of this kind of file makes of the placement beside the values of its rows
		QString placement;
		if (m_Target && binding.Key.isTexField() && NLMTLDOC::isPlacementRow(binding.Key.Field))
			placement = m_Target->placementNote((uint)NLMTL::paramInfo(binding.Key.Param).Slot);
		if (!placement.isEmpty())
			binding.Widget->setToolTip((reason.isEmpty() ? binding.ToolTip : reason) + QStringLiteral("\n") + placement);
		else if (!reason.isEmpty())
			binding.Widget->setToolTip(reason);
		else if (binding.Key.isTexField() || binding.OwnToolTip)
			binding.Widget->setToolTip(binding.ToolTip);
		binding.Widget->setEnabled(enabled);
		if (binding.Caption)
			binding.Caption->setEnabled(enabled);
		if (m_Target && binding.Widget->isHidden() == visible)
		{
			binding.Widget->setVisible(visible);
			if (binding.Caption)
				binding.Caption->setVisible(visible);
		}
	}
	for (uint slot = 0; slot < NLMTL::NumTextureSlots; ++slot)
	{
		const int index = m_ByKey.value(NLMTL::CParamKey(NLMTL::enableSlotParam(slot)), -1);
		if (index >= 0)
			static_cast<QCheckBox *>(m_Bindings[index].Widget)->setText(fromStd(state.SlotCaption[slot].empty() ? NLMTL::slotCaption(NLMTL::ShaderNormal, slot) : state.SlotCaption[slot]));
	}
	for (QPushButton *button : m_AlphaPresets)
	{
		if (button)
			button->setEnabled(state.AlphaPresets);
	}
	if (m_StagePreset)
		m_StagePreset->setEnabled(state.StagePresets);
	if (m_VertexProgram)
		m_VertexProgram->setEnabled(state.VertexProgram);
}

CRollout *CMaterialRollouts::rollout(TRolloutId id) const
{
	return id >= 0 && id < RolloutCount ? m_Rollouts[id].Rollout : nullptr;
}

CRolloutLayout *CMaterialRollouts::layout(TRolloutId id) const
{
	return id >= 0 && id < RolloutCount ? m_Rollouts[id].Layout : nullptr;
}

QWidget *CMaterialRollouts::control(const NLMTL::CParamKey &key) const
{
	int index = m_StandardOnly ? m_StandardByKey.value(key, -1) : -1;
	if (index < 0)
		index = m_ByKey.value(key, -1);
	// (a key only the Maps of a Standard material have: its control is there, shown or not)
	if (index < 0)
		index = m_StandardByKey.value(key, -1);
	return index >= 0 ? m_Bindings[index].Widget : nullptr;
}

QWidget *CMaterialRollouts::standardMapsControl(const NLMTL::CParamKey &key) const
{
	const int index = m_StandardByKey.value(key, -1);
	return index >= 0 ? m_Bindings[index].Widget : nullptr;
}

int CMaterialRollouts::bindingCount(const NLMTL::CParamKey &key) const
{
	int count = 0;
	for (const SBinding &binding : m_Bindings)
		count += binding.Key == key && !binding.StandardMaps ? 1 : 0;
	return count;
}

QVector<NLMTL::CParamKey> CMaterialRollouts::boundKeys() const
{
	QVector<NLMTL::CParamKey> keys;
	for (const SBinding &binding : m_Bindings)
		if (!binding.StandardMaps || (m_StandardOnly && !m_ByKey.contains(binding.Key)))
			keys.append(binding.Key);
	return keys;
}

QPushButton *CMaterialRollouts::alphaPresetButton(NLMTL::TAlphaPreset preset) const
{
	return m_AlphaPresets[preset];
}

CMapButton *CMaterialRollouts::mapButton(uint slot) const
{
	return slot < NLMTL::NumTextureSlots ? m_MapButtons[slot] : nullptr;
}

QWidget *CMaterialRollouts::placementPanel(uint slot) const
{
	return slot < NLMTL::NumTextureSlots ? m_Placements[slot] : nullptr;
}

bool CMaterialRollouts::isPlacementOpen(uint slot) const
{
	return slot < NLMTL::NumTextureSlots && m_PlacementOpen[slot] && m_MapButtons[slot] && m_MapButtons[slot]->isExpandable();
}

void CMaterialRollouts::setPlacementOpen(uint slot, bool open)
{
	if (slot >= NLMTL::NumTextureSlots)
		return;
	m_PlacementOpen[slot] = open;
	if (m_MapButtons[slot])
		m_MapButtons[slot]->setExpanded(open);
	if (slot == 0 && m_StandardDiffuse)
		m_StandardDiffuse->setExpanded(open);
	updatePlacementRows();
}

void CMaterialRollouts::setMultiBitmapSlot(int slot)
{
	m_MultiSlot = slot;
	refreshMultiBitmap();
	updateEnabled();
}

QLineEdit *CMaterialRollouts::multiFileField(int index) const
{
	return index >= 0 && index < (int)NLMTL::NumMultiBitmapFiles ? m_MultiFields[index] : nullptr;
}

QPushButton *CMaterialRollouts::multiFileGetButton(int index) const
{
	return index >= 0 && index < (int)NLMTL::NumMultiBitmapFiles ? m_MultiGet[index] : nullptr;
}
