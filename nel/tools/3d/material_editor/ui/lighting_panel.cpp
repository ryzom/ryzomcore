/**
 * \file lighting_panel.cpp
 * \brief The Lighting panel, the page of the Lights tab of the window, in rollouts as the Material and the Node page.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * \author Claude Opus 5.6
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

// before the NeL headers, which bring the X11 ones on Linux
#include <QApplication>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include "ui/lighting_panel.h"
#include "ui/info_split.h"
#include "ui/lighting_controller.h"
#include "ui/note_list.h"
#include "viewport/lightmap_preview.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/derived_palette.h"
#include "widgets/elided_controls.h"
#include "widgets/rollout.h"
#include "widgets/rollout_layout.h"
#include "widgets/severity_colours.h"
#include "widgets/spinner.h"
#include "widgets/wrap_rows_layout.h"
#include "widgets/wrapping_label.h"

#include <nel/misc/common.h>

#include <algorithm>
#include <cmath>

namespace {

/// The columns every set shares, so that the rows of all sets line up: the switch and name (and at the end of the column the
/// mark of the light that reaches lightmaps), the swatch, the row's menu; then the role and two fields with their captions, the
/// azimuth and the elevation (a light of the file has its details over them). In rollouts as wide as all of them a light is one
/// line. In narrower ones every light is two lines, the columns from the role on under the first ones
/// (NLMTLUI::CWrapRowsLayout): the name and the role give up width before anything is cut off, so the panel never needs to scroll
/// sideways.
enum TColumn
{
	ColumnName = 0,
	ColumnSwatch,
	ColumnMenu,
	/// The first column of the second line of a wrapped row.
	ColumnRole,
	ColumnCaption1,
	ColumnField1,
	ColumnCaption2,
	ColumnField2,
	ColumnCount
};
/// Where the second line of a light starts: under its name, past its check box, or nearer the edge where the role would be cut.
const int s_Indent = 18;
const int s_IndentShrunk = 6;
const int s_NameWidth = 150;
const int s_SwatchWidth = 30;
const int s_AmbientWidth = 40;
const int s_MenuWidth = 16;
const int s_SpinnerWidth = 48;
/// What the name and the role may shrink to in a wrapped row.
const int s_NameShrunk = 60;
const int s_RoleShrunk = 46;
/// The room around the controls of a rollout, between them, and between the two lines of a light: as in the rollouts of the pages
/// (NLMTLUI::CRolloutLayout::SMetrics).
const int s_Margin = 4;
const int s_Spacing = 4;
const int s_LineSpacing = 2;
/// The most a rollout of a page is wider than the legacy one: a wider tab keeps them at the left.
const double s_MostWidth = 1.4;
/// The least heights of the rollouts and of the section in a low window: those of the pages, which have the whole height of the
/// window, would make it higher.
const int s_RolloutsLeast = 48;
const int s_InfoLeast = 40;
const char *s_ColourNames[3] = { "Diffuse", "Ambient", "Specular" };
const char *s_LightmapsTip = "On: LightMap materials show their lightmaps, calculated in the background from the lightmap lights of the file "
                             "and the Scene lights that are on; lightmapped surfaces take only the camera light besides, as in the game. Off: "
                             "LightMap materials are drawn as Normal materials lit by every light that is on.";

QColor toQColor(const NLMISC::CRGBA &colour)
{
	return QColor(colour.R, colour.G, colour.B);
}

NLMISC::CRGBA toRgba(const QColor &colour)
{
	return NLMISC::CRGBA((uint8)colour.red(), (uint8)colour.green(), (uint8)colour.blue());
}

QString fromStd(const std::string &text)
{
	return QString::fromUtf8(text.c_str());
}

/// The text of a label dimmed as secondary text is on the pages, or in the colour of a warning, each of the theme in force.
void setAttention(QLabel *label, bool attention)
{
	const QPalette::ColorRole role = attention ? QPalette::WindowText : QPalette::PlaceholderText;
	if (label->foregroundRole() == role)
		return;
	label->setForegroundRole(role);
	if (attention)
		NLMTLUI::setDerivedPalette(label,
		    [](const QPalette &inherited, QPalette &own) { own.setColor(QPalette::WindowText, NLMTLUI::severityColour(inherited, NLMTLUI::TSeverity::Warning)); });
	else
		NLMTLUI::setDerivedPalette(label, NLMTLUI::TDerivePalette());
}

/// What a light of the file is, in a few words: "point 2-6 m", "spot 0-10 m 45 degrees" (with an en
/// dash and a degree sign).
QString fileDetails(const SLight &light)
{
	QString text = QString::fromLatin1(lightKindName(light.Kind));
	if (!light.Decoded)
		return text;
	if (light.Kind != LightDirectional && light.AttenuationEnd > 0.f)
		text += QString(" %1%2%3 m").arg(light.AttenuationBegin, 0, 'g', 3).arg(QChar(0x2013)).arg(light.AttenuationEnd, 0, 'g', 3);
	if (light.Kind == LightSpot)
		text += QString(" %1%2").arg(std::round(light.SpotAngleEnd * 2.f * 180.f / (float)NLMISC::Pi)).arg(QChar(0x00b0));
	return text;
}

/// The explanation of a role, for the tooltips.
QString roleText(TLightRole role)
{
	switch (role)
	{
	case RoleSun:
		return "It is the scene's sun: the one directional light, which lights every model.";
	case RoleFarPoint:
		return QString("Another light is the sun, which a scene has only once: this one is drawn as a point light %1 scene radii away along its "
		               "direction, and counts against the lights per model.")
		    .arg(FarDistance);
	case RolePoint:
		return "A point light: it lights the models whose pivot it reaches, up to the lights per model.";
	case RoleSpot:
		return "A spot light: it lights the models whose pivot it reaches, up to the lights per model.";
	case RoleAmbientPoint:
		return "An ambient-only point light: its color is added to the ambient of the models whose pivot it reaches.";
	case RoleAmbient:
		return "An ambient light without position: its color is added to the ambient of the sun.";
	case RoleLightmapOnly:
		return "The game lights nothing with it dynamically: it takes part in lightmaps only.";
	case RoleUndecoded:
		return "The lighting of the view does not read this light, and lights nothing with it.";
	default:
		return "Off.";
	}
}

bool pointModelRole(TLightRole role)
{
	return role == RoleFarPoint || role == RolePoint || role == RoleSpot || role == RoleAmbientPoint;
}

/// A label of one line that cuts its text with an ellipsis where it is narrower than the text (a role, the details of a
/// light of the file, in a column that gave up width).
class CCutLabel : public QLabel
{
public:
	explicit CCutLabel(const QString &text = QString(), QWidget *parent = nullptr)
	    : QLabel(text, parent)
	{
	}

	QSize minimumSizeHint() const override
	{
		return QSize(fontMetrics().horizontalAdvance(QStringLiteral("a...")), QLabel::minimumSizeHint().height());
	}

protected:
	void paintEvent(QPaintEvent *event) override
	{
		Q_UNUSED(event);
		QPainter painter(this);
		const QRect area = contentsRect();
		style()->drawItemText(&painter, area, (int)alignment() | Qt::TextSingleLine, palette(), isEnabled(), fontMetrics().elidedText(text(), Qt::ElideRight, area.width()),
		    foregroundRole());
	}
};

/// A drop-down that is as wide as its row leaves it and cuts the text of its item where it is narrower.
QComboBox *shrinkingCombo()
{
	QComboBox *combo = new NLMTLUI::CElidedComboBox();
	combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	combo->setMinimumContentsLength(3);
	combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	NLMTLUI::leaveWheelToPanel(combo);
	return combo;
}

/// The caption of a field, at its left.
QLabel *caption(const QString &text, const QWidget *field)
{
	QLabel *label = new QLabel(text);
	label->setToolTip(field->toolTip());
	return label;
}

QString lightsWord(int count)
{
	return QString("%1 light%2").arg(count).arg(count == 1 ? "" : "s");
}

} // namespace

// ---------------------------------------------------------------------------------------------
// CLightSetCheckBox

CLightSetCheckBox::CLightSetCheckBox(const QString &text, QWidget *parent)
    : QCheckBox(text, parent)
{
	setTristate(true);
}

void CLightSetCheckBox::nextCheckState()
{
	setCheckState(checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
}

// ---------------------------------------------------------------------------------------------
// CLightingPanel

CLightingPanel::CLightingPanel(CLightingController *controller, NLMTLUI::IRolloutStateStore *store, QWidget *colourParent, QWidget *parent)
    : QWidget(parent)
    , m_Controller(controller)
    , m_ColourParent(colourParent)
{
	setObjectName("lightingPanel");
	m_RowHeight = qMax(16, fontMetrics().height() + 1);
	m_RoleWidth = qMax(fontMetrics().horizontalAdvance("lightmap only"), fontMetrics().horizontalAdvance("out of reach")) + 4;
	m_CaptionWidth[0] = qMax(fontMetrics().horizontalAdvance("Az"), fontMetrics().horizontalAdvance("m")) + 1;
	m_CaptionWidth[1] = qMax(fontMetrics().horizontalAdvance("El"), fontMetrics().horizontalAdvance(QChar(0x2013))) + 1;
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(4);

	m_Stack = new NLMTLUI::CRolloutStack(this);
	m_Stack->setObjectName("lightsScroll");
	m_Stack->setName("lights");
	m_Stack->setStateStore(store);
	m_Stack->setFillWidth(true);
	m_Split = new CInfoSplit("lights", "Notes", m_Stack, this);
	m_Split->setLeastHeights(s_RolloutsLeast, s_InfoLeast);
	layout->addWidget(m_Split, 1);

	const struct
	{
		TRollout Id;
		const char *Title;
		QWidget *Content;
	} rollouts[] = {
		{ RolloutLighting, "Lighting", makeLightingRollout() },
		{ RolloutLightmaps, "Lightmaps", makeLightmapsRollout() },
		{ RolloutViewLights, "View Lights", makeSetRollout(LightSetView) },
		{ RolloutSceneLights, "Scene Lights", makeSetRollout(LightSetScene) },
		{ RolloutFileLights, "File Lights", makeSetRollout(LightSetFile) },
		// (last: it comes and goes with the calculation of the lightmaps, and moves nothing there)
		{ RolloutLayers, "Lightmap Layers", new QWidget() },
	};
	for (const auto &entry : rollouts)
	{
		m_Rollouts[entry.Id] = m_Stack->addRollout(entry.Title, entry.Content, true);
		m_Rollouts[entry.Id]->setObjectName(QString("lightsRollout:%1").arg((int)entry.Id));
	}
	QWidget *layers = m_Rollouts[RolloutLayers]->content();
	layers->setObjectName("lightingLayers");
	m_LayersGrid = makeTable(layers);
	m_Rollouts[RolloutLayers]->hide();

	// the section: what is wrong, and then what else there is to know of the lights
	QVBoxLayout *info = m_Split->infoLayout();
	m_Notes = new CNoteList("lightingLightmapStatus", this);
	info->addWidget(m_Notes);
	m_Summary = new NLMTLUI::CWrappingLabel();
	m_Summary->setObjectName("lightingSummary");
	m_Summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_Summary->setForegroundRole(QPalette::PlaceholderText);
	info->addWidget(m_Summary);
	info->addStretch(1);

	// never narrower than the lights on two lines each with the scroll bar beside the rollouts, whatever they show
	layout->addStrut(m_Stack->widthForContent(m_LayersGrid->wrappedWidth() + 2 * s_Margin) + 2 * m_Split->frameWidth());

	connect(m_Controller, &CLightingController::lightingChanged, this, &CLightingPanel::refresh);
	connect(m_Controller, &CLightingController::fileLightsChanged, this, &CLightingPanel::rebuildFileRows);
	connect(m_Controller, &CLightingController::lightmapsChanged, this, &CLightingPanel::refreshLightmaps);
	m_Refresh.setInterval(300);
	connect(&m_Refresh, &QTimer::timeout, this, &CLightingPanel::updateSummary);
	m_Stack->viewport()->installEventFilter(this);

	rebuildFileRows();
}

CLightingPanel::~CLightingPanel()
{
}

template <class T>
T *CLightingPanel::placed(T *control) const
{
	control->setCursor(Qt::ArrowCursor);
	control->setFixedHeight(m_RowHeight);
	return control;
}

QWidget *CLightingPanel::makeLightingRollout()
{
	QWidget *content = new QWidget();
	QVBoxLayout *layout = new QVBoxLayout(content);
	layout->setContentsMargins(s_Margin, s_Margin, s_Margin, s_Margin);
	layout->setSpacing(s_Spacing);
	const int comboHeight = qMax(21, fontMetrics().height() + 6);

	// preset and reset
	QHBoxLayout *top = new QHBoxLayout();
	top->setSpacing(s_Spacing);
	// (as wide as the row leaves it: its item is cut where it is narrower, and its tooltip starts with the item)
	m_Preset = placed(shrinkingCombo());
	m_Preset->setFixedHeight(comboHeight);
	m_Preset->setObjectName("lightingPreset");
	for (int i = 0; i < LightingPresetCount; ++i)
		m_Preset->addItem(lightingPresetLabel((TLightingPreset)i), QString::fromLatin1(lightingPresetName((TLightingPreset)i)));
	m_Preset->addItem("Custom");
	if (QStandardItemModel *items = qobject_cast<QStandardItemModel *>(m_Preset->model()))
		items->item(LightingPresetCount)->setEnabled(false);
	m_PresetTip = "Sets the switches and the colors of the built-in lights and the ambient together; their places and the lights of the "
	              "file stay. Day, Dusk and Night are the sun of the game's continents.";
	m_Preset->setToolTip(m_PresetTip);
	QLabel *presetLabel = caption("Preset", m_Preset);
	presetLabel->setBuddy(m_Preset);
	top->addWidget(presetLabel);
	top->addWidget(m_Preset, 1);
	m_Reset = placed(new QPushButton("Reset"));
	m_Reset->setFixedSize(fontMetrics().horizontalAdvance(m_Reset->text()) + 16, comboHeight);
	m_Reset->setObjectName("lightingReset");
	m_Reset->setToolTip("Reset Lighting: the built-in lights in their places with Neutral Studio, the ambient, 3 lights per model; the lights of the "
	                    "file switched on");
	top->addWidget(m_Reset);
	layout->addLayout(top);

	// ambient and the per-model limit: side by side, or the limit under the ambient in rollouts too narrow for both
	m_Globals = new NLMTLUI::CWrapRowsLayout();
	m_Globals->setColumns(4, 2);
	m_Globals->setSpacings(s_Spacing, s_Spacing, s_Spacing);
	m_Ambient = placed(new NLMTLUI::CColorSwatch());
	m_Ambient->setObjectName("lightingAmbient");
	m_Ambient->setLabel("Ambient Light");
	m_Ambient->setOpensSelectorOnClick(false);
	m_Ambient->setToolTip("The ambient of the scene: added to the sun's ambient, which NeL gives every model; it stays when every light is off");
	m_PerModel = placed(new NLMTLUI::CSpinner());
	m_PerModel->setObjectName("lightingPerModel");
	m_PerModel->setKind(NLMTLUI::CSpinner::Integer);
	m_PerModel->setRange(1, SLighting::MostLightsPerModel);
	m_PerModel->setSingleStep(1);
	m_PerModel->setToolTip(QString("The most point lights one model takes (the game uses %1, the engine allows %2). The "
	                               "light of the others that reach it is merged into its ambient.")
	        .arg(SLighting::GameLightsPerModel)
	        .arg(SLighting::MostLightsPerModel));
	QLabel *ambientLabel = placed(caption("Ambient", m_Ambient));
	QLabel *perModelLabel = placed(caption("Lights per model", m_PerModel));
	m_Globals->addWidget(ambientLabel, 0, 0);
	m_Globals->addWidget(m_Ambient, 0, 1);
	m_Globals->addWidget(perModelLabel, 0, 2);
	m_Globals->addWidget(m_PerModel, 0, 3);
	m_Globals->setColumnWidth(0, ambientLabel->sizeHint().width());
	m_Globals->setColumnWidth(1, s_AmbientWidth, s_SwatchWidth);
	m_Globals->setColumnWidth(2, perModelLabel->sizeHint().width(), perModelLabel->sizeHint().width());
	m_Globals->setColumnWidth(3, s_SpinnerWidth);
	layout->addLayout(m_Globals);

	connect(m_Preset, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
		if (index >= 0 && index < LightingPresetCount)
			m_Controller->applyPreset((TLightingPreset)index);
		else
			refresh();
	});
	connect(m_Reset, &QAbstractButton::clicked, m_Controller, &CLightingController::reset);
	connect(m_Ambient, &NLMTLUI::CColorSwatch::clicked, this, [this]() { NLMTLUI::CColorSelectorDialog::shared(m_ColourParent ? m_ColourParent.data() : window())->edit(m_Ambient); });
	connect(m_Ambient, &NLMTLUI::CColorSwatch::valueChanging, this, [this](const QColor &colour) { m_Controller->setAmbient(toRgba(colour)); });
	connect(m_Ambient, &NLMTLUI::CColorSwatch::valueEdited, this, [this](const QColor &colour) { m_Controller->setAmbient(toRgba(colour)); });
	connect(m_PerModel, &NLMTLUI::CSpinner::valueChanging, this, [this](double value) { m_Controller->setLightsPerModel((uint)std::lround(value)); });
	connect(m_PerModel, &NLMTLUI::CSpinner::valueEdited, this, [this](double value) { m_Controller->setLightsPerModel((uint)std::lround(value)); });
	return content;
}

QWidget *CLightingPanel::makeLightmapsRollout()
{
	// the lightmap preview: the switch and the settings of the calculation (a view setting, kept for the next start); what it does
	// now is the remark of the rollout, what is wrong with it in the section
	QWidget *content = new QWidget();
	QHBoxLayout *layout = new QHBoxLayout(content);
	layout->setContentsMargins(s_Margin, s_Margin, s_Margin, s_Margin);
	layout->setSpacing(s_Spacing);
	m_Lightmaps = placed(new QCheckBox("Lightmaps"));
	m_Lightmaps->setObjectName("lightingLightmaps");
	m_Lightmaps->setToolTip(s_LightmapsTip);
	layout->addWidget(m_Lightmaps);
	m_LightmapSettings = placed(shrinkingCombo());
	m_LightmapSettings->setFixedHeight(qMax(21, fontMetrics().height() + 6));
	m_LightmapSettings->setObjectName("lightingLightmapSettings");
	for (int i = 0; i < LightmapSettingsCount; ++i)
	{
		m_LightmapSettings->addItem(lightmapSettingsLabel((TLightmapSettings)i), QString::fromLatin1(lightmapSettingsName((TLightmapSettings)i)));
		m_LightmapSettings->setItemData(i, QString::fromLatin1(lightmapSettingsTip((TLightmapSettings)i)), Qt::ToolTipRole);
	}
	m_LightmapSettingsTip = QString("The settings the lightmaps are calculated with.\n\n%1\n\n%2")
	                            .arg(QString::fromLatin1(lightmapSettingsTip(LightmapSettingsProject)), QString::fromLatin1(lightmapSettingsTip(LightmapSettingsFast)));
	m_LightmapSettings->setToolTip(m_LightmapSettingsTip);
	layout->addWidget(m_LightmapSettings, 1);
	connect(m_Lightmaps, &QCheckBox::clicked, this, [this](bool checked) { m_Controller->setLightmaps(checked); });
	connect(m_LightmapSettings, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
		if (index >= 0 && index < LightmapSettingsCount)
			m_Controller->setLightmapSettings((TLightmapSettings)index);
	});
	return content;
}

QWidget *CLightingPanel::makeSetRollout(TLightSet set)
{
	QWidget *content = new QWidget();
	SSet &entry = m_Sets[set];
	entry.Grid = makeTable(content);
	entry.Check = placed(new CLightSetCheckBox("All"));
	entry.Check->setObjectName(QString("lightSet_%1").arg(lightSetName(set)));
	const char *tips[LightSetCount] = {
		"Every light of the view: attached to the camera, they keep their side of the scene when the view turns",
		"Every light of the scene: fixed in the world around it, the sun, a fill and a back light",
		"Every light stored in the file, used as the game uses them; they are switched on whenever a scene opens",
	};
	entry.Check->setToolTip(tips[set]);
	// as wide as its text: a check box takes clicks on its box and its text
	entry.Grid->addWidget(entry.Check, 0, ColumnName, 1, Qt::AlignLeft);
	if (set == LightSetFile)
	{
		content->setObjectName("lightingFileLights");
		m_FileMessage = placed(new CCutLabel());
		m_FileMessage->setObjectName("lightingFileMessage");
		m_FileMessage->setForegroundRole(QPalette::PlaceholderText);
	}
	else
	{
		const std::vector<const SLight *> lights = m_Controller->lighting().lightsOf(set);
		for (size_t i = 0; i < lights.size(); ++i)
			m_Rows.push_back(makeRow(*lights[i], entry.Grid, (int)i + 1));
	}
	connect(entry.Check, &QCheckBox::clicked, this, [this, set]() { m_Controller->setSetEnabled(set, m_Sets[set].Check->checkState() == Qt::Checked); });
	return content;
}

NLMTLUI::CWrapRowsLayout *CLightingPanel::makeTable(QWidget *content) const
{
	NLMTLUI::CWrapRowsLayout *table = new NLMTLUI::CWrapRowsLayout(content);
	table->setContentsMargins(s_Margin, s_Margin, s_Margin, s_Margin);
	table->setColumns(ColumnCount, ColumnRole);
	table->setSpacings(s_Spacing, s_Spacing, s_LineSpacing);
	table->setSecondLineIndent(s_IndentShrunk);
	const int widths[ColumnCount] = { s_NameWidth, s_SwatchWidth, s_MenuWidth, m_RoleWidth, m_CaptionWidth[0], s_SpinnerWidth, m_CaptionWidth[1], s_SpinnerWidth };
	for (int c = 0; c < ColumnCount; ++c)
		table->setColumnWidth(c, widths[c], c == ColumnName ? s_NameShrunk : (c == ColumnRole ? s_RoleShrunk : -1));
	return table;
}

std::vector<NLMTLUI::CWrapRowsLayout *> CLightingPanel::tables() const
{
	return { m_Sets[LightSetView].Grid, m_Sets[LightSetScene].Grid, m_Sets[LightSetFile].Grid, m_LayersGrid };
}

void CLightingPanel::rebuildFileRows()
{
	// the rows of the previous model go
	std::vector<SRow> kept;
	for (const SRow &entry : m_Rows)
	{
		if (entry.Id.compare(0, 5, "file.") != 0)
			kept.push_back(entry);
	}
	m_Rows.swap(kept);
	SSet &file = m_Sets[LightSetFile];
	for (int i = file.Grid->count() - 1; i >= 0; --i)
	{
		QWidget *widget = file.Grid->itemAt(i)->widget();
		if (widget != file.Check && widget != m_FileMessage)
		{
			delete file.Grid->takeAt(i);
			delete widget;
		}
	}
	if (!m_FileMessage->parentWidget())
		file.Grid->addWidget(m_FileMessage, 0, ColumnName, ColumnCount);
	const std::vector<const SLight *> lights = m_Controller->lighting().lightsOf(LightSetFile);
	for (size_t i = 0; i < lights.size(); ++i)
		m_Rows.push_back(makeRow(*lights[i], file.Grid, (int)i + 1));
	// in the place of the lights, why there are none: nothing to switch then
	file.Check->setVisible(!lights.empty());
	m_FileMessage->setVisible(lights.empty());
	m_FileMessage->setText(m_Controller->fileLabel());
	m_FileMessage->setToolTip(m_Controller->fileMessage());
	file.Check->setToolTip(QString("Every light stored in the file, used as the game uses them; they are switched on whenever a scene opens%1")
	        .arg(m_Controller->fileLimits().isEmpty() ? QString() : ".\n\n" + m_Controller->fileLimits()));
	reflow();
	refresh();
}

CLightingPanel::SRow CLightingPanel::makeRow(const SLight &light, NLMTLUI::CWrapRowsLayout *grid, int line)
{
	SRow entry;
	entry.Id = light.Id;
	const QString id = fromStd(light.Id);
	const QString name = fromStd(light.Name);
	const std::string lightId = light.Id;

	// a name longer than its column is cut in its middle (names of a file often differ at their end); the tooltip has it
	// whole. An ampersand of a name is no mnemonic
	QString text = name;
	text.replace('&', "&&");
	NLMTLUI::CElidedCheckBox *check = new NLMTLUI::CElidedCheckBox(text);
	check->setElideMode(Qt::ElideMiddle);
	entry.Check = placed(check);
	entry.Check->setObjectName("light_" + id);
	entry.Check->setEnabled(light.Decoded);
	// as wide as its text, and no wider than its column: a check box takes clicks on its box and its text
	grid->addWidget(entry.Check, line, ColumnName, 1, Qt::AlignLeft);
	connect(entry.Check, &QCheckBox::clicked, this, [this, lightId](bool checked) { m_Controller->setLightEnabled(lightId, checked); });
	// the one light that reaches lightmapped surfaces in the engine: a small marker at the end of the column of its name
	if (light.InfluencesLightmaps)
	{
		entry.Lightmaps = placed(new QLabel("LM"));
		entry.Lightmaps->setObjectName("light_" + id + "_lightmaps");
		QFont small = entry.Lightmaps->font();
		if (small.pointSizeF() > 0.0)
			small.setPointSizeF(small.pointSizeF() * 0.8);
		else
			small.setPixelSize(qMax(8, small.pixelSize() * 4 / 5));
		small.setBold(true);
		entry.Lightmaps->setFont(small);
		const std::string note = lightmapLightNote(light);
		entry.Lightmaps->setToolTip(QString::fromLatin1(lightmapLightRule()) + (note.empty() ? QString() : "\n\n" + QString::fromStdString(note)));
		entry.Lightmaps->setForegroundRole(QPalette::PlaceholderText);
		grid->addWidget(entry.Lightmaps, line, ColumnName, 1, Qt::AlignRight);
	}

	// the swatch of the row shows the colour the light lights with: the ambient one of an ambient light
	const int shown = light.Kind == LightAmbient ? 1 : 0;
	for (int which = 0; which < 3; ++which)
	{
		NLMTLUI::CColorSwatch *swatch = new NLMTLUI::CColorSwatch(which == shown ? nullptr : entry.Check);
		swatch->setObjectName(QString("light_%1_%2").arg(id, QString::fromLatin1(s_ColourNames[which]).toLower()));
		swatch->setLabel(QString("%1 %2 %3").arg(lightSetLabel(light.Set), name, QString::fromLatin1(s_ColourNames[which])));
		swatch->setOpensSelectorOnClick(false);
		swatch->setEnabled(light.Decoded);
		entry.Swatches[which] = swatch;
		connect(swatch, &NLMTLUI::CColorSwatch::valueChanging, this, [this, lightId, which](const QColor &colour) { onColour(lightId, which, colour); });
		connect(swatch, &NLMTLUI::CColorSwatch::valueEdited, this, [this, lightId, which](const QColor &colour) { onColour(lightId, which, colour); });
		if (which == shown)
		{
			placed(swatch)->setFixedWidth(s_SwatchWidth);
			swatch->setToolTip(which == 0 ? "Diffuse color (the row's menu has the ambient and the specular ones)"
			                              : "Ambient color: an ambient light lights with it (the row's menu has the others)");
			connect(swatch, &NLMTLUI::CColorSwatch::clicked, this, [this, lightId, which]() { editColour(lightId, which); });
			grid->addWidget(swatch, line, ColumnSwatch);
		}
		else
		{
			// opened from the row's menu only
			swatch->hide();
		}
	}

	entry.Menu = placed(new QToolButton());
	entry.Menu->setObjectName("light_" + id + "_menu");
	entry.Menu->setAutoRaise(true);
	entry.Menu->setArrowType(Qt::DownArrow);
	entry.Menu->setPopupMode(QToolButton::InstantPopup);
	entry.Menu->setFixedWidth(s_MenuWidth);
	entry.Menu->setEnabled(light.Decoded);
	QMenu *menu = new QMenu(entry.Menu);
	for (int which = 0; which < 3; ++which)
	{
		QAction *action = menu->addAction(QString("%1 Color...").arg(QString::fromLatin1(s_ColourNames[which])));
		connect(action, &QAction::triggered, this, [this, lightId, which]() { editColour(lightId, which); });
	}
	if (light.builtin())
	{
		menu->addSeparator();
		QAction *reset = menu->addAction("Reset This Light");
		connect(reset, &QAction::triggered, this, [this, lightId]() {
			SLight defaults;
			const SLight *current = m_Controller->lighting().find(lightId);
			if (current && builtinLight(lightId, defaults))
			{
				defaults.Enabled = current->Enabled;
				m_Controller->updateLight(defaults);
			}
		});
	}
	entry.Menu->setMenu(menu);
	grid->addWidget(entry.Menu, line, ColumnMenu);

	// (cut where its column gave up width in a wrapped row: the tooltip says the role in words)
	entry.Role = placed(new CCutLabel());
	entry.Role->setForegroundRole(QPalette::PlaceholderText);
	entry.Role->setObjectName("light_" + id + "_role");
	grid->addWidget(entry.Role, line, ColumnRole);

	const auto field = [this, grid, line, &id](const char *name, int column, const QString &text, NLMTLUI::CSpinner::TKind kind, double least, double most, double step, const QString &tip) {
		NLMTLUI::CSpinner *spinner = placed(new NLMTLUI::CSpinner());
		spinner->setObjectName(QString("light_%1_%2").arg(id, QString::fromLatin1(name)));
		spinner->setKind(kind);
		spinner->setRange(least, most);
		spinner->setSingleStep(step);
		spinner->setToolTip(tip);
		grid->addWidget(placed(caption(text, spinner)), line, column - 1);
		grid->addWidget(spinner, line, column);
		return spinner;
	};
	if (light.AtCamera)
	{
		// at the camera: no direction, the radii of its attenuation instead, from and to in metres
		entry.Radius[0] = field("radius_begin", ColumnField1, "m", NLMTLUI::CSpinner::Float, 0.0, MaxCameraLightRadius, 0.5,
		    "Attenuation begin: full light up to this distance from the camera, in metres (the player's light in the game: 12)");
		entry.Radius[1] = field("radius_end", ColumnField2, QChar(0x2013), NLMTLUI::CSpinner::Float, 0.0, MaxCameraLightRadius, 0.5,
		    "Attenuation end: the light reaches no farther, in metres (the player's light in the game: 20)");
		for (int which = 0; which < 2; ++which)
		{
			const bool end = which == 1;
			connect(entry.Radius[which], &NLMTLUI::CSpinner::valueChanging, this, [this, lightId, end](double value) { onRadius(lightId, end, value); });
			connect(entry.Radius[which], &NLMTLUI::CSpinner::valueEdited, this, [this, lightId, end](double value) { onRadius(lightId, end, value); });
		}
	}
	else if (light.builtin())
	{
		entry.Azimuth = field("azimuth", ColumnField1, "Az", NLMTLUI::CSpinner::Integer, -360, 360, 1,
		    light.Set == LightSetView ? "Azimuth: degrees from behind the camera toward its left" : "Azimuth: degrees from +X toward +Y");
		entry.Elevation = field("elevation", ColumnField2, "El", NLMTLUI::CSpinner::Integer, -90, 90, 1,
		    light.Set == LightSetView ? "Elevation: degrees above the view direction" : "Elevation: degrees above the horizontal plane");
		for (int which = 0; which < 2; ++which)
		{
			NLMTLUI::CSpinner *spinner = which == 0 ? entry.Azimuth : entry.Elevation;
			const bool azimuth = which == 0;
			connect(spinner, &NLMTLUI::CSpinner::valueChanging, this, [this, lightId, azimuth](double value) { onDirection(lightId, azimuth, value); });
			connect(spinner, &NLMTLUI::CSpinner::valueEdited, this, [this, lightId, azimuth](double value) { onDirection(lightId, azimuth, value); });
		}
	}
	else
	{
		entry.Details = placed(new CCutLabel(fileDetails(light)));
		entry.Details->setObjectName("light_" + id + "_details");
		entry.Details->setToolTip(fileDetails(light));
		entry.Details->setForegroundRole(QPalette::PlaceholderText);
		// over the columns of the direction, cut where it is longer
		grid->addWidget(entry.Details, line, ColumnCaption1, ColumnCount - ColumnCaption1);
	}
	return entry;
}

const CLightingPanel::SRow *CLightingPanel::row(const std::string &id) const
{
	for (const SRow &entry : m_Rows)
	{
		if (entry.Id == id)
			return &entry;
	}
	return nullptr;
}

QCheckBox *CLightingPanel::lightCheck(const std::string &id) const
{
	const SRow *entry = row(id);
	return entry ? entry->Check : nullptr;
}

NLMTLUI::CColorSwatch *CLightingPanel::lightSwatch(const std::string &id, int which) const
{
	const SRow *entry = row(id);
	return entry && which >= 0 && which < 3 ? entry->Swatches[which] : nullptr;
}

QToolButton *CLightingPanel::lightMenuButton(const std::string &id) const
{
	const SRow *entry = row(id);
	return entry ? entry->Menu : nullptr;
}

QLabel *CLightingPanel::roleLabel(const std::string &id) const
{
	const SRow *entry = row(id);
	return entry ? entry->Role : nullptr;
}

QLabel *CLightingPanel::lightmapMarker(const std::string &id) const
{
	const SRow *entry = row(id);
	return entry ? entry->Lightmaps : nullptr;
}

NLMTLUI::CSpinner *CLightingPanel::azimuthSpinner(const std::string &id) const
{
	const SRow *entry = row(id);
	return entry ? entry->Azimuth : nullptr;
}

NLMTLUI::CSpinner *CLightingPanel::elevationSpinner(const std::string &id) const
{
	const SRow *entry = row(id);
	return entry ? entry->Elevation : nullptr;
}

NLMTLUI::CSpinner *CLightingPanel::radiusSpinner(const std::string &id, bool end) const
{
	const SRow *entry = row(id);
	return entry ? entry->Radius[end ? 1 : 0] : nullptr;
}

void CLightingPanel::editColour(const std::string &id, int which)
{
	NLMTLUI::CColorSwatch *swatch = lightSwatch(id, which);
	if (swatch && swatch->isEnabled())
		NLMTLUI::CColorSelectorDialog::shared(m_ColourParent ? m_ColourParent.data() : window())->edit(swatch);
}

void CLightingPanel::onColour(const std::string &id, int which, const QColor &colour)
{
	if (m_Refreshing)
		return;
	const SLight *current = m_Controller->lighting().find(id);
	if (!current)
		return;
	SLight light = *current;
	NLMISC::CRGBA *target = which == 0 ? &light.Diffuse : (which == 1 ? &light.Ambient : &light.Specular);
	*target = toRgba(colour);
	m_Controller->updateLight(light);
}

void CLightingPanel::onDirection(const std::string &id, bool azimuth, double value)
{
	if (m_Refreshing)
		return;
	const SLight *current = m_Controller->lighting().find(id);
	if (!current)
		return;
	// the other angle keeps its value (the endpoint and the settings take fractions of degrees)
	SLight light = *current;
	(azimuth ? light.Azimuth : light.Elevation) = (float)value;
	m_Controller->updateLight(light);
}

void CLightingPanel::onRadius(const std::string &id, bool end, double value)
{
	if (m_Refreshing)
		return;
	const SLight *current = m_Controller->lighting().find(id);
	if (!current)
		return;
	// the other radius follows when the two would cross
	SLight light = *current;
	if (end)
	{
		light.AttenuationEnd = (float)value;
		light.AttenuationBegin = std::min(light.AttenuationBegin, light.AttenuationEnd);
	}
	else
	{
		light.AttenuationBegin = (float)value;
		light.AttenuationEnd = std::max(light.AttenuationBegin, light.AttenuationEnd);
	}
	m_Controller->updateLight(light);
}

void CLightingPanel::refresh()
{
	m_Refreshing = true;
	const SLighting &lighting = m_Controller->lighting();
	const int preset = m_Controller->preset();
	m_Preset->setCurrentIndex(preset >= 0 ? preset : LightingPresetCount);
	// (the item may be cut in a narrow panel: the tooltip starts with it)
	m_Preset->setToolTip(QString("%1\n\n%2").arg(m_Preset->currentText(), m_PresetTip));
	m_Ambient->setColor(toQColor(lighting.Ambient));
	m_PerModel->setValue(lighting.LightsPerModel);
	for (int s = 0; s < LightSetCount; ++s)
	{
		const TLightSetState state = lighting.setState((TLightSet)s);
		CLightSetCheckBox *check = m_Sets[s].Check;
		check->setEnabled(state != SetEmpty);
		check->setCheckState(state == SetOn ? Qt::Checked : (state == SetPartial ? Qt::PartiallyChecked : Qt::Unchecked));
	}
	for (const SRow &entry : m_Rows)
	{
		const SLight *light = lighting.find(entry.Id);
		if (!light)
			continue;
		entry.Check->setChecked(light->Enabled);
		entry.Swatches[0]->setColor(toQColor(light->Diffuse));
		entry.Swatches[1]->setColor(toQColor(light->Ambient));
		entry.Swatches[2]->setColor(toQColor(light->Specular));
		if (entry.Azimuth)
		{
			entry.Azimuth->setValue(light->Azimuth);
			entry.Elevation->setValue(light->Elevation);
		}
		if (entry.Radius[0])
		{
			entry.Radius[0]->setValue(light->AttenuationBegin);
			entry.Radius[1]->setValue(light->AttenuationEnd);
		}
	}
	m_Refreshing = false;
	refreshLightmaps();
	updateSummary();
}

QCheckBox *CLightingPanel::layerCheck(const std::string &id) const
{
	for (const SLayerRow &row : m_LayerRows)
	{
		if (row.Id == id)
			return row.Check;
	}
	return nullptr;
}

NLMTLUI::CColorSwatch *CLightingPanel::layerSwatch(const std::string &id) const
{
	for (const SLayerRow &row : m_LayerRows)
	{
		if (row.Id == id)
			return row.Swatch;
	}
	return nullptr;
}

void CLightingPanel::refreshLightmaps()
{
	const SLighting &lighting = m_Controller->lighting();
	CLightmapPreview *preview = m_Controller->lightmapPreview();
	m_Lightmaps->setChecked(lighting.Lightmaps);
	m_LightmapSettings->setCurrentIndex((int)lighting.LightmapSettings);
	m_LightmapSettings->setToolTip(QString("%1\n\n%2").arg(m_LightmapSettings->currentText(), m_LightmapSettingsTip));
	QString unavailable;
	const bool available = preview && m_Controller->lightmapsAvailable(&unavailable);
	// a model with neither a lightmap receiver nor landscape zones to light: the switch is disabled, with what each misses
	m_Lightmaps->setEnabled(available);
	m_Lightmaps->setToolTip(available ? QString::fromLatin1(s_LightmapsTip) : QString("%1\n\n%2").arg(QString::fromLatin1(s_LightmapsTip), unavailable));

	// what the switch does now in the title bar of its rollout, the whole of it as the tooltip; and in the section, which is there
	// for what is wrong alone
	QVector<SNote> notes = m_Controller->lightmapNotes();
	QStringList texts;
	for (const SNote &note : notes)
		texts << note.full();
	m_Rollouts[RolloutLightmaps]->setRemark(m_Controller->lightmapRemark(), texts.join("\n\n"));
	if (m_Controller->fileLightsFailed())
		notes << SNote(ProblemWarning, m_Controller->fileLabel(), m_Controller->fileMessage());
	m_Notes->setNotes(notes);
	TProblemLevel worst = ProblemInformation;
	for (const SNote &note : notes)
		worst = qMax(worst, note.Level);
	// (a calculation that runs again says what failed when it ends: until then the section and the mark stay as they are)
	if (worst < m_NoticeLevel && m_Controller->lightmapsRunning())
		worst = m_NoticeLevel;
	m_Split->setInfoShown(worst != ProblemInformation);
	if (worst != m_NoticeLevel)
	{
		m_NoticeLevel = worst;
		emit noticeLevelChanged(worst);
	}

	// the layers, made again when the model's layers change
	const std::vector<SLightmapLayerState> layers = preview && lighting.Lightmaps ? preview->layers() : std::vector<SLightmapLayerState>();
	std::vector<std::string> ids;
	for (const SLightmapLayerState &layer : layers)
		ids.push_back(layer.Id);
	if (ids != m_LayerIds)
	{
		m_LayerIds = ids;
		rebuildLayerRows(layers);
	}
	m_Rollouts[RolloutLayers]->setVisible(!layers.empty());
	const bool refreshing = m_Refreshing;
	m_Refreshing = true;
	int on = 0;
	for (size_t i = 0; i < layers.size() && i < m_LayerRows.size(); ++i)
	{
		const SLightmapLayerState &layer = layers[i];
		SLayerRow &row = m_LayerRows[i];
		on += layer.Enabled ? 1 : 0;
		row.Check->setChecked(layer.Enabled);
		if (row.Swatch)
			row.Swatch->setColor(toQColor(layer.Colour));
		QStringList names;
		for (const std::string &name : layer.LightNames)
			names << fromStd(name);
		row.Details->setText(QString("%1, %2 receiver%3").arg(lightsWord((int)layer.LightNames.size())).arg(layer.Receivers).arg(layer.Receivers == 1 ? "" : "s"));
		const QString tip = QString("%1: %2.%3").arg(layer.Name, names.join(", "), layer.Factor.R == 0 && layer.Factor.G == 0 && layer.Factor.B == 0 ? QString(" Not drawn now (off, or none of its lights is on).") : QString());
		row.Details->setToolTip(tip);
		row.Check->setToolTip(tip);
	}
	m_Refreshing = refreshing;
	m_Rollouts[RolloutLayers]->setRemark(QString("%1 of %2 on").arg(on).arg(layers.size()),
	    "One layer per light group and animated light of the lights: each is switched and tinted as the game switches its light groups, without "
	    "calculating again");
}

void CLightingPanel::rebuildLayerRows(const std::vector<SLightmapLayerState> &layers)
{
	m_LayerRows.clear();
	while (QLayoutItem *item = m_LayersGrid->takeAt(0))
	{
		delete item->widget();
		delete item;
	}
	for (size_t i = 0; i < layers.size(); ++i)
	{
		const SLightmapLayerState &layer = layers[i];
		const int line = (int)i;
		SLayerRow row;
		row.Id = layer.Id;
		const std::string id = layer.Id;
		row.Check = placed(new NLMTLUI::CElidedCheckBox(layer.Name));
		row.Check->setObjectName(QString("layer_%1").arg(QString::fromStdString(layer.Id)));
		m_LayersGrid->addWidget(row.Check, line, ColumnName, 1, Qt::AlignLeft);
		connect(row.Check, &QCheckBox::clicked, this, [this, id](bool checked) {
			QString error;
			if (CLightmapPreview *p = m_Controller->lightmapPreview())
				p->setLayer(id, &checked, nullptr, error);
		});
		// a layer of the file has a colour of its own; a Scene light's layer takes the light's diffuse
		// (its row in the Scene set), the shared one is baked with the colours
		if (!layer.Editor)
		{
			row.Swatch = placed(new NLMTLUI::CColorSwatch());
			row.Swatch->setObjectName(QString("layer_%1_colour").arg(QString::fromStdString(layer.Id)));
			row.Swatch->setLabel(QString("Lightmap layer %1").arg(layer.Name));
			row.Swatch->setOpensSelectorOnClick(false);
			row.Swatch->setFixedWidth(s_SwatchWidth);
			row.Swatch->setToolTip("The color the layer is multiplied with, as the game's light group colors (the day and night cycle)");
			NLMTLUI::CColorSwatch *swatch = row.Swatch;
			connect(swatch, &NLMTLUI::CColorSwatch::clicked, this,
			    [this, swatch]() { NLMTLUI::CColorSelectorDialog::shared(m_ColourParent ? m_ColourParent.data() : window())->edit(swatch); });
			const auto tint = [this, id](const QColor &colour) {
				if (m_Refreshing)
					return;
				QString error;
				const NLMISC::CRGBA rgba = toRgba(colour);
				if (CLightmapPreview *p = m_Controller->lightmapPreview())
					p->setLayer(id, nullptr, &rgba, error);
			};
			connect(swatch, &NLMTLUI::CColorSwatch::valueChanging, this, tint);
			connect(swatch, &NLMTLUI::CColorSwatch::valueEdited, this, tint);
			m_LayersGrid->addWidget(row.Swatch, line, ColumnSwatch);
		}
		row.Details = placed(new CCutLabel());
		row.Details->setObjectName(QString("layer_%1_details").arg(QString::fromStdString(layer.Id)));
		row.Details->setForegroundRole(QPalette::PlaceholderText);
		m_LayersGrid->addWidget(row.Details, line, ColumnRole, ColumnCount - ColumnRole);
		m_LayerRows.push_back(row);
	}
	reflow();
}

void CLightingPanel::updateSummary()
{
	const SLighting &lighting = m_Controller->lighting();
	const std::vector<TLightRole> roles = m_Controller->roles();
	const SLightingReport &report = m_Controller->report();
	CLightmapPreview *preview = lighting.Lightmaps ? m_Controller->lightmapPreview() : nullptr;
	const bool reportUsable = report.Valid && report.Reached.size() == lighting.Lights.size() && report.InReach.size() == lighting.Lights.size()
	    && report.Models > 0;
	QString sun;
	int pointLights = 0;
	for (size_t i = 0; i < lighting.Lights.size(); ++i)
	{
		const SLight &light = lighting.Lights[i];
		const TLightRole role = roles[i];
		if (role == RoleSun)
			sun = QString("%1 %2").arg(lightSetLabel(light.Set), fromStd(light.Name));
		if (pointModelRole(role))
			++pointLights;
		const SRow *entry = row(light.Id);
		if (!entry)
			continue;
		QString label = QString::fromLatin1(lightRoleLabel(role));
		QString tip = roleText(role);
		// (a light that is on and does not do what it was switched on for)
		bool attention = false;
		if (reportUsable && pointModelRole(role))
		{
			const uint inReach = report.InReach[i];
			const uint reached = report.Reached[i];
			tip += QString("\nIn the last frame %1 of the %2 models drawn that take light had their pivot within its reach; it lit %3 of them.")
			           .arg(inReach)
			           .arg(report.Models)
			           .arg(reached);
			if (inReach == 0)
			{
				label = "out of reach";
				tip += " The engine gives a model only the lights whose reach holds its pivot.";
			}
			else if (reached == 0)
			{
				label = "merged";
				tip += " More lights reach those models than they take: the engine merged this one into their ambient.";
				attention = true;
			}
		}
		// with the Lightmaps switch on: what it does for the lightmaps first
		if (preview && light.Decoded)
		{
			const SLightmapLightUse use = preview->lightUse(light);
			if (use.Use != LightmapUseOff)
			{
				label = use.Label;
				tip = use.Tip + "\n" + tip;
				attention = use.Use == LightmapUseNoRoom;
			}
		}
		if (!light.Note.empty())
			tip += "\n" + fromStd(light.Note);
		entry->Role->setText(label);
		entry->Role->setToolTip(tip);
		entry->Check->setToolTip(QString("%1 (%2 light). %3").arg(fromStd(light.Name), QString::fromLatin1(lightKindName(light.Kind)), tip));
		setAttention(entry->Role, attention);
	}

	QStringList lines, sentences;
	lines << (sun.isEmpty() ? QString("No sun") : QString("Sun: %1").arg(sun));
	sentences << (sun.isEmpty() ? QString("No sun: no directional light is on (the ambient stays).") : QString("Sun: %1.").arg(sun));
	lines << QString("%1 point light%2 on, at most %3 per model").arg(pointLights).arg(pointLights == 1 ? "" : "s").arg(lighting.LightsPerModel);
	sentences << QString("%1 point light%2 on; a model takes %3 at most.").arg(pointLights).arg(pointLights == 1 ? "" : "s").arg(lighting.LightsPerModel);
	if (reportUsable && report.ModelsMerging > 0)
	{
		lines << QString("%1 of %2 models take no more lights").arg(report.ModelsMerging).arg(report.Models);
		sentences << QString("On %1 of %2 models more lights reach than they take: the engine merged the rest into their ambient.")
		                 .arg(report.ModelsMerging)
		                 .arg(report.Models);
	}
	const QString text = lines.join('\n'), tip = sentences.join('\n');
	if (text != m_Summary->text())
		m_Summary->setText(text);
	m_Summary->setToolTip(tip);
	// the same behind the remark of the first rollout, as the section is not always there
	m_Rollouts[RolloutLighting]->setRemark(lines[0], tip);
	const TRollout rollouts[LightSetCount] = { RolloutViewLights, RolloutSceneLights, RolloutFileLights };
	for (int s = 0; s < LightSetCount; ++s)
	{
		int on = 0, all = 0;
		for (const SLight *light : lighting.lightsOf((TLightSet)s))
		{
			++all;
			on += light->Enabled ? 1 : 0;
		}
		m_Rollouts[rollouts[s]]->setRemark(all ? QString("%1 of %2 on").arg(on).arg(all) : QString(),
		    QString("%1 of the %2 %3 lights are on").arg(on).arg(all).arg(QString(lightSetLabel((TLightSet)s)).toLower()));
	}
}

void CLightingPanel::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	refresh();
	m_Refresh.start();
}

void CLightingPanel::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	m_Refresh.stop();
}

bool CLightingPanel::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::Resize && watched == m_Stack->viewport())
		reflow();
	return QWidget::eventFilter(watched, event);
}

void CLightingPanel::reflow()
{
	// (what it sets gives the rollouts another height, and with it the scroll bar beside them)
	if (m_Reflowing || !m_LayersGrid)
		return;
	m_Reflowing = true;
	const std::vector<NLMTLUI::CWrapRowsLayout *> grids = tables();
	const int first = s_SwatchWidth + s_MenuWidth + 2 * s_Spacing;
	const int fields = m_CaptionWidth[0] + m_CaptionWidth[1] + 2 * s_SpinnerWidth + 4 * s_Spacing;
	const int oneLine = s_NameWidth + first + s_Spacing + m_RoleWidth + fields;
	// no wider than the longest name needs on one line, nor less than a rollout of the pages is at the most
	int longest = s_NameWidth;
	for (const SRow &entry : m_Rows)
		longest = qMax(longest, entry.Check->sizeHint().width());
	for (const SLayerRow &entry : m_LayerRows)
		longest = qMax(longest, entry.Check->sizeHint().width());
	m_Stack->setMaximumContentWidth(
	    qMax(qRound(NLMTLUI::CRolloutLayout::LegacyWidth * s_MostWidth) + 8, oneLine - s_NameWidth + longest + 2 * s_Margin + m_Stack->widthAroundContent()));
	// one line per light where the rollouts hold the columns beside a scroll bar, whether it is there or not (it comes with the
	// section and with the layers, by itself), two in narrower ones. Every set has the same columns: they wrap together, and the
	// names (and, on a line of their own, the roles) take the width the other columns leave
	const int width = m_Stack->contentWidth() - 2 * s_Margin;
	const int bar = m_Stack->viewport()->width() - (m_Stack->width() - 2 * m_Stack->frameWidth() - m_Stack->verticalScrollBar()->sizeHint().width());
	const int beside = qMin(width, m_Stack->viewport()->width() - qMax(0, bar) - m_Stack->widthAroundContent() - 2 * s_Margin);
	m_Wrapped = beside < oneLine;
	const int name = m_Wrapped ? width - first : s_NameWidth + width - oneLine;
	const int indent = qBound(s_IndentShrunk, width - fields - m_RoleWidth, s_Indent);
	const int role = m_Wrapped ? width - indent - fields : m_RoleWidth;
	for (NLMTLUI::CWrapRowsLayout *grid : grids)
	{
		grid->setSecondLineIndent(indent);
		grid->setColumnWidth(ColumnName, qMax(s_NameShrunk, name), s_NameShrunk);
		grid->setColumnWidth(ColumnRole, qMax(s_RoleShrunk, role), s_RoleShrunk);
		grid->setWrap(m_Wrapped ? NLMTLUI::CWrapRowsLayout::WrapAlways : NLMTLUI::CWrapRowsLayout::WrapNever);
	}
	// the ambient and the lights per model in the same way
	const int captions[2] = { m_Globals->itemAt(0)->sizeHint().width(), m_Globals->itemAt(2)->sizeHint().width() };
	const int both = captions[0] + s_AmbientWidth + captions[1] + s_SpinnerWidth + 3 * s_Spacing;
	const bool under = beside < both;
	m_Globals->setColumnWidth(1, qMax(s_SwatchWidth, under ? width - captions[0] - s_Spacing : s_AmbientWidth + width - both), s_SwatchWidth);
	m_Globals->setColumnWidth(2, qMax(captions[1], under ? width - s_SpinnerWidth - s_Spacing : captions[1]), captions[1]);
	m_Globals->setWrap(under ? NLMTLUI::CWrapRowsLayout::WrapAlways : NLMTLUI::CWrapRowsLayout::WrapNever);
	m_Reflowing = false;
}

int CLightingPanel::lineOf(const QWidget *control) const
{
	for (const NLMTLUI::CWrapRowsLayout *table : tables())
	{
		const int line = table->lineOf(control);
		if (line >= 0)
			return line;
	}
	return -1;
}

int CLightingPanel::oneLineWidth() const
{
	const int columns = s_NameWidth + s_SwatchWidth + s_MenuWidth + m_RoleWidth + m_CaptionWidth[0] + m_CaptionWidth[1] + 2 * s_SpinnerWidth + (ColumnCount - 1) * s_Spacing;
	const QMargins margins = layout()->contentsMargins();
	return m_Stack->widthForContent(columns + 2 * s_Margin) + 2 * m_Split->frameWidth() + margins.left() + margins.right();
}
