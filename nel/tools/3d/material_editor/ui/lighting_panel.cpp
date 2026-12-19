/**
 * \file lighting_panel.cpp
 * \brief The Lighting panel, the page of the Lights tab of the window: the presets, the
 * ambient, the per-model limit, and the three sets of lights with a switch per set and per light,
 * the colour swatches and the directions of the built-in lights.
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

// before the NeL headers, which bring the X11 ones on Linux
#include <QApplication>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include "ui/lighting_panel.h"
#include "ui/lighting_controller.h"
#include "viewport/lightmap_preview.h"
#include "viewport/zone_light_preview.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/derived_palette.h"
#include "widgets/elided_controls.h"
#include "widgets/spinner.h"
#include "widgets/wrap_rows_layout.h"

#include <nel/misc/common.h>

#include <cmath>

namespace {

/// The columns every set shares, so that the rows of all sets line up: the indent of the lights
/// under their set, the switch and name, the swatch, the row's menu; then the mark of the light that
/// reaches lightmaps, the role, the azimuth and the elevation (a light of the file has its details over
/// the last two). In a panel as wide as all of them a light is one line. In a narrower one every light
/// is two lines, the columns from the mark on under the first ones (NLMTLUI::CWrapRowsLayout): the name
/// and the role give up width before anything is cut off, so the panel never needs to scroll sideways.
enum TColumn
{
	ColumnIndent = 0,
	ColumnName,
	ColumnSwatch,
	ColumnMenu,
	/// The first column of the second line of a wrapped row.
	ColumnMark,
	ColumnRole,
	ColumnAzimuth,
	ColumnElevation,
	ColumnCount
};
const int s_Indent = 14;
const int s_NameWidth = 150;
const int s_SwatchWidth = 30;
const int s_MenuWidth = 16;
const int s_MarkWidth = 18;
const int s_SpinnerWidth = 52;
const int s_Spacing = 6;
/// What the name and the role may shrink to in a wrapped row.
const int s_NameShrunk = 60;
const int s_RoleShrunk = 40;
/// The File set scrolls beyond this height.
const int s_FileRowsHeight = 180;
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

/// The text of a label in a colour, or in the muted colour of the application's palette (which follows
/// the theme) without one.
void mute(QWidget *label, const QColor &colour = QColor())
{
	NLMTLUI::setDerivedPalette(label, [colour](const QPalette &inherited, QPalette &own) {
		const QColor shown = colour.isValid() ? colour : inherited.color(QPalette::Disabled, QPalette::WindowText);
		own.setColor(QPalette::Active, QPalette::WindowText, shown);
		own.setColor(QPalette::Inactive, QPalette::WindowText, shown);
	});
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

/// A table of the panel: the columns of the lights.
NLMTLUI::CWrapRowsLayout *makeTable(QWidget *parent, int roleWidth)
{
	NLMTLUI::CWrapRowsLayout *table = new NLMTLUI::CWrapRowsLayout(parent);
	table->setColumns(ColumnCount, ColumnMark);
	table->setSpacings(s_Spacing, 2, 1);
	table->setSecondLineIndent(s_Indent);
	const int widths[ColumnCount] = { s_Indent - s_Spacing, s_NameWidth, s_SwatchWidth, s_MenuWidth, s_MarkWidth, roleWidth, s_SpinnerWidth, s_SpinnerWidth };
	for (int c = 0; c < ColumnCount; ++c)
		table->setColumnWidth(c, widths[c], c == ColumnName ? s_NameShrunk : (c == ColumnRole ? s_RoleShrunk : -1));
	return table;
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

/// A label of several lines that takes the width it is given: its words wrap, it asks for no width of its own, and it is as
/// high as its lines are at the width it has.
class CWrappingLabel : public QLabel
{
public:
	CWrappingLabel()
	{
		setWordWrap(true);
		QSizePolicy policy(QSizePolicy::Ignored, QSizePolicy::Minimum);
		policy.setHeightForWidth(true);
		setSizePolicy(policy);
	}

	/// The least height at any width: its text in one line. (A label that wraps says the height of its text at a width of
	/// its own choice, which is more than the panel needs where it is wider than that; the layout asks for the height at
	/// the width it gives.)
	QSize sizeHint() const override
	{
		return QSize(0, QLabel::heightForWidth(QWIDGETSIZE_MAX));
	}

	QSize minimumSizeHint() const override
	{
		return sizeHint();
	}
};

QLabel *wrappingLabel()
{
	return new CWrappingLabel();
}

/// A drop-down that is as wide as its row leaves it and cuts the text of its item where it is narrower.
QComboBox *shrinkingCombo()
{
	QComboBox *combo = new NLMTLUI::CElidedComboBox();
	combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	combo->setMinimumContentsLength(3);
	combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	return combo;
}

/// The header row of a set: its check box over the name columns, and the titles of the direction
/// columns for the built-in lights.
void addHeader(NLMTLUI::CWrapRowsLayout *grid, CLightSetCheckBox *check, TLightSet set)
{
	// as wide as its text: a check box takes clicks on its box and its text
	grid->addWidget(check, 0, ColumnIndent, ColumnMark, Qt::AlignLeft);
	if (set == LightSetFile)
		return;
	QLabel *azimuth = new QLabel(QString("Az") + QChar(0x00b0));
	QLabel *elevation = new QLabel(QString("El") + QChar(0x00b0));
	azimuth->setToolTip(set == LightSetView ? "Azimuth: degrees from behind the camera toward its left" : "Azimuth: degrees from +X toward +Y");
	elevation->setToolTip(set == LightSetView ? "Elevation: degrees above the view direction" : "Elevation: degrees above the horizontal plane");
	azimuth->setAlignment(Qt::AlignCenter);
	elevation->setAlignment(Qt::AlignCenter);
	grid->addWidget(azimuth, 0, ColumnAzimuth);
	grid->addWidget(elevation, 0, ColumnElevation);
}

QFrame *separator()
{
	QFrame *line = new QFrame();
	line->setFrameShape(QFrame::HLine);
	line->setFrameShadow(QFrame::Sunken);
	return line;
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

CLightingPanel::CLightingPanel(CLightingController *controller, QWidget *colourParent, QWidget *parent)
    : QFrame(parent)
    , m_Controller(controller)
    , m_ColourParent(colourParent)
{
	setObjectName("lightingPanel");
	m_RoleWidth = qMax(fontMetrics().horizontalAdvance("lightmap only"), fontMetrics().horizontalAdvance("out of reach")) + 4;
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(4);

	// preset and reset
	QHBoxLayout *top = new QHBoxLayout();
	QLabel *presetLabel = new QLabel("Preset");
	top->addWidget(presetLabel);
	// (as wide as the row leaves it: its item is cut where it is narrower, and its tooltip starts with the item)
	m_Preset = shrinkingCombo();
	m_Preset->setObjectName("lightingPreset");
	for (int i = 0; i < LightingPresetCount; ++i)
		m_Preset->addItem(lightingPresetLabel((TLightingPreset)i), QString::fromLatin1(lightingPresetName((TLightingPreset)i)));
	m_Preset->addItem("Custom");
	if (QStandardItemModel *items = qobject_cast<QStandardItemModel *>(m_Preset->model()))
		items->item(LightingPresetCount)->setEnabled(false);
	m_PresetTip = "Sets the switches and the colors of the built-in lights and the ambient together; their places and the lights of the "
	              "file stay. Day, Dusk and Night are the sun of the game's continents.";
	m_Preset->setToolTip(m_PresetTip);
	presetLabel->setBuddy(m_Preset);
	top->addWidget(m_Preset, 1);
	m_Reset = new QToolButton();
	m_Reset->setObjectName("lightingReset");
	m_Reset->setText("Reset");
	m_Reset->setToolTip("Reset Lighting: the built-in lights in their places with Neutral Studio, the ambient, 3 lights per model; the lights of the "
	                    "file switched on");
	top->addWidget(m_Reset);
	layout->addLayout(top);

	// the lightmap preview: the switch and what it does now
	QHBoxLayout *lightmaps = new QHBoxLayout();
	m_Lightmaps = new QCheckBox("Lightmaps");
	m_Lightmaps->setObjectName("lightingLightmaps");
	m_Lightmaps->setToolTip(s_LightmapsTip);
	lightmaps->addWidget(m_Lightmaps);
	// the settings of the calculation: the project's or the fast ones (a view setting, kept for the next start)
	m_LightmapSettings = shrinkingCombo();
	m_LightmapSettings->setObjectName("lightingLightmapSettings");
	for (int i = 0; i < LightmapSettingsCount; ++i)
	{
		m_LightmapSettings->addItem(lightmapSettingsLabel((TLightmapSettings)i), QString::fromLatin1(lightmapSettingsName((TLightmapSettings)i)));
		m_LightmapSettings->setItemData(i, QString::fromLatin1(lightmapSettingsTip((TLightmapSettings)i)), Qt::ToolTipRole);
	}
	m_LightmapSettingsTip = QString("The settings the lightmaps are calculated with.\n\n%1\n\n%2")
	                            .arg(QString::fromLatin1(lightmapSettingsTip(LightmapSettingsProject)), QString::fromLatin1(lightmapSettingsTip(LightmapSettingsFast)));
	m_LightmapSettings->setToolTip(m_LightmapSettingsTip);
	// no wider than its widest item
	int widestSetting = 0;
	for (int i = 0; i < m_LightmapSettings->count(); ++i)
		widestSetting = qMax(widestSetting, m_LightmapSettings->fontMetrics().horizontalAdvance(m_LightmapSettings->itemText(i)));
	m_LightmapSettings->setMaximumWidth(widestSetting + 40);
	lightmaps->addWidget(m_LightmapSettings, 1);
	lightmaps->addStretch(0);
	layout->addLayout(lightmaps);
	m_LightmapStatus = wrappingLabel();
	m_LightmapStatus->setObjectName("lightingLightmapStatus");
	m_LightmapStatus->setIndent(s_Indent);
	m_LightmapStatus->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
	mute(m_LightmapStatus);
	layout->addWidget(m_LightmapStatus);
	// the receivers that failed, each with its reason, behind "Show them" of the status
	m_LightmapFailures = new QPlainTextEdit();
	m_LightmapFailures->setObjectName("lightingLightmapFailures");
	m_LightmapFailures->setReadOnly(true);
	m_LightmapFailures->setMinimumWidth(0);
	m_LightmapFailures->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	m_LightmapFailures->setMaximumHeight(120);
	m_LightmapFailures->hide();
	layout->addWidget(m_LightmapFailures);
	connect(m_LightmapStatus, &QLabel::linkActivated, this, [this]() {
		m_LightmapFailures->setVisible(m_LightmapFailures->isHidden());
		refreshLightmaps();
	});
	connect(m_Lightmaps, &QCheckBox::clicked, this, [this](bool checked) { m_Controller->setLightmaps(checked); });
	connect(m_LightmapSettings, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
		if (index >= 0 && index < LightmapSettingsCount)
			m_Controller->setLightmapSettings((TLightmapSettings)index);
	});

	// ambient and the per-model limit: side by side, or the limit under the ambient in a panel too narrow for both
	QWidget *globalsRow = new QWidget();
	NLMTLUI::CWrapRowsLayout *globals = new NLMTLUI::CWrapRowsLayout(globalsRow);
	globals->setColumns(4, 2);
	globals->setSpacings(s_Spacing, 2, 4);
	QLabel *ambientLabel = new QLabel("Ambient");
	globals->addWidget(ambientLabel, 0, 0);
	m_Ambient = new NLMTLUI::CColorSwatch();
	m_Ambient->setObjectName("lightingAmbient");
	m_Ambient->setLabel("Ambient Light");
	m_Ambient->setOpensSelectorOnClick(false);
	m_Ambient->setFixedSize(s_SwatchWidth + 10, 16);
	m_Ambient->setToolTip("The ambient of the scene: added to the sun's ambient, which NeL gives every model; it stays when every light is off");
	ambientLabel->setToolTip(m_Ambient->toolTip());
	globals->addWidget(m_Ambient, 0, 1);
	QLabel *perModelLabel = new QLabel("Lights per model");
	globals->addWidget(perModelLabel, 0, 2);
	m_PerModel = new NLMTLUI::CSpinner();
	m_PerModel->setObjectName("lightingPerModel");
	m_PerModel->setKind(NLMTLUI::CSpinner::Integer);
	m_PerModel->setRange(1, SLighting::MostLightsPerModel);
	m_PerModel->setSingleStep(1);
	m_PerModel->setFixedWidth(s_SpinnerWidth);
	m_PerModel->setToolTip(QString("The most point lights one model takes (the game uses %1, the engine allows %2). The "
	                               "light of the others that reach it is merged into its ambient.")
	        .arg(SLighting::GameLightsPerModel)
	        .arg(SLighting::MostLightsPerModel));
	perModelLabel->setToolTip(m_PerModel->toolTip());
	globals->addWidget(m_PerModel, 0, 3);
	layout->addWidget(globalsRow);

	// the sets, each a grid of the shared columns with its check box in the first row
	for (int s = 0; s < LightSetCount; ++s)
	{
		const TLightSet set = (TLightSet)s;
		SSet &entry = m_Sets[set];
		layout->addWidget(separator());
		entry.Check = new CLightSetCheckBox(QString("%1 lights").arg(lightSetLabel(set)));
		entry.Check->setObjectName(QString("lightSet_%1").arg(lightSetName(set)));
		QFont bold = entry.Check->font();
		bold.setBold(true);
		entry.Check->setFont(bold);
		switch (set)
		{
		case LightSetView:
			entry.Check->setToolTip("Attached to the camera: they keep their side of the scene when the view turns");
			break;
		case LightSetScene:
			entry.Check->setToolTip("Fixed in the world around the scene: the sun, a fill and a back light");
			break;
		default:
			entry.Check->setToolTip("The lights stored in the file, used as the game uses them; they are switched on whenever a scene opens");
			break;
		}
		entry.Rows = new QWidget();
		entry.Grid = makeTable(entry.Rows, m_RoleWidth);
		if (set == LightSetFile)
		{
			// the header stays, the lights scroll when there are many
			layout->addWidget(entry.Check, 0, Qt::AlignLeft);
			m_FileScroll = new QScrollArea();
			m_FileScroll->setObjectName("lightingFileLights");
			m_FileScroll->setFrameShape(QFrame::NoFrame);
			m_FileScroll->setWidgetResizable(true);
			m_FileScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
			m_FileScroll->setWidget(entry.Rows);
			layout->addWidget(m_FileScroll);
			m_FileMessage = wrappingLabel();
			m_FileMessage->setObjectName("lightingFileMessage");
			m_FileMessage->setIndent(s_Indent);
			mute(m_FileMessage);
			layout->addWidget(m_FileMessage);
		}
		else
		{
			addHeader(entry.Grid, entry.Check, set);
			entry.FirstRow = 1;
			layout->addWidget(entry.Rows);
			buildBuiltinRows(set);
		}
		connect(entry.Check, &QCheckBox::clicked, this, [this, set]() { m_Controller->setSetEnabled(set, m_Sets[set].Check->checkState() == Qt::Checked); });
	}

	// the layers of the lightmaps, under the lights they are baked from
	m_Layers = new QWidget();
	m_Layers->setObjectName("lightingLayers");
	QVBoxLayout *layersLayout = new QVBoxLayout(m_Layers);
	layersLayout->setContentsMargins(0, 0, 0, 0);
	layersLayout->setSpacing(4);
	layersLayout->addWidget(separator());
	QWidget *layerRows = new QWidget();
	m_LayersGrid = makeTable(layerRows, m_RoleWidth);
	layersLayout->addWidget(layerRows);
	m_Layers->hide();
	layout->addWidget(m_Layers);

	layout->addWidget(separator());
	m_Summary = wrappingLabel();
	m_Summary->setObjectName("lightingSummary");
	m_Summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
	layout->addWidget(m_Summary);
	// in a tab higher than the panel its lines stay together at the top
	layout->addStretch(1);

	connect(m_Preset, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
		if (index >= 0 && index < LightingPresetCount)
			m_Controller->applyPreset((TLightingPreset)index);
		else
			refresh();
	});
	connect(m_Reset, &QToolButton::clicked, m_Controller, &CLightingController::reset);
	connect(m_Ambient, &NLMTLUI::CColorSwatch::clicked, this, [this]() { NLMTLUI::CColorSelectorDialog::shared(m_ColourParent ? m_ColourParent.data() : window())->edit(m_Ambient); });
	connect(m_Ambient, &NLMTLUI::CColorSwatch::valueChanging, this, [this](const QColor &colour) { m_Controller->setAmbient(toRgba(colour)); });
	connect(m_Ambient, &NLMTLUI::CColorSwatch::valueEdited, this, [this](const QColor &colour) { m_Controller->setAmbient(toRgba(colour)); });
	connect(m_PerModel, &NLMTLUI::CSpinner::valueChanging, this, [this](double value) { m_Controller->setLightsPerModel((uint)std::lround(value)); });
	connect(m_PerModel, &NLMTLUI::CSpinner::valueEdited, this, [this](double value) { m_Controller->setLightsPerModel((uint)std::lround(value)); });

	connect(m_Controller, &CLightingController::lightingChanged, this, &CLightingPanel::refresh);
	connect(m_Controller, &CLightingController::fileLightsChanged, this, &CLightingPanel::rebuildFileRows);
	connect(m_Controller, &CLightingController::lightmapsChanged, this, &CLightingPanel::refreshLightmaps);
	m_Refresh.setInterval(300);
	connect(&m_Refresh, &QTimer::timeout, this, &CLightingPanel::updateSummary);

	rebuildFileRows();
}

CLightingPanel::~CLightingPanel()
{
}

void CLightingPanel::buildBuiltinRows(TLightSet set)
{
	const std::vector<const SLight *> lights = m_Controller->lighting().lightsOf(set);
	for (size_t i = 0; i < lights.size(); ++i)
		m_Rows.push_back(makeRow(*lights[i], m_Sets[set].Grid, m_Sets[set].FirstRow + (int)i));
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
	NLMTLUI::CWrapRowsLayout *grid = m_Sets[LightSetFile].Grid;
	while (QLayoutItem *item = grid->takeAt(0))
	{
		delete item->widget();
		delete item;
	}
	const std::vector<const SLight *> lights = m_Controller->lighting().lightsOf(LightSetFile);
	for (size_t i = 0; i < lights.size(); ++i)
		m_Rows.push_back(makeRow(*lights[i], grid, (int)i));
	// the rows at the width of the panel: on one line or two, the list as high as its rows or scrolling
	reflow();
	m_Sets[LightSetFile].Check->setToolTip(QString("The lights stored in the file, used as the game uses them; they are switched on whenever a scene opens.%1")
	        .arg(m_Controller->fileLimits().isEmpty() ? QString() : "\n\n" + m_Controller->fileLimits()));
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
	entry.Check = check;
	entry.Check->setObjectName("light_" + id);
	entry.Check->setEnabled(light.Decoded);
	// as wide as its text, and no wider than its column: a check box takes clicks on its box and its text
	grid->addWidget(entry.Check, line, ColumnName, 1, Qt::AlignLeft);
	connect(entry.Check, &QCheckBox::clicked, this, [this, lightId](bool checked) { m_Controller->setLightEnabled(lightId, checked); });
	// the one light that reaches lightmapped surfaces in the engine: a small marker in a column of its own, before the role
	if (light.InfluencesLightmaps)
	{
		entry.Lightmaps = new QLabel("LM");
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
		mute(entry.Lightmaps);
		grid->addWidget(entry.Lightmaps, line, ColumnMark, 1, Qt::AlignLeft | Qt::AlignVCenter);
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
			swatch->setFixedSize(s_SwatchWidth, 16);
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

	entry.Menu = new QToolButton();
	entry.Menu->setObjectName("light_" + id + "_menu");
	entry.Menu->setAutoRaise(true);
	entry.Menu->setArrowType(Qt::DownArrow);
	entry.Menu->setPopupMode(QToolButton::InstantPopup);
	entry.Menu->setFixedSize(s_MenuWidth, 16);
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
	entry.Role = new CCutLabel();
	entry.Role->setObjectName("light_" + id + "_role");
	grid->addWidget(entry.Role, line, ColumnRole);

	if (light.AtCamera)
	{
		// at the camera: no direction, the radii of its attenuation instead
		for (int which = 0; which < 2; ++which)
		{
			const bool end = which == 1;
			NLMTLUI::CSpinner *spinner = new NLMTLUI::CSpinner();
			spinner->setObjectName(QString("light_%1_radius_%2").arg(id, end ? "end" : "begin"));
			spinner->setKind(NLMTLUI::CSpinner::Float);
			spinner->setRange(0.0, MaxCameraLightRadius);
			spinner->setSingleStep(0.5);
			spinner->setFixedWidth(s_SpinnerWidth);
			spinner->setToolTip(end ? "Attenuation end: the light reaches no farther, in metres (the player's light in the game: 20)"
			                        : "Attenuation begin: full light up to this distance from the camera, in metres (the player's light in the game: 12)");
			grid->addWidget(spinner, line, end ? ColumnElevation : ColumnAzimuth);
			connect(spinner, &NLMTLUI::CSpinner::valueChanging, this, [this, lightId, end](double value) { onRadius(lightId, end, value); });
			connect(spinner, &NLMTLUI::CSpinner::valueEdited, this, [this, lightId, end](double value) { onRadius(lightId, end, value); });
			entry.Radius[which] = spinner;
		}
	}
	else if (light.builtin())
	{
		entry.Azimuth = new NLMTLUI::CSpinner();
		entry.Azimuth->setObjectName("light_" + id + "_azimuth");
		entry.Azimuth->setKind(NLMTLUI::CSpinner::Integer);
		entry.Azimuth->setRange(-360, 360);
		entry.Azimuth->setSingleStep(1);
		entry.Azimuth->setFixedWidth(s_SpinnerWidth);
		entry.Azimuth->setToolTip(light.Set == LightSetView ? "Azimuth: degrees from behind the camera toward its left" : "Azimuth: degrees from +X toward +Y");
		entry.Elevation = new NLMTLUI::CSpinner();
		entry.Elevation->setObjectName("light_" + id + "_elevation");
		entry.Elevation->setKind(NLMTLUI::CSpinner::Integer);
		entry.Elevation->setRange(-90, 90);
		entry.Elevation->setSingleStep(1);
		entry.Elevation->setFixedWidth(s_SpinnerWidth);
		entry.Elevation->setToolTip(light.Set == LightSetView ? "Elevation: degrees above the view direction" : "Elevation: degrees above the horizontal plane");
		grid->addWidget(entry.Azimuth, line, ColumnAzimuth);
		grid->addWidget(entry.Elevation, line, ColumnElevation);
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
		entry.Details = new CCutLabel(fileDetails(light));
		entry.Details->setObjectName("light_" + id + "_details");
		entry.Details->setToolTip(fileDetails(light));
		mute(entry.Details);
		// over the direction columns, cut where it is longer
		grid->addWidget(entry.Details, line, ColumnAzimuth, ColumnCount - ColumnAzimuth);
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
	m_FileMessage->setText(m_Controller->fileMessage());
	m_FileMessage->setVisible(!m_Controller->fileMessage().isEmpty());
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
	QString status = preview ? preview->status().Text : QString("The view has no lightmap preview.");
	if (preview && lighting.Lightmaps && preview->status().State != LightmapUnavailable && preview->status().State != LightmapNoModel)
		status += " " + preview->layerRule();
	QString details = preview ? preview->limits() : QString();
	// the settings of one of several projects that export the folder of the file
	const SLightmapSettingsUse *settings = preview && lighting.Lightmaps ? &preview->status().Settings : nullptr;
	if (settings && settings->FromProject && !settings->OtherProjects.isEmpty())
		details += (details.isEmpty() ? QString() : QString("\n\n"))
		    + QString("The projects %1 export the folder too: the settings of '%2' are used.").arg(settings->OtherProjects.join(", "), settings->Project);
	if (preview && !preview->status().Notes.isEmpty())
	{
		// the lists are long: the line says there are some, the tooltip has them
		status += QString(" %1 (the tooltip has the list).").arg(preview->status().Notes.size() == 1 ? QString("A problem of the scene") : QString("Problems of the scene"));
		details += (details.isEmpty() ? QString() : QString("\n\n")) + preview->status().Notes.join("\n");
	}
	// the landscape's lumels under the shapes' lightmaps, as in the status bar (CLightingController::lightmapStatusLines); a scene
	// whose landscape alone is lit says nothing of the shapes
	CZoneLightPreview *zones = m_Controller->zoneLightPreview();
	const QString landscape = zones ? zones->status().Text : QString();
	if (preview && lighting.Lightmaps && !preview->available() && zones && zones->available())
		status = landscape;
	else if (!landscape.isEmpty())
		status += "\n" + landscape;
	// the receivers whose calculation failed, each with its reason: in the tooltip, and all of them behind "Show them"
	QStringList failed;
	if (preview && lighting.Lightmaps)
	{
		for (const SLightmapReceiverState &receiver : preview->receivers())
			if (receiver.Status == "failed")
				failed << QString("%1: %2").arg(receiver.Node, receiver.Reason.isEmpty() ? QString("the lightmapper gave no reason") : receiver.Reason);
	}
	if (!failed.isEmpty())
	{
		details += (details.isEmpty() ? QString() : QString("\n\n")) + QString("Receivers that failed:\n") + failed.mid(0, 20).join("\n")
		    + (failed.size() > 20 ? QString("\n... and %1 more").arg(failed.size() - 20) : QString());
		m_LightmapStatus->setTextFormat(Qt::RichText);
		m_LightmapStatus->setText(status.toHtmlEscaped().replace("\n", "<br>")
		    + QString(" <a href=\"failed\">%1</a>").arg(m_LightmapFailures->isHidden() ? QString("Show them") : QString("Hide them")));
	}
	else
	{
		m_LightmapStatus->setTextFormat(Qt::PlainText);
		m_LightmapStatus->setText(status);
		m_LightmapFailures->hide();
	}
	const QString failedText = failed.join("\n");
	if (m_LightmapFailures->toPlainText() != failedText)
		m_LightmapFailures->setPlainText(failedText);
	m_LightmapStatus->setToolTip(details);

	// the layers, made again when the model's layers change
	const std::vector<SLightmapLayerState> layers = preview && lighting.Lightmaps ? preview->layers() : std::vector<SLightmapLayerState>();
	std::vector<std::string> ids;
	for (const SLightmapLayerState &layer : layers)
		ids.push_back(layer.Id);
	if (ids != m_LayerIds)
	{
		m_LayerIds = ids;
		m_LayerRows.clear();
		while (QLayoutItem *item = m_LayersGrid->takeAt(0))
		{
			delete item->widget();
			delete item;
		}
		if (!layers.empty())
		{
			QLabel *title = new QLabel("Lightmap layers");
			QFont bold = title->font();
			bold.setBold(true);
			title->setFont(bold);
			title->setToolTip("One layer per light group and animated light of the lights: each is switched and tinted as the "
			                  "game switches its light groups, without calculating again");
			m_LayersGrid->addWidget(title, 0, ColumnIndent, ColumnMark, Qt::AlignLeft);
		}
		for (size_t i = 0; i < layers.size(); ++i)
		{
			const SLightmapLayerState &layer = layers[i];
			const int line = (int)i + 1;
			SLayerRow row;
			row.Id = layer.Id;
			const std::string id = layer.Id;
			row.Check = new NLMTLUI::CElidedCheckBox(layer.Name);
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
				row.Swatch = new NLMTLUI::CColorSwatch();
				row.Swatch->setObjectName(QString("layer_%1_colour").arg(QString::fromStdString(layer.Id)));
				row.Swatch->setLabel(QString("Lightmap layer %1").arg(layer.Name));
				row.Swatch->setOpensSelectorOnClick(false);
				row.Swatch->setFixedSize(s_SwatchWidth, 16);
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
			row.Details = new CCutLabel();
			row.Details->setObjectName(QString("layer_%1_details").arg(QString::fromStdString(layer.Id)));
			mute(row.Details);
			m_LayersGrid->addWidget(row.Details, line, ColumnRole, ColumnCount - ColumnRole);
			m_LayerRows.push_back(row);
		}
	}
	m_Layers->setVisible(!layers.empty());
	const bool refreshing = m_Refreshing;
	m_Refreshing = true;
	for (size_t i = 0; i < layers.size() && i < m_LayerRows.size(); ++i)
	{
		const SLightmapLayerState &layer = layers[i];
		SLayerRow &row = m_LayerRows[i];
		row.Check->setChecked(layer.Enabled);
		if (row.Swatch)
			row.Swatch->setColor(toQColor(layer.Colour));
		QStringList names;
		for (const std::string &name : layer.LightNames)
			names << fromStd(name);
		row.Details->setText(QString("%1 light%2, %3 receiver%4").arg(layer.LightNames.size()).arg(layer.LightNames.size() == 1 ? "" : "s").arg(layer.Receivers).arg(layer.Receivers == 1 ? "" : "s"));
		const QString tip = QString("%1: %2.%3").arg(layer.Name, names.join(", "), layer.Factor.R == 0 && layer.Factor.G == 0 && layer.Factor.B == 0 ? QString(" Not drawn now (off, or none of its lights is on).") : QString());
		row.Details->setToolTip(tip);
		row.Check->setToolTip(tip);
	}
	m_Refreshing = refreshing;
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
		QColor colour;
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
				colour = QColor(0xD0, 0x80, 0x20);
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
				colour = use.Use == LightmapUseNoRoom ? QColor(0xD0, 0x80, 0x20) : QColor();
			}
		}
		if (!light.Note.empty())
			tip += "\n" + fromStd(light.Note);
		entry->Role->setText(label);
		entry->Role->setToolTip(tip);
		entry->Check->setToolTip(QString("%1 (%2 light). %3").arg(fromStd(light.Name), QString::fromLatin1(lightKindName(light.Kind)), tip));
		mute(entry->Role, colour);
	}

	QStringList lines;
	lines << (sun.isEmpty() ? QString("No sun: no directional light is on (the ambient stays).") : QString("Sun: %1.").arg(sun));
	lines << QString("%1 point light%2 on; a model takes %3 at most.").arg(pointLights).arg(pointLights == 1 ? "" : "s").arg(lighting.LightsPerModel);
	if (reportUsable && report.ModelsMerging > 0)
		lines << QString("On %1 of %2 models more lights reach than they take: the engine merged the rest into their ambient.")
		             .arg(report.ModelsMerging)
		             .arg(report.Models);
	const QString text = lines.join(' ');
	if (text != m_Summary->text())
		m_Summary->setText(text);
}

void CLightingPanel::showEvent(QShowEvent *event)
{
	QFrame::showEvent(event);
	refresh();
	m_Refresh.start();
}

void CLightingPanel::hideEvent(QHideEvent *event)
{
	QFrame::hideEvent(event);
	m_Refresh.stop();
}

void CLightingPanel::resizeEvent(QResizeEvent *event)
{
	QFrame::resizeEvent(event);
	if (event->size().width() != event->oldSize().width())
		reflow();
}

void CLightingPanel::reflow()
{
	NLMTLUI::CWrapRowsLayout *file = m_Sets[LightSetFile].Grid;
	const QMargins margins = layout()->contentsMargins();
	const int width = contentsRect().width() - margins.left() - margins.right();
	const int bar = m_FileScroll->verticalScrollBar()->sizeHint().width();
	const bool any = file->rowCount() > 0;
	// one line per light where the panel holds the columns, beside the scroll bar of the lights of the file where
	// they scroll; two lines per light in a narrower panel. Every set has the same columns: they wrap together
	bool wrapped = false;
	int height = any ? file->heightFor(width, false) : 0;
	bool scrolls = height > s_FileRowsHeight;
	if (width - (scrolls ? bar : 0) < file->oneLineWidth())
	{
		wrapped = true;
		height = any ? file->heightFor(width, true) : 0;
		scrolls = height > s_FileRowsHeight;
	}
	m_Wrapped = wrapped;
	const NLMTLUI::CWrapRowsLayout::TWrap wrap = wrapped ? NLMTLUI::CWrapRowsLayout::WrapAlways : NLMTLUI::CWrapRowsLayout::WrapNever;
	// the other sets leave the width of that scroll bar free, so that the columns of all sets stay in line
	NLMTLUI::CWrapRowsLayout *others[3] = { m_Sets[LightSetView].Grid, m_Sets[LightSetScene].Grid, m_LayersGrid };
	for (NLMTLUI::CWrapRowsLayout *table : others)
	{
		table->setWrap(wrap);
		table->setContentsMargins(0, 0, scrolls ? bar : 0, 0);
	}
	file->setWrap(wrap);
	m_FileScroll->setVisible(any);
	m_FileScroll->setVerticalScrollBarPolicy(scrolls ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAlwaysOff);
	m_FileScroll->setFixedHeight(qMin(height, s_FileRowsHeight));
	// the panel is never narrower than the two lines of a light beside that scroll bar
	const bool scrollsWrapped = any && file->heightFor(width, true) > s_FileRowsHeight;
	m_FileScroll->setMinimumWidth(file->wrappedWidth() + (scrollsWrapped ? bar : 0));
}

int CLightingPanel::lineOf(const QWidget *control) const
{
	const NLMTLUI::CWrapRowsLayout *tables[4] = { m_Sets[LightSetView].Grid, m_Sets[LightSetScene].Grid, m_Sets[LightSetFile].Grid, m_LayersGrid };
	for (const NLMTLUI::CWrapRowsLayout *table : tables)
	{
		const int line = table->lineOf(control);
		if (line >= 0)
			return line;
	}
	return -1;
}

int CLightingPanel::oneLineWidth() const
{
	const NLMTLUI::CWrapRowsLayout *file = m_Sets[LightSetFile].Grid;
	const QMargins margins = layout()->contentsMargins();
	const int columns = file->oneLineWidth();
	// (with the scroll bar of the lights of the file where they scroll on one line each)
	const bool scrolls = file->rowCount() > 0 && file->heightFor(columns, false) > s_FileRowsHeight;
	return columns + margins.left() + margins.right() + 2 * frameWidth() + (scrolls ? m_FileScroll->verticalScrollBar()->sizeHint().width() : 0);
}
