/**
 * \file ut_rollout_layout.test.cpp
 * \brief Tests of CRolloutLayout: the flow rules of the script on the transcribed rollouts at 100, 125 and 150 percent.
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

#include <gtest/gtest.h>

#include <memory>

#include <QAbstractItemView>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QRadioButton>

#include "test_rollouts.h"
#include "test_support.h"
#include "widgets/color_swatch.h"
#include "widgets/elided_label.h"
#include "widgets/group_box.h"
#include "widgets/map_button.h"
#include "widgets/rollout_layout.h"
#include "widgets/spinner.h"

using namespace NLMTLUI;
using namespace NLMTLTEST;

namespace {

typedef CRolloutLayout::SPlacement TPlacement;

const double s_Scales[3] = { 1.0, 1.25, 1.5 };

int scaledPixels(int pixels, double scale)
{
	return int(pixels * scale + 0.5);
}

QString scaleName(double scale)
{
	return QString::number(int(scale * 100));
}

/// A panel of a rollout of the fixture with its layout
struct SPanel
{
	CRolloutLayout *Layout = nullptr; // before the panel: the panel's creation sets it
	std::unique_ptr<QWidget> Panel;

	SPanel(const QString &title, double scale)
	    : Panel(createPanel(title, scale, &Layout))
	{
	}
};

QStringList controlIds(const CRolloutLayout *layout)
{
	QStringList ids;
	for (const QString &id : layout->ids())
		if (!id.startsWith(QLatin1String("group:")))
			ids << id;
	return ids;
}

/// The geometry invariants of the rules of rollout_layout.h that hold for every rollout at every scale
void checkInvariants(const SPanel &p, double scale, const QString &title)
{
	SCOPED_TRACE(qPrintable(title + QStringLiteral(" at ") + scaleName(scale) + QStringLiteral(" %")));
	const CRolloutLayout *layout = p.Layout;
	const CRolloutLayout::SMetrics &m = layout->metrics();
	const QVector<TPlacement> placements = layout->placements();
	const QVector<CRolloutLayout::SGroupPlacement> groups = layout->groups();
	ASSERT_FALSE(placements.isEmpty());

	// the width of the panel is the legacy width at the scale
	const int width = scaledPixels(CRolloutLayout::LegacyWidth, scale);
	EXPECT_EQ(width, layout->sizeHint().width());
	EXPECT_EQ(width, p.Panel->width());
	EXPECT_EQ(layout->sizeHint().height(), p.Panel->height());
	const QRect content(0, 0, width, layout->sizeHint().height());

	// the controls are in the order of the script
	QStringList placed;
	for (const TPlacement &t : placements)
		placed << t.Id;
	EXPECT_EQ(controlIds(layout), placed);

	for (int i = 0; i < placements.size(); ++i)
	{
		const TPlacement &t = placements[i];
		SCOPED_TRACE(qPrintable(t.Id));

		// inside the panel, inside its group, and the widget is where the placement says
		EXPECT_TRUE(content.adjusted(m.Margin, m.Margin, -m.Margin, -m.Margin).contains(t.Rect)) << "nothing is clipped by the panel";
		if (t.GroupIndex >= 0)
			EXPECT_TRUE(groups[t.GroupIndex].Rect.contains(t.Rect)) << "inside its group box";
		EXPECT_TRUE(t.Rect.contains(t.ControlRect));
		if (!t.CaptionRect.isEmpty())
		{
			EXPECT_TRUE(t.Rect.contains(t.CaptionRect));
			EXPECT_FALSE(t.CaptionRect.intersects(t.ControlRect)) << "the caption does not cover the control";
		}
		if (t.Kind != CRolloutLayout::KindRadioButtons)
		{
			QWidget *widget = layout->widget(t.Id);
			ASSERT_NE(nullptr, widget);
			EXPECT_EQ(t.ControlRect, widget->geometry());
			EXPECT_TRUE(p.Panel->rect().contains(widget->geometry())) << "the widget is inside the panel";
			if (CElidedLabel *caption = layout->caption(t.Id))
				EXPECT_EQ(t.CaptionRect, caption->geometry());
		}

		// order: left to right inside a row, top to bottom between rows
		if (i > 0)
		{
			const TPlacement &before = placements[i - 1];
			if (t.Row == before.Row)
			{
				EXPECT_GT(t.Column, before.Column);
				EXPECT_GE(t.Rect.left(), before.Rect.right() + 1) << "a control starts after the one before it ends";
			}
			else
			{
				EXPECT_EQ(before.Row + 1, t.Row);
				EXPECT_GT(t.RowRect.top(), before.RowRect.bottom()) << "the next row is below";
			}
		}

		// no two controls overlap
		for (int j = i + 1; j < placements.size(); ++j)
			EXPECT_FALSE(t.Rect.intersects(placements[j].Rect)) << qPrintable(placements[j].Id);

		// columns: equal widths, and the control is in its column (or reaches beside it in overflow mode)
		if (t.Mode == CRolloutLayout::ModeColumns)
			EXPECT_TRUE(t.ColumnRect.contains(t.Rect)) << "a control that fits is inside its column";
		if (t.Mode != CRolloutLayout::ModePacked)
		{
			for (const TPlacement &other : placements)
				if (other.Row == t.Row)
					EXPECT_LE(std::abs(other.ColumnRect.width() - t.ColumnRect.width()), 1) << "the columns of a row are of equal width";
		}

		// right aligned controls end at the edge of their column, and the last column ends at the edge of the content
		if (t.Align == SAttrs::AlignRight)
		{
			if (t.Mode != CRolloutLayout::ModePacked)
				EXPECT_EQ(t.ColumnRect.right(), t.Rect.right());
			if (t.Column == t.Columns - 1 && t.Rect.width() > 0)
				EXPECT_EQ(t.InnerRect.right(), t.Rect.right()) << "right aligned at the end of the row ends at the edge of the content";
		}
		if (t.Align == SAttrs::AlignLeft && t.Column == 0)
			EXPECT_EQ(t.InnerRect.left(), t.Rect.left()) << "left aligned in the first column starts at the edge of the content";
	}

	// the group boxes are inside the panel, inside each other's parents, and do not overlap
	for (int i = 0; i < groups.size(); ++i)
	{
		EXPECT_TRUE(content.adjusted(m.Margin, m.Margin, -m.Margin, -m.Margin).contains(groups[i].Rect)) << qPrintable(groups[i].Title);
		for (int j = i + 1; j < groups.size(); ++j)
			if (groups[i].Parent == groups[j].Parent)
				EXPECT_FALSE(groups[i].Rect.intersects(groups[j].Rect));
	}
}

} // namespace

TEST(CUTMtlRolloutLayout, everyRolloutHoldsItsInvariantsAtEveryScale)
{
	for (const QString &title : rolloutTitles())
		for (double scale : s_Scales)
		{
			SPanel p(title, scale);
			checkInvariants(p, scale, title);
			if (title == QLatin1String("NeL Basic Parameters") || title == QLatin1String("NeL Slot 1"))
				saveWidget(p.Panel.get(), QStringLiteral("rollout_%1_%2").arg(title.simplified().replace(QLatin1Char(' '), QLatin1Char('_'))).arg(scaleName(scale)));
		}
}

TEST(CUTMtlRolloutLayout, legacyWidthScalesWithTheDisplay)
{
	EXPECT_EQ(328, CRolloutLayout::LegacyWidth);
	for (double scale : s_Scales)
	{
		SPanel p(QStringLiteral("NeL Basic Parameters"), scale);
		EXPECT_EQ(scaledPixels(328, scale), p.Panel->width());
		EXPECT_EQ(scale, p.Layout->scale());
	}
	SPanel hundred(QStringLiteral("NeL Material"), 1.0);
	SPanel big(QStringLiteral("NeL Material"), 1.5);
	EXPECT_NEAR(double(big.Panel->height()) / hundred.Panel->height(), 1.5, 0.15) << "the panel grows with the display";
}

TEST(CUTMtlRolloutLayout, basicParametersHaveTheRowsOfTheScript)
{
	SPanel p(QStringLiteral("NeL Basic Parameters"), 1.0);
	const QVector<TPlacement> t = p.Layout->placements();
	ASSERT_EQ(3 + 3 + 3 + 3, t.size());

	// row 1: across 3, centred label, centred label, check box on the right
	EXPECT_EQ(t[0].Row, t[1].Row);
	EXPECT_EQ(t[0].Row, t[2].Row);
	EXPECT_EQ(3, t[0].Columns);
	EXPECT_EQ(SAttrs::AlignCenter, t[0].Align);
	EXPECT_EQ(SAttrs::AlignRight, t[2].Align);
	// the groups are rows of their own
	EXPECT_NE(t[2].Row, t[3].Row);
	EXPECT_EQ(t[3].Row, t[4].Row);
	EXPECT_EQ(t[3].Row, t[5].Row);
	EXPECT_NE(t[5].Row, t[6].Row);
	EXPECT_EQ(t[6].Row, t[7].Row);
	EXPECT_EQ(t[6].Row, t[8].Row);
	EXPECT_EQ(t[9].Row, t[11].Row);

	// the groups in order
	const QVector<CRolloutLayout::SGroupPlacement> g = p.Layout->groups();
	ASSERT_EQ(3, g.size());
	EXPECT_EQ(QStringLiteral("Standard Lighting"), g[0].Title);
	EXPECT_EQ(QStringLiteral("Specular"), g[1].Title);
	EXPECT_EQ(QStringLiteral("Self Illumination"), g[2].Title);
	EXPECT_LT(g[0].Rect.bottom(), g[1].Rect.top());
	EXPECT_LT(g[1].Rect.bottom(), g[2].Rect.top());

	// the check box 2-Sided is flush right: its right edge is the right edge of the content area
	const TPlacement twoSided = p.Layout->placement(QStringLiteral("cbTwoSided"));
	EXPECT_EQ(328 - 4 - 1, twoSided.Rect.right());
	// the centred label is in the middle of its column (rule 5), while the row keeps its columns and the label
	// stays inside its column (rule 10): the address of lblNlbpB beside it is wider than a column, and on a
	// machine whose font is wider than the reference one the row gives its columns up for it (rule 10), where
	// the controls are packed in order from the left
	const TPlacement title = p.Layout->placement(QStringLiteral("lblNlbpA"));
	if (title.Mode != CRolloutLayout::ModePacked && title.ColumnRect.contains(title.Rect))
		EXPECT_NEAR(title.Rect.center().x(), title.ColumnRect.center().x(), 1);
	// three equal columns of 104
	EXPECT_EQ(104, t[0].ColumnRect.width());
	EXPECT_EQ(104, t[1].ColumnRect.width());
	EXPECT_EQ(104, t[2].ColumnRect.width());

	// inside a group the three columns divide the width of the group: 328 - 2 * 4 - 2 * 6 = 308
	const TPlacement ambient = p.Layout->placement(QStringLiteral("cpAmbient"));
	EXPECT_EQ(100, ambient.ColumnRect.width());
	EXPECT_EQ(4 + 6, ambient.ColumnRect.left());
}

TEST(CUTMtlRolloutLayout, spinnersAndSwatchesAreCaptionAndField)
{
	SPanel p(QStringLiteral("NeL Basic Parameters"), 1.0);
	const TPlacement opacity = p.Layout->placement(QStringLiteral("spOpacity"));
	EXPECT_EQ(SAttrs::AlignLeft, opacity.Align);
	EXPECT_FALSE(opacity.CaptionRect.isEmpty());
	EXPECT_LT(opacity.CaptionRect.right(), opacity.ControlRect.left()) << "the caption is left of the field";
	EXPECT_EQ(opacity.ColumnRect.right(), opacity.ControlRect.right()) << "no width: the field fills the column";
	EXPECT_NE(nullptr, p.Layout->find<CSpinner>(QStringLiteral("spOpacity")));
	EXPECT_EQ(100.0, p.Layout->find<CSpinner>(QStringLiteral("spOpacity"))->value());
	EXPECT_EQ(QStringLiteral("Opacity"), p.Layout->caption(QStringLiteral("spOpacity"))->text());
	EXPECT_NE(nullptr, p.Layout->find<CColorSwatch>(QStringLiteral("cpAmbient")));
	EXPECT_EQ(QColor(63, 63, 63), p.Layout->find<CColorSwatch>(QStringLiteral("cpAmbient"))->color());
	EXPECT_EQ(QStringLiteral("Ambient"), p.Layout->find<CColorSwatch>(QStringLiteral("cpAmbient"))->label());
}

TEST(CUTMtlRolloutLayout, spinnerWithAWidthIsThatWide)
{
	for (double scale : s_Scales)
	{
		SPanel p(QStringLiteral("NeL Material"), scale);
		const TPlacement bump = p.Layout->placement(QStringLiteral("cfBumpUScale"));
		EXPECT_EQ(scaledPixels(70, scale), bump.ControlRect.width()) << qPrintable(scaleName(scale));
		EXPECT_EQ(SAttrs::AlignRight, bump.Align);
		EXPECT_EQ(bump.ColumnRect.right(), bump.Rect.right());
		const TPlacement alpha = p.Layout->placement(QStringLiteral("sdConstantAlpha"));
		(void)alpha; // in the slot rollout; checked there
		// the spinner types of the script
		EXPECT_EQ(CSpinner::Integer, p.Layout->find<CSpinner>(QStringLiteral("ciLightMapChannel"))->kind());
		CSpinner *zbias = p.Layout->find<CSpinner>(QStringLiteral("cfZBias"));
		EXPECT_EQ(CSpinner::Float, zbias->kind());
		EXPECT_EQ(3, zbias->decimals()) << "the scale 0.001 needs three decimals";
		EXPECT_DOUBLE_EQ(0.001, zbias->singleStep());
		EXPECT_EQ(-100.0, zbias->minimum());
		EXPECT_EQ(100.0, zbias->maximum());
	}
}

TEST(CUTMtlRolloutLayout, dropDownListsHaveTheirCaptionAbove)
{
	SPanel p(QStringLiteral("NeL Material"), 1.0);
	const TPlacement shader = p.Layout->placement(QStringLiteral("dlShaderType"));
	EXPECT_EQ(QStringLiteral("Shaders Type"), p.Layout->caption(QStringLiteral("dlShaderType"))->text());
	EXPECT_LT(shader.CaptionRect.bottom(), shader.ControlRect.top()) << "above the list";
	EXPECT_EQ(shader.CaptionRect.left(), shader.ControlRect.left());
	EXPECT_EQ(shader.InnerRect.left(), shader.ControlRect.left());
	EXPECT_EQ(shader.InnerRect.right(), shader.ControlRect.right()) << "a list without width fills the row";
	QComboBox *combo = p.Layout->find<QComboBox>(QStringLiteral("dlShaderType"));
	ASSERT_NE(nullptr, combo);
	EXPECT_EQ(8, combo->count());
	EXPECT_EQ(QStringLiteral("Normal (simple multitexture material)"), combo->itemText(0));

	// the two lists across 2 are equal columns, side by side
	const TPlacement source = p.Layout->placement(QStringLiteral("dlBlendSrcFunc"));
	const TPlacement dest = p.Layout->placement(QStringLiteral("dlBlendDestFunc"));
	EXPECT_EQ(source.Row, dest.Row);
	EXPECT_EQ(source.ControlRect.width(), dest.ControlRect.width());
	EXPECT_EQ(source.ControlRect.top(), dest.ControlRect.top());
	EXPECT_EQ(10, p.Layout->find<QComboBox>(QStringLiteral("dlBlendSrcFunc"))->count());
}

TEST(CUTMtlRolloutLayout, slotRolloutHasSixListsAcross)
{
	SPanel p(QStringLiteral("NeL Slot 1"), 1.0);
	const QStringList six = QStringList() << QStringLiteral("dlRgbArg0") << QStringLiteral("dlRgbArg0Operand") << QStringLiteral("dlRgbArg1") << QStringLiteral("dlRgbArg1Operand") << QStringLiteral("dlRgbArg2") << QStringLiteral("dlRgbArg2Operand");
	int width = -1;
	int row = -1;
	for (int i = 0; i < six.size(); ++i)
	{
		const TPlacement t = p.Layout->placement(six[i]);
		EXPECT_EQ(CRolloutLayout::ModeColumns, t.Mode);
		EXPECT_EQ(6, t.Columns);
		EXPECT_EQ(i, t.Column);
		if (i == 0)
		{
			width = t.ControlRect.width();
			row = t.Row;
		}
		EXPECT_EQ(row, t.Row);
		EXPECT_LE(std::abs(width - t.ControlRect.width()), 1);
	}
	EXPECT_EQ((328 - 8 - 12 - 5 * 4) / 6, width) << "six equal columns in the width of a group";

	// the lists of the first row are two columns, the row below has six
	EXPECT_EQ(2, p.Layout->placement(QStringLiteral("dlRgbOperation")).Columns);
	EXPECT_EQ(p.Layout->placement(QStringLiteral("dlRgbOperation")).Row + 1, row);

	// the item lists of the script, with the fifth "Texture" of slot 1 alpha
	EXPECT_EQ(4, p.Layout->find<QComboBox>(QStringLiteral("dlRgbArg0"))->count());
	EXPECT_EQ(5, p.Layout->find<QComboBox>(QStringLiteral("dlAlphaArg0"))->count());
	EXPECT_EQ(QStringLiteral("Oper1 Operand"), p.Layout->caption(QStringLiteral("dlRgbArg1Operand"))->text());
	EXPECT_EQ(QStringLiteral("Oper1"), p.Layout->caption(QStringLiteral("dlAlphaArg1Operand"))->text());
	EXPECT_EQ(16, p.Layout->find<QComboBox>(QStringLiteral("dlTextureShader"))->count());

	// the extended group: a list of 100 and a colour picker of 40 high, on the right
	const TPlacement shader = p.Layout->placement(QStringLiteral("dlTextureShader"));
	const TPlacement constant = p.Layout->placement(QStringLiteral("cpConstant"));
	EXPECT_EQ(100, shader.ControlRect.width());
	EXPECT_EQ(40, constant.ControlRect.height());
	EXPECT_EQ(SAttrs::AlignRight, constant.Align);
	EXPECT_EQ(constant.InnerRect.right(), constant.Rect.right());
	EXPECT_EQ(50, p.Layout->placement(QStringLiteral("sdConstantAlpha")).ControlRect.width());
}

TEST(CUTMtlRolloutLayout, slotRolloutsDifferInTheirFifthItem)
{
	for (int slot = 1; slot <= 4; ++slot)
	{
		QWidget panel;
		CRolloutLayout layout(&panel, 1.0);
		buildNelSlot(&layout, slot);
		const bool rgbFifth = slot == 2 || slot == 4;
		const bool alphaFifth = slot == 1 || slot == 3 || slot == 4;
		EXPECT_EQ(rgbFifth ? 5 : 4, layout.find<QComboBox>(QStringLiteral("dlRgbArg0"))->count()) << slot;
		EXPECT_EQ(alphaFifth ? 5 : 4, layout.find<QComboBox>(QStringLiteral("dlAlphaArg0"))->count()) << slot;
	}
}

TEST(CUTMtlRolloutLayout, textureRowsPackWhenTheirWidthsDoNotFitEqualColumns)
{
	for (double scale : s_Scales)
	{
		SPanel p(QStringLiteral("NeL Textures"), scale);
		SCOPED_TRACE(qPrintable(scaleName(scale)));
		for (int slot = 1; slot <= 8; ++slot)
		{
			const QString n = QString::number(slot);
			const TPlacement enable = p.Layout->placement(QStringLiteral("cbEnableSlot_") + n);
			const TPlacement map = p.Layout->placement(QStringLiteral("mbTexture_") + n);
			const TPlacement envMap = p.Layout->placement(QStringLiteral("cbTexGen_") + n);
			EXPECT_EQ(enable.Row, map.Row);
			EXPECT_EQ(enable.Row, envMap.Row);
			EXPECT_EQ(CRolloutLayout::ModePacked, enable.Mode) << "110 + 160 + a check box do not fit three columns";
			EXPECT_EQ(scaledPixels(110, scale), enable.ControlRect.width());
			EXPECT_EQ(scaledPixels(160, scale), map.ControlRect.width());
			EXPECT_EQ(enable.InnerRect.left(), enable.Rect.left());
			EXPECT_LT(enable.Rect.right(), map.Rect.left());
			EXPECT_LT(map.Rect.right(), envMap.Rect.left());
			EXPECT_EQ(envMap.InnerRect.right(), envMap.Rect.right()) << "the EnvMap check box is at the right edge";
		}
		// the map button is a map button and says what the script says
		CMapButton *button = p.Layout->find<CMapButton>(QStringLiteral("mbTexture_3"));
		ASSERT_NE(nullptr, button);
		EXPECT_EQ(QStringLiteral("Select the texture 3"), button->toolTip());
		EXPECT_EQ(QStringLiteral("None"), button->displayText());
	}
}

TEST(CUTMtlRolloutLayout, headerRowOfTheTexturesIsFourColumns)
{
	SPanel p(QStringLiteral("NeL Textures"), 1.0);
	const TPlacement enabled = p.Layout->placement(QStringLiteral("lblNttBl"));
	const TPlacement envMap = p.Layout->placement(QStringLiteral("lblNttBr"));
	EXPECT_EQ(4, enabled.Columns);
	EXPECT_EQ(3, envMap.Column);
	EXPECT_EQ(enabled.Row, envMap.Row);
	EXPECT_EQ(envMap.InnerRect.right(), envMap.Rect.right());
	// the line above is right aligned on its own row
	const TPlacement note = p.Layout->placement(QStringLiteral("lblNttA"));
	EXPECT_EQ(1, note.Columns);
	EXPECT_EQ(note.InnerRect.right(), note.Rect.right());
	EXPECT_EQ(note.Row + 1, enabled.Row);
}

TEST(CUTMtlRolloutLayout, longLabelsAreCutToFitTheirRow)
{
	SPanel p(QStringLiteral("NeL Material"), 1.0);
	const TPlacement fresnel = p.Layout->placement(QStringLiteral("lbWaterFresnel"));
	EXPECT_EQ(CRolloutLayout::ModePacked, fresnel.Mode);
	EXPECT_EQ(4, fresnel.Columns);
	CElidedLabel *label = p.Layout->find<CElidedLabel>(QStringLiteral("lbWaterFresnel"));
	EXPECT_TRUE(label->isElided()) << "200 pixels of text in the 86 that are left";
	// the three spinners of 70 keep their width and sit at the right edge
	const TPlacement power = p.Layout->placement(QStringLiteral("cfWaterFresnelPower"));
	EXPECT_EQ(70, power.ControlRect.width());
	EXPECT_EQ(power.InnerRect.right(), power.Rect.right());
	EXPECT_EQ(70, p.Layout->placement(QStringLiteral("cfWaterFresnelBias")).ControlRect.width());

	// nothing else in the four rollouts is cut at 100 percent, except the one line of the Setup Stage group, which is
	// wider than the rollout in the script itself. What is cut depends on the width of the font: the reference is
	// the interface font of the artists (Segoe UI 9), and a machine without it sets a wider one, where the rows of
	// long text give width up for another label of the script
	if (QApplication::font().family().compare(QLatin1String("Segoe UI"), Qt::CaseInsensitive) == 0)
	{
		for (const QString &title : rolloutTitles())
		{
			SPanel q(title, 1.0);
			for (const QString &id : q.Layout->ids())
			{
				CElidedLabel *l = q.Layout->find<CElidedLabel>(id);
				if (l && l->isElided())
					EXPECT_TRUE(id == QLatin1String("lbWaterFresnel") || id == QLatin1String("lblNtssA")) << qPrintable(title) << ": " << qPrintable(id) << ": " << qPrintable(l->text());
			}
		}
	}
}

TEST(CUTMtlRolloutLayout, centredLabelsOverflowTheirColumnWhenThereIsRoom)
{
	SPanel p(QStringLiteral("NeL Basic Parameters"), 1.0);
	const TPlacement url = p.Layout->placement(QStringLiteral("lblNlbpB"));
	// rule 10: the address overflows toward the free sides of its column while the row holds, and keeps two
	// pixels from the title and the check box beside it. On a machine whose font is wider than the reference
	// one (Segoe UI 9) the address does not fit beside them, and the row gives its columns up: the controls
	// are packed in order from the left, and the address gives width up for the row to hold them
	if (url.Mode == CRolloutLayout::ModeOverflow)
	{
		EXPECT_GT(url.Rect.width(), url.ColumnRect.width()) << "the address is wider than a column of 104";
		EXPECT_NEAR(url.Rect.center().x(), url.ColumnRect.center().x(), 1) << "centred on its column";
		EXPECT_FALSE(p.Layout->find<CElidedLabel>(QStringLiteral("lblNlbpB"))->isElided());
	}
	else
	{
		EXPECT_NE(CRolloutLayout::ModeColumns, url.Mode) << "the address is wider than a column of 104";
	}
}

TEST(CUTMtlRolloutLayout, aRowIsCentredOnItsHeight)
{
	SPanel p(QStringLiteral("NeL Material"), 1.0);
	const TPlacement label = p.Layout->placement(QStringLiteral("cfZBiasLabel"));
	const TPlacement spinner = p.Layout->placement(QStringLiteral("cfZBias"));
	EXPECT_EQ(label.Row, spinner.Row);
	EXPECT_LE(std::abs(label.Rect.center().y() - spinner.Rect.center().y()), 1);
	// the 40 pixel colour picker next to a list: both centred on the row
	const TPlacement user = p.Layout->placement(QStringLiteral("cpUserColor"));
	EXPECT_EQ(40, user.ControlRect.height());
	const TPlacement vertex = p.Layout->placement(QStringLiteral("dlVertexProgram"));
	EXPECT_LE(std::abs(user.Rect.center().y() - vertex.Rect.center().y()), 1);
}

TEST(CUTMtlRolloutLayout, groupsFrameTheirControlsAndNest)
{
	SPanel p(QStringLiteral("NeL Material"), 1.0);
	const QVector<CRolloutLayout::SGroupPlacement> groups = p.Layout->groups();
	ASSERT_EQ(5, groups.size());
	EXPECT_EQ(QStringLiteral("Light"), groups[0].Title);
	EXPECT_EQ(QStringLiteral("Alpha"), groups[1].Title);
	EXPECT_EQ(QStringLiteral("Z buffer"), groups[2].Title);
	EXPECT_EQ(QStringLiteral("Water"), groups[3].Title);
	EXPECT_EQ(QStringLiteral("Extended"), groups[4].Title);
	// every group is as wide as the panel less its margins, controls are inset by 6 from its sides
	for (const CRolloutLayout::SGroupPlacement &g : groups)
	{
		EXPECT_EQ(4, g.Rect.left());
		EXPECT_EQ(328 - 8, g.Rect.width());
	}
	const TPlacement unlighted = p.Layout->placement(QStringLiteral("cbUnlighted"));
	EXPECT_EQ(groups[0].Rect.left() + 6, unlighted.Rect.left());
	EXPECT_GE(unlighted.Rect.top(), groups[0].Rect.top() + p.Layout->find<CGroupBox>(QStringLiteral("group:Light"))->titleHeight());
	// the shader list is before the first group, in the panel itself
	EXPECT_LT(p.Layout->placement(QStringLiteral("dlShaderType")).Rect.bottom(), groups[0].Rect.top());
	EXPECT_EQ(-1, p.Layout->placement(QStringLiteral("dlShaderType")).GroupIndex);
	EXPECT_EQ(0, unlighted.GroupIndex);

	// the group boxes are widgets, below their controls
	CGroupBox *light = p.Layout->find<CGroupBox>(QStringLiteral("group:Light"));
	ASSERT_NE(nullptr, light);
	EXPECT_EQ(groups[0].Rect, light->geometry());
}

TEST(CUTMtlRolloutLayout, nestedGroupsDivideTheirOwnWidth)
{
	QWidget panel;
	CRolloutLayout layout(&panel, 1.0);
	layout.beginGroup(QStringLiteral("Outer"));
	layout.beginGroup(QStringLiteral("Inner"));
	layout.addCheckBox(QStringLiteral("a"), QStringLiteral("A"), attrs().across(2));
	layout.addCheckBox(QStringLiteral("b"), QStringLiteral("B"));
	layout.endGroup();
	layout.addCheckBox(QStringLiteral("c"), QStringLiteral("C"));
	layout.endGroup();
	layout.activate();

	const QVector<CRolloutLayout::SGroupPlacement> g = layout.groups();
	ASSERT_EQ(2, g.size());
	EXPECT_EQ(-1, g[0].Parent);
	EXPECT_EQ(0, g[1].Parent);
	EXPECT_TRUE(g[0].Rect.contains(g[1].Rect));
	EXPECT_EQ(g[0].Rect.width() - 12, g[1].Rect.width());
	EXPECT_EQ(1, layout.placement(QStringLiteral("a")).GroupIndex);
	EXPECT_EQ(0, layout.placement(QStringLiteral("c")).GroupIndex);
	EXPECT_LT(g[1].Rect.bottom(), layout.placement(QStringLiteral("c")).Rect.top());
}

TEST(CUTMtlRolloutLayout, offsetMovesAControlButNotWhatFollows)
{
	QWidget panel;
	CRolloutLayout layout(&panel, 1.0);
	layout.addButton(QStringLiteral("a"), QStringLiteral("A"), attrs().width(60));
	layout.addButton(QStringLiteral("b"), QStringLiteral("B"), attrs().width(60));
	layout.activate();
	const TPlacement a0 = layout.placement(QStringLiteral("a"));
	const TPlacement b0 = layout.placement(QStringLiteral("b"));

	QWidget moved;
	CRolloutLayout layout2(&moved, 1.0);
	layout2.addButton(QStringLiteral("a"), QStringLiteral("A"), attrs().width(60).offset(40, 7));
	layout2.addButton(QStringLiteral("b"), QStringLiteral("B"), attrs().width(60));
	layout2.activate();
	const TPlacement a1 = layout2.placement(QStringLiteral("a"));
	const TPlacement b1 = layout2.placement(QStringLiteral("b"));
	EXPECT_EQ(a0.Rect.translated(40, 7), a1.Rect);
	EXPECT_EQ(b0.Rect, b1.Rect);
	EXPECT_EQ(a1.ControlRect, layout2.widget(QStringLiteral("a"))->geometry());
}

TEST(CUTMtlRolloutLayout, radioButtonsFlowInColumns)
{
	QWidget panel;
	CRolloutLayout layout(&panel, 1.0);
	const SRadioButtons radios = layout.addRadioButtons(QStringLiteral("mode"), QStringLiteral("Mode"), QStringList() << QStringLiteral("One") << QStringLiteral("Two") << QStringLiteral("Three") << QStringLiteral("Four") << QStringLiteral("Five"), 2);
	layout.addCheckBox(QStringLiteral("after"), QStringLiteral("After"));
	layout.activate();

	ASSERT_EQ(5, radios.Buttons.size());
	ASSERT_NE(nullptr, radios.Group);
	EXPECT_EQ(5, radios.Group->buttons().size());
	EXPECT_TRUE(radios.Group->exclusive());
	EXPECT_EQ(QStringLiteral("Mode"), layout.caption(QStringLiteral("mode"))->text());

	// 2 columns, 3 rows: One Two / Three Four / Five
	EXPECT_EQ(radios.Buttons[0]->geometry().top(), radios.Buttons[1]->geometry().top());
	EXPECT_LT(radios.Buttons[0]->geometry().right(), radios.Buttons[1]->geometry().left());
	EXPECT_GT(radios.Buttons[2]->geometry().top(), radios.Buttons[0]->geometry().bottom());
	EXPECT_EQ(radios.Buttons[0]->geometry().left(), radios.Buttons[2]->geometry().left());
	EXPECT_EQ(radios.Buttons[0]->geometry().left(), radios.Buttons[4]->geometry().left());
	EXPECT_EQ(radios.Buttons[2]->geometry().top(), radios.Buttons[3]->geometry().top());
	EXPECT_LT(layout.caption(QStringLiteral("mode"))->geometry().bottom(), radios.Buttons[0]->geometry().top());

	// the next control is below the last row of buttons
	EXPECT_GT(layout.placement(QStringLiteral("after")).Rect.top(), radios.Buttons[4]->geometry().bottom());
	EXPECT_EQ(layout.placement(QStringLiteral("mode")).Rect.bottom() + 1 + layout.metrics().RowGap, layout.placement(QStringLiteral("after")).Rect.top());

	radios.Buttons[3]->setChecked(true);
	radios.Buttons[1]->setChecked(true);
	EXPECT_FALSE(radios.Buttons[3]->isChecked());
}

TEST(CUTMtlRolloutLayout, aPanelCanBeAnotherWidthThanTheLegacyOne)
{
	QWidget panel;
	CRolloutLayout layout(&panel, 1.0);
	layout.setRolloutWidth(400);
	layout.addCheckBox(QStringLiteral("a"), QStringLiteral("A"), attrs().right());
	layout.addButton(QStringLiteral("b"), QStringLiteral("B"));
	layout.activate();
	EXPECT_EQ(400, panel.width());
	EXPECT_EQ(400 - 4 - 1, layout.placement(QStringLiteral("a")).Rect.right());
	EXPECT_EQ(400 - 8, layout.placement(QStringLiteral("b")).Rect.width());
}

TEST(CUTMtlRolloutLayout, emptyLayoutIsJustItsMargins)
{
	QWidget panel;
	CRolloutLayout layout(&panel, 1.0);
	EXPECT_EQ(QSize(328, 8), layout.sizeHint());
	EXPECT_TRUE(layout.placements().isEmpty());
	EXPECT_EQ(0, layout.rowCount());
}

TEST(CUTMtlRolloutLayout, aHiddenControlKeepsItsCell)
{
	QWidget panel;
	CRolloutLayout layout(&panel, 1.0);
	layout.addColorSwatch(QStringLiteral("color"), QStringLiteral("Self Illum"), QColor(0, 0, 0), attrs().across(3));
	layout.addSpinner(QStringLiteral("amount"), QStringLiteral("Self Illum"), SSpinnerSpec::integer(0, 100, 0));
	layout.addCheckBox(QStringLiteral("use"), QStringLiteral("Use Color"), attrs().right());
	layout.activate();
	const QRect before = layout.placement(QStringLiteral("amount")).Rect;
	layout.widget(QStringLiteral("color"))->hide();
	layout.invalidate();
	layout.activate();
	EXPECT_EQ(before, layout.placement(QStringLiteral("amount")).Rect) << "the script's hidden controls leave their place empty";
}

TEST(CUTMtlRolloutLayout, takingAControlOutRemovesItsCell)
{
	QWidget panel;
	CRolloutLayout layout(&panel, 1.0);
	layout.addCheckBox(QStringLiteral("a"), QStringLiteral("A"));
	layout.addCheckBox(QStringLiteral("b"), QStringLiteral("B"));
	layout.addCheckBox(QStringLiteral("c"), QStringLiteral("C"));
	layout.activate();
	ASSERT_EQ(3, layout.count());
	const int cTop = layout.placement(QStringLiteral("c")).Rect.top();

	QLayoutItem *item = layout.takeAt(1);
	ASSERT_NE(nullptr, item);
	EXPECT_EQ(layout.widget(QStringLiteral("a")), layout.itemAt(0)->widget());
	delete item;
	layout.invalidate();
	layout.activate();
	EXPECT_EQ(nullptr, layout.widget(QStringLiteral("b")));
	EXPECT_EQ(2, layout.placements().size());
	EXPECT_LT(layout.placement(QStringLiteral("c")).Rect.top(), cTop);
}

TEST(CUTMtlRolloutLayout, aControlWithoutAColumnToFitIsCutAtTheRow)
{
	QWidget panel;
	CRolloutLayout layout(&panel, 1.0);
	layout.addLabel(QStringLiteral("long"), QString(400, QLatin1Char('x')), attrs());
	layout.activate();
	const TPlacement t = layout.placement(QStringLiteral("long"));
	EXPECT_EQ(CRolloutLayout::ModePacked, t.Mode);
	EXPECT_EQ(320, t.Rect.width());
	EXPECT_TRUE(layout.find<CElidedLabel>(QStringLiteral("long"))->isElided());
}

TEST(CUTMtlRolloutLayout, filledCellsShareWhatIsLeftInAPackedRow)
{
	QWidget panel;
	CRolloutLayout layout(&panel, 1.0);
	// a 200 wide check box next to two buttons that fill their columns of 104 do not fit: the buttons share the rest
	layout.addCheckBox(QStringLiteral("a"), QStringLiteral("A"), attrs().width(200).across(3));
	layout.addButton(QStringLiteral("b"), QStringLiteral("B"));
	layout.addButton(QStringLiteral("c"), QStringLiteral("C"));
	layout.activate();
	const TPlacement a = layout.placement(QStringLiteral("a"));
	const TPlacement b = layout.placement(QStringLiteral("b"));
	const TPlacement c = layout.placement(QStringLiteral("c"));
	EXPECT_EQ(CRolloutLayout::ModePacked, a.Mode);
	EXPECT_EQ(200, a.Rect.width());
	EXPECT_EQ(320, (a.Rect.width() + 4) + (b.Rect.width() + 4) + c.Rect.width());
	EXPECT_LE(std::abs(b.Rect.width() - c.Rect.width()), 1);
	EXPECT_EQ(a.InnerRect.right(), c.Rect.right());
}

TEST(CUTMtlRolloutLayout, comboWheelGoesToThePanelWithoutTheFocus)
{
	SPanel p(QStringLiteral("NeL Material"), 1.0);
	QComboBox *combo = p.Layout->find<QComboBox>(QStringLiteral("dlBlendSrcFunc"));
	ASSERT_NE(nullptr, combo);
	combo->setCurrentIndex(2);
	sendWheel(combo, QPoint(10, 5), 1);
	EXPECT_EQ(2, combo->currentIndex()) << "a list that is not focused leaves the wheel to the panel";
	EXPECT_GE(combo->view()->minimumWidth(), combo->fontMetrics().horizontalAdvance(QStringLiteral("Inverse Destination Alpha"))) << "the opened list shows its items whole";
}

TEST(CUTMtlRolloutLayout, reviewImages)
{
	for (const QString &title : rolloutTitles())
		for (double scale : s_Scales)
		{
			SPanel p(title, scale);
			saveWidget(p.Panel.get(), QStringLiteral("rollout_%1_%2").arg(title.simplified().replace(QLatin1Char(' '), QLatin1Char('_'))).arg(scaleName(scale)));
		}
	SUCCEED();
}
