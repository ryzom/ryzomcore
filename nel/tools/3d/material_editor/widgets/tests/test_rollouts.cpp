/**
 * \file test_rollouts.cpp
 * \brief The rollouts of the NeL Material script, transcribed by hand into the builder API of CRolloutLayout.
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

#include "test_rollouts.h"

#include <QApplication>
#include <QFont>
#include <QWidget>

#include "widgets/color_swatch.h"
#include "widgets/map_button.h"

using namespace NLMTLUI;

namespace NLMTLTEST {

QStringList rolloutTitles()
{
	return QStringList() << QStringLiteral("NeL Basic Parameters") << QStringLiteral("NeL Material") << QStringLiteral("NeL Textures") << QStringLiteral("NeL Slot 1");
}

void buildBasicParameters(CRolloutLayout *l)
{
	l->addLabel(QStringLiteral("lblNlbpA"), QStringLiteral("NeL Material"), attrs().center().across(3));
	l->addLabel(QStringLiteral("lblNlbpB"), QStringLiteral("https://wiki.ryzom.dev/"), attrs().center());
	l->addCheckBox(QStringLiteral("cbTwoSided"), QStringLiteral("2-Sided"), attrs().right());

	l->beginGroup(QStringLiteral("Standard Lighting"));
	l->addColorSwatch(QStringLiteral("cpAmbient"), QStringLiteral("Ambient"), QColor(63, 63, 63), attrs().left().across(3));
	l->addColorSwatch(QStringLiteral("cpDiffuse"), QStringLiteral("Diffuse"), QColor(127, 127, 127), attrs().left());
	l->addSpinner(QStringLiteral("spOpacity"), QStringLiteral("Opacity"), SSpinnerSpec::integer(0, 100, 100), attrs().left());
	l->endGroup();

	l->beginGroup(QStringLiteral("Specular"));
	l->addColorSwatch(QStringLiteral("cpSpecular"), QStringLiteral("Specular"), QColor(255, 255, 255), attrs().left().across(3));
	l->addSpinner(QStringLiteral("spSpecularLevel"), QStringLiteral("Level"), SSpinnerSpec::integer(0, 100, 0), attrs().left());
	l->addSpinner(QStringLiteral("spGlossiness"), QStringLiteral("Glossiness"), SSpinnerSpec::integer(0, 80, 10), attrs().left());
	l->endGroup();

	l->beginGroup(QStringLiteral("Self Illumination"));
	l->addColorSwatch(QStringLiteral("cpSelfIllumColor"), QStringLiteral("Self Illum"), QColor(0, 0, 0), attrs().left().across(3));
	l->addSpinner(QStringLiteral("spSelfIllumAmount"), QStringLiteral("Self Illum"), SSpinnerSpec::integer(0, 100, 0), attrs().left());
	l->addCheckBox(QStringLiteral("cbUseSelfIllumColor"), QStringLiteral("Use Color"), attrs().right());
	l->endGroup();
}

void buildNelMaterial(CRolloutLayout *l)
{
	const QStringList shaders = QStringList() << QStringLiteral("Normal (simple multitexture material)") << QStringLiteral("Not Implemented (do not use, bump material not implemented)") << QStringLiteral("UserColor (display user color on texture inverse alpha)") << QStringLiteral("LightMap (material used for lightmapping)") << QStringLiteral("Specular (material with specular reflection cubemap)") << QStringLiteral("Water (shiny water shader)") << QStringLiteral("Per pixel lighting, require one texmap applied") << QStringLiteral("Per pixel lighting, no specular, require one texmap applied");
	const QStringList factors = QStringList() << QStringLiteral("One") << QStringLiteral("Zero") << QStringLiteral("Source Alpha") << QStringLiteral("Inverse Source Alpha") << QStringLiteral("Source RGBA") << QStringLiteral("Inverse Source RGB") << QStringLiteral("Destination Alpha") << QStringLiteral("Inverse Destination Alpha") << QStringLiteral("Destination RGB") << QStringLiteral("Inverse Destination RGB");

	l->addDropDown(QStringLiteral("dlShaderType"), QStringLiteral("Shaders Type"), shaders);

	l->beginGroup(QStringLiteral("Light"));
	l->addCheckBox(QStringLiteral("cbUnlighted"), QStringLiteral("Unlighted"));
	l->addLabel(QStringLiteral("lLightMapChannel"), QStringLiteral("Lightmap Texture Channel"), attrs().left().across(2));
	l->addSpinner(QStringLiteral("ciLightMapChannel"), QString(), SSpinnerSpec::integer(0, 99, 0), attrs().left().width(50));
	l->addCheckBox(QStringLiteral("cbStainedGlassWindow"), QStringLiteral("Lightmap stained glass window"));
	l->addCheckBox(QStringLiteral("cbColorVertex"), QStringLiteral("Color Vertex"));
	l->endGroup();

	l->beginGroup(QStringLiteral("Alpha"));
	l->addCheckBox(QStringLiteral("cbAlphaBlend"), QStringLiteral("Alpha Blend"));
	l->addButton(QStringLiteral("btSetBlend"), QStringLiteral("Setup Blend"), attrs().left().across(3));
	l->addButton(QStringLiteral("btSetAdd"), QStringLiteral("Setup Additive"), attrs().left());
	l->addButton(QStringLiteral("btSetAlphaAdd"), QStringLiteral("Setup Alpha Additive"), attrs().left());
	l->addDropDown(QStringLiteral("dlBlendSrcFunc"), QStringLiteral("Blend Source"), factors, attrs().across(2));
	l->addDropDown(QStringLiteral("dlBlendDestFunc"), QStringLiteral("Blend Destination"), factors);
	l->addCheckBox(QStringLiteral("cbAlphaTest"), QStringLiteral("Alpha Test"));
	l->addCheckBox(QStringLiteral("cbAlphaVertex"), QStringLiteral("Alpha Vertex"), attrs().across(2));
	l->addSpinner(QStringLiteral("ciAlphaVertexChannel"), QStringLiteral("Alpha Vertex Channel"), SSpinnerSpec::integer(0, 99, 0), attrs().right());
	l->endGroup();

	l->beginGroup(QStringLiteral("Z buffer"));
	l->addLabel(QStringLiteral("cfZBiasLabel"), QStringLiteral("ZBias :"), attrs().left().across(2));
	l->addSpinner(QStringLiteral("cfZBias"), QString(), SSpinnerSpec::floating(-100, 100, 0, 0.001), attrs().left().width(70));
	l->addCheckBox(QStringLiteral("cbForceZWrite"), QStringLiteral("Force ZWrite"), attrs().across(2));
	l->addCheckBox(QStringLiteral("cbForceNoZWrite"), QStringLiteral("Force No ZWrite"));
	l->endGroup();

	l->beginGroup(QStringLiteral("Water"));
	l->addLabel(QStringLiteral("lbWaterPoolID"), QStringLiteral("Water pool ID"), attrs().left().across(2));
	l->addSpinner(QStringLiteral("ciWaterPoolID"), QString(), SSpinnerSpec::integer(0, 3, 1), attrs().left().width(70));
	l->addLabel(QStringLiteral("lbWaterHeightFactor"), QStringLiteral("Water height factor"), attrs().left().across(2));
	l->addSpinner(QStringLiteral("cfWaterHeightFactor"), QString(), SSpinnerSpec::integer(0, 1000, 1), attrs().left().width(70));

	l->addCheckBox(QStringLiteral("cbWaterUseSceneEnvMapAbove"), QStringLiteral("Use scene envmap above water"), attrs().across(2));
	l->addCheckBox(QStringLiteral("cbWaterUseSceneEnvMapUnder"), QStringLiteral("under water"), attrs().right());

	l->addLabel(QStringLiteral("cfBumpScaleLabel"), QStringLiteral("BumpMap Scale"), attrs().left().across(3));
	l->addSpinner(QStringLiteral("cfBumpUScale"), QStringLiteral("U"), SSpinnerSpec::floating(-10, 10, 0.01, 0.001), attrs().right().width(70));
	l->addSpinner(QStringLiteral("cfBumpVScale"), QStringLiteral("V"), SSpinnerSpec::floating(-10, 10, 0.01, 0.001), attrs().right().width(70));
	l->addLabel(QStringLiteral("cfBumpSpeedLabel"), QStringLiteral("BumpMap Speed"), attrs().left().across(3));
	l->addSpinner(QStringLiteral("cfBumpUSpeed"), QStringLiteral("U"), SSpinnerSpec::floating(-10, 10, 0.01, 0.001), attrs().right().width(70));
	l->addSpinner(QStringLiteral("cfBumpVSpeed"), QStringLiteral("V"), SSpinnerSpec::floating(-10, 10, 0.01, 0.001), attrs().right().width(70));

	l->addLabel(QStringLiteral("lbDisplaceMapScale"), QStringLiteral("DisplaceMap Scale"), attrs().left().across(3));
	l->addSpinner(QStringLiteral("cfDisplaceMapUScale"), QStringLiteral("U"), SSpinnerSpec::floating(-10, 10, 0.005, 0.001), attrs().right().width(70));
	l->addSpinner(QStringLiteral("cfDisplaceMapVScale"), QStringLiteral("V"), SSpinnerSpec::floating(-10, 10, 0.005, 0.001), attrs().right().width(70));
	l->addLabel(QStringLiteral("lbDisplaceMapSpeed"), QStringLiteral("DisplaceMap Speed"), attrs().left().across(3));
	l->addSpinner(QStringLiteral("cfDisplaceMapUSpeed"), QStringLiteral("U"), SSpinnerSpec::floating(-10, 10, 0.01, 0.001), attrs().right().width(70));
	l->addSpinner(QStringLiteral("cfDisplaceMapVSpeed"), QStringLiteral("V"), SSpinnerSpec::floating(-10, 10, 0.01, 0.001), attrs().right().width(70));

	l->addCheckBox(QStringLiteral("cbCalcWaterLightmap"), QStringLiteral("Compute water lightmap"), attrs().across(2));
	l->addCheckBox(QStringLiteral("cbEnableWaterSplash"), QStringLiteral("Enable water splash"));

	l->addCheckBox(QStringLiteral("cbWaterRealtimeReflection"), QStringLiteral("Realtime planar reflection"), attrs().across(2));
	l->addCheckBox(QStringLiteral("cbWaterEnvMapCalcReflectivity"), QStringLiteral("Calc reflectivity on envmap"));

	l->addLabel(QStringLiteral("lbWaterFresnel"), QStringLiteral("Reflectivity fresnel (bias/scale/power)"), attrs().left().across(4));
	l->addSpinner(QStringLiteral("cfWaterFresnelBias"), QString(), SSpinnerSpec::floating(0, 1, 0.15, 0.01), attrs().right().width(70));
	l->addSpinner(QStringLiteral("cfWaterFresnelScale"), QString(), SSpinnerSpec::floating(0, 2, 0.85, 0.01), attrs().right().width(70));
	l->addSpinner(QStringLiteral("cfWaterFresnelPower"), QString(), SSpinnerSpec::floating(0.1, 8, 2, 0.1), attrs().right().width(70));
	l->endGroup();

	l->beginGroup(QStringLiteral("Extended"));
	l->addDropDown(QStringLiteral("dlVertexProgram"), QStringLiteral("Vertex Program"), QStringList() << QStringLiteral("Disable"), attrs().across(2));
	l->addColorSwatch(QStringLiteral("cpUserColor"), QStringLiteral("User Color"), QColor(255, 0, 0), attrs().right().height(40));
	l->addCheckBox(QStringLiteral("cbExportTextureMatrix"), QStringLiteral("Export texture matrix"));
	l->endGroup();
}

void buildNelTextures(CRolloutLayout *l)
{
	l->beginGroup(QStringLiteral("Textures"));
	l->addLabel(QStringLiteral("lblNttA"), QStringLiteral("Texture format must be TGA or DDS for ingame usage."), attrs().right());
	l->addLabel(QStringLiteral("lblNttBl"), QStringLiteral("Enabled"), attrs().left().across(4));
	l->addLabel(QStringLiteral("lblNttBcA"), QString(), attrs().center());
	l->addLabel(QStringLiteral("lblNttBcB"), QStringLiteral("Texture    "), attrs().center());
	l->addLabel(QStringLiteral("lblNttBr"), QStringLiteral("EnvMap"), attrs().right());
	for (int slot = 1; slot <= 8; ++slot)
	{
		const QString n = QString::number(slot);
		l->addCheckBox(QStringLiteral("cbEnableSlot_") + n, QStringLiteral("Texture ") + n + QStringLiteral("...................."), attrs().width(110).left().across(3));
		CMapButton *button = l->addMapButton(QStringLiteral("mbTexture_") + n, attrs().width(160).left());
		button->setHint(QStringLiteral("Select the texture ") + n);
		l->addCheckBox(QStringLiteral("cbTexGen_") + n, QString(), attrs().right());
	}
	l->endGroup();

	l->beginGroup(QStringLiteral("Setup Stage"));
	l->addLabel(QStringLiteral("lblNtssA"), QStringLiteral("Automatic configuration of the texture slots with simple material."), attrs().right());
	l->addDropDown(QStringLiteral("dlShader"), QString(), QStringList() << QStringLiteral("Single Texture (RGBA1) (A1)") << QStringLiteral("Addition Two Textures (RGB1+RGB2) (A2)") << QStringLiteral("Multiply Two Textures (RGB1*RGB2) (A2)") << QStringLiteral("Blend Two Textures (RGB1*(1-A1)+RGB2*A1) (A2)") << QStringLiteral("Blend Texture (RGB1)(A2)") << QStringLiteral("Mix Two Textures (RGB1*0.5+RGB2*0.5) (A1*0.5+A2*0.5)"));
	l->addButton(QStringLiteral("btLoadShader"), QStringLiteral("Setup Texture Slots"), attrs().left());
	l->endGroup();
}

void buildNelSlot(CRolloutLayout *l, int slot)
{
	const QStringList operations = QStringList() << QStringLiteral("Arg0") << QStringLiteral("Arg0*Arg1") << QStringLiteral("Arg0+Arg1") << QStringLiteral("Arg0+Arg1-0.5") << QStringLiteral("Alpha Blend") << QStringLiteral("Arg0*Arg1+Arg2");
	const QStringList sources = QStringList() << QStringLiteral("Texture") << QStringLiteral("Previous") << QStringLiteral("Diffuse") << QStringLiteral("Constant");
	const QStringList sourcesWithTexture = QStringList() << sources << QStringLiteral("Texture");
	const QStringList later = QStringList() << QStringLiteral("Previous") << QStringLiteral("Diffuse") << QStringLiteral("Constant") << QStringLiteral("Texture");
	const QStringList operands = QStringList() << QStringLiteral("RGB") << QStringLiteral("Inv RGB") << QStringLiteral("Alpha") << QStringLiteral("Inv Alpha");
	const QStringList shaders = QStringList() << QStringLiteral("Disable") << QStringLiteral("TextureOff") << QStringLiteral("FetchTexture") << QStringLiteral("PassThrough") << QStringLiteral("CullFragment") << QStringLiteral("OffsetTexture") << QStringLiteral("OffsetTextureScale") << QStringLiteral("DependentARTexture") << QStringLiteral("DependentGBTexture") << QStringLiteral("DP3") << QStringLiteral("DP3Texture2D") << QStringLiteral("DP3CubeMap") << QStringLiteral("DP3ReflectCubeMap") << QStringLiteral("DP3ConstEyeReflectCubeMap") << QStringLiteral("DP3DiffuseCubeMap") << QStringLiteral("DP3DepthReplace");

	// the lists of Arg0 that have a fifth item "Texture" in the script: slot 1 alpha, slot 2 RGB, slot 3 alpha, slot 4 both
	const bool rgbFifth = slot == 2 || slot == 4;
	const bool alphaFifth = slot == 1 || slot == 3 || slot == 4;

	const struct
	{
		const char *Prefix;
		const char *Title;
		bool Fifth;
	} groups[2] = {
		{ "dlRgb", "RGB", rgbFifth },
		{ "dlAlpha", "Alpha", alphaFifth },
	};
	for (const auto &group : groups)
	{
		const QString p = QString::fromLatin1(group.Prefix);
		l->beginGroup(QString::fromLatin1(group.Title));
		l->addDropDown(p + QStringLiteral("Operation"), QStringLiteral("Operation"), operations, attrs().across(2));
		l->addDropDown(p + QStringLiteral("BlendSource"), QStringLiteral("Blend Source"), sources);
		l->addDropDown(p + QStringLiteral("Arg0"), QStringLiteral("Arg0"), group.Fifth ? sourcesWithTexture : sources, attrs().across(6));
		l->addDropDown(p + QStringLiteral("Arg0Operand"), QStringLiteral("Oper0"), operands);
		l->addDropDown(p + QStringLiteral("Arg1"), QStringLiteral("Arg1"), later);
		// slot 1 names the RGB one "Oper1 Operand" in the script
		l->addDropDown(p + QStringLiteral("Arg1Operand"), slot == 1 && p == QLatin1String("dlRgb") ? QStringLiteral("Oper1 Operand") : QStringLiteral("Oper1"), operands);
		l->addDropDown(p + QStringLiteral("Arg2"), QStringLiteral("Arg2"), later);
		l->addDropDown(p + QStringLiteral("Arg2Operand"), QStringLiteral("Oper2"), operands);
		l->endGroup();
	}

	l->beginGroup(QStringLiteral("Extended"));
	l->addDropDown(QStringLiteral("dlTextureShader"), QStringLiteral("Texture Shader"), shaders, attrs().width(100).across(2));
	l->addColorSwatch(QStringLiteral("cpConstant"), QStringLiteral("Constant Color"), QColor(255, 255, 255), attrs().right().height(40));
	l->addLabel(QStringLiteral("ldConstantAlpha"), QStringLiteral("Constant Alpha"), attrs().left().across(2));
	l->addSpinner(QStringLiteral("sdConstantAlpha"), QString(), SSpinnerSpec::integer(0, 255, 255), attrs().left().width(50));
	l->endGroup();
}

void buildRollout(const QString &title, CRolloutLayout *layout)
{
	if (title == QLatin1String("NeL Basic Parameters"))
		buildBasicParameters(layout);
	else if (title == QLatin1String("NeL Material"))
		buildNelMaterial(layout);
	else if (title == QLatin1String("NeL Textures"))
		buildNelTextures(layout);
	else if (title.startsWith(QLatin1String("NeL Slot ")))
		buildNelSlot(layout, title.mid(9).toInt());
}

QWidget *createPanel(const QString &title, double scale, CRolloutLayout **layout)
{
	QWidget *panel = new QWidget;
	// a display at this scale has its interface font that much larger
	QFont font = QApplication::font();
	font.setPointSizeF(font.pointSizeF() * scale);
	panel->setFont(font);
	CRolloutLayout *l = new CRolloutLayout(panel, scale);
	buildRollout(title, l);
	l->activate();
	panel->resize(l->sizeHint());
	l->activate();
	if (layout)
		*layout = l;
	return panel;
}

} // namespace NLMTLTEST
