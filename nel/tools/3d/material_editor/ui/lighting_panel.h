/**
 * \file lighting_panel.h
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

#ifndef NL_MATERIAL_EDITOR_LIGHTING_PANEL_H
#define NL_MATERIAL_EDITOR_LIGHTING_PANEL_H

#include "viewport/lighting.h"

#include <QCheckBox>
#include <QFrame>
#include <QPointer>
#include <QTimer>

#include <string>
#include <vector>

class CLightingController;
class CNoteList;
class QComboBox;
class QLabel;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

namespace NLMTLUI {
class CColorSwatch;
class CSpinner;
class CWrapRowsLayout;
}

/// The check box of a set of lights: shows all on, all off or some on; a click switches all on,
/// or all off when all are on.
class CLightSetCheckBox : public QCheckBox
{
	Q_OBJECT

public:
	explicit CLightSetCheckBox(const QString &text, QWidget *parent = nullptr);

protected:
	void nextCheckState() override;
};

/**
 * The panel works on a CLightingController and follows it (lightingChanged, fileLightsChanged): every
 * control is an edit of the controller, applied at once. A light's row: its switch and name, its
 * diffuse colour (a click opens the Colour Selector; the row's menu opens it for the ambient and the
 * specular colours), what the engine makes of it (sun, point, far point...; after a frame "merged"
 * when the engine merged it into the ambient of every model it reaches, "out of reach" when it reaches
 * no model's pivot), and for the built-in lights the azimuth and elevation spinners. The light that would
 * reach lightmapped surfaces in the engine has a small "LM" marker before its role, the engine's rule as
 * its tooltip. All sets share their columns. The lines at the bottom say which light is the sun and what
 * the per-model limit does.
 *
 * The panel is as wide as it is given and never needs to scroll sideways. Where it holds all the columns
 * a light is one line. Where it does not, every light of every set is two lines: its switch and name,
 * its colour and its menu, and under them, indented, the marker, the role and the direction (rowsWrapped).
 * The lights wrap together, exactly where one line no longer fits, so the columns stay in line. The names
 * and the roles are cut where their columns are narrower than they are (the tooltips have them whole),
 * the notes wrap their words, and the drop-downs take the width their rows leave.
 */
class CLightingPanel : public QFrame
{
	Q_OBJECT

public:
	/// `colourParent`: the window the shared Colour Selector belongs to.
	CLightingPanel(CLightingController *controller, QWidget *colourParent, QWidget *parent = nullptr);
	~CLightingPanel() override;

	CLightingController *controller() const { return m_Controller; }

	/// The parts, for the tests and the control endpoint.
	QComboBox *presetCombo() const { return m_Preset; }
	QToolButton *resetButton() const { return m_Reset; }
	NLMTLUI::CColorSwatch *ambientSwatch() const { return m_Ambient; }
	NLMTLUI::CSpinner *perModelSpinner() const { return m_PerModel; }
	CLightSetCheckBox *setCheck(TLightSet set) const { return m_Sets[set].Check; }
	QCheckBox *lightCheck(const std::string &id) const;
	/// 0 diffuse, 1 ambient, 2 specular. The row shows the diffuse one (the ambient one for an ambient
	/// light); the others are opened from the row's menu.
	NLMTLUI::CColorSwatch *lightSwatch(const std::string &id, int which = 0) const;
	QToolButton *lightMenuButton(const std::string &id) const;
	QLabel *roleLabel(const std::string &id) const;
	/// The marker of the light that would reach lightmapped surfaces (SLight::InfluencesLightmaps), its
	/// tooltip the engine's rule (lightmapLightRule); null for the other lights.
	QLabel *lightmapMarker(const std::string &id) const;
	NLMTLUI::CSpinner *azimuthSpinner(const std::string &id) const;
	NLMTLUI::CSpinner *elevationSpinner(const std::string &id) const;
	/// The attenuation radii of the View camera light (begin: full light up to it; end: none beyond),
	/// in the columns of the azimuth and the elevation; null for the other lights.
	NLMTLUI::CSpinner *radiusSpinner(const std::string &id, bool end) const;
	/// Why the File set has no lights, in a line; hidden when it has.
	CNoteList *fileMessage() const { return m_FileMessage; }
	/// What the engine makes of the lights that are on, in a few words each; the tooltip has the sentences.
	QLabel *summary() const { return m_Summary; }
	/// The Lightmaps switch, the layers of the shown model (their switches and, for the file's, their colours).
	QCheckBox *lightmapsCheck() const { return m_Lightmaps; }
	/// The settings of the calculation beside the switch: as the project builds them, or fast (SLighting::LightmapSettings).
	QComboBox *lightmapSettingsCombo() const { return m_LightmapSettings; }
	/// What the switch does now, a line each (CLightingController::lightmapNotes); hidden while it is off. Its details have the
	/// receivers whose calculation failed, each with its reason.
	CNoteList *lightmapStatus() const { return m_LightmapStatus; }
	QWidget *layersBox() const { return m_Layers; }
	QCheckBox *layerCheck(const std::string &id) const;
	NLMTLUI::CColorSwatch *layerSwatch(const std::string &id) const;
	/// The list of the lights of the file. It is as high as its rows where the tab has the room under the other sets; where it
	/// has not, it scrolls on its own when they are many.
	QScrollArea *fileLights() const { return m_FileScroll; }
	/// Whether the lights are on two lines each, as the panel was last laid out.
	bool rowsWrapped() const { return m_Wrapped; }
	/// The line of a control of a light or of a layer: 0, or 1 for the second line of a light on two lines; -1 for another widget.
	int lineOf(const QWidget *control) const;
	/// The least width the panel needs for one line per light.
	int oneLineWidth() const;
	/// Opens the Colour Selector on a colour of a light (0 diffuse, 1 ambient, 2 specular), as the
	/// swatch and the row's menu do.
	void editColour(const std::string &id, int which);

	/// The values of the controller into the controls (also every few hundred milliseconds while
	/// shown, for what the engine made of the lights in the last frames).
	void refresh();

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;

private:
	struct SRow
	{
		std::string Id;
		QCheckBox *Check = nullptr;
		NLMTLUI::CColorSwatch *Swatches[3] = { nullptr, nullptr, nullptr };
		QToolButton *Menu = nullptr;
		QLabel *Role = nullptr;
		QLabel *Lightmaps = nullptr;
		QLabel *Details = nullptr;
		NLMTLUI::CSpinner *Azimuth = nullptr;
		NLMTLUI::CSpinner *Elevation = nullptr;
		NLMTLUI::CSpinner *Radius[2] = { nullptr, nullptr };
	};
	struct SSet
	{
		CLightSetCheckBox *Check = nullptr;
		QWidget *Rows = nullptr;
		NLMTLUI::CWrapRowsLayout *Grid = nullptr;
		/// The row of the grid of the first light (the View and Scene sets have their check box in
		/// row 0; the File set's is above the scrolling rows).
		int FirstRow = 0;
	};

	void buildBuiltinRows(TLightSet set);
	void rebuildFileRows();
	SRow makeRow(const SLight &light, NLMTLUI::CWrapRowsLayout *grid, int line);
	/// The lights on one line or on two at the width of the panel, all sets together, their names as wide as the panel has room
	/// for, and the list of the lights of the file as high as its rows up to where it scrolls.
	void reflow();
	/// The height the list of the lights of the file may have: what the tab shows less the rest of the panel, at least
	/// what it always has.
	int fileRoom() const;
	void setNameWidth(int width);
	const SRow *row(const std::string &id) const;
	void onColour(const std::string &id, int which, const QColor &colour);
	void onDirection(const std::string &id, bool azimuth, double value);
	void onRadius(const std::string &id, bool end, double value);
	void updateSummary();
	/// The switch, the state line and the layers from the lightmap preview.
	void refreshLightmaps();

	CLightingController *m_Controller;
	QPointer<QWidget> m_ColourParent;
	QComboBox *m_Preset = nullptr;
	QToolButton *m_Reset = nullptr;
	NLMTLUI::CColorSwatch *m_Ambient = nullptr;
	NLMTLUI::CSpinner *m_PerModel = nullptr;
	SSet m_Sets[LightSetCount];
	QScrollArea *m_FileScroll = nullptr;
	CNoteList *m_FileMessage = nullptr;
	QLabel *m_Summary = nullptr;
	QCheckBox *m_Lightmaps = nullptr;
	QComboBox *m_LightmapSettings = nullptr;
	CNoteList *m_LightmapStatus = nullptr;
	QWidget *m_Layers = nullptr;
	NLMTLUI::CWrapRowsLayout *m_LayersGrid = nullptr;
	struct SLayerRow
	{
		std::string Id;
		QCheckBox *Check = nullptr;
		NLMTLUI::CColorSwatch *Swatch = nullptr;
		QLabel *Details = nullptr;
	};
	std::vector<SLayerRow> m_LayerRows;
	/// The ids of the layers the rows were made for.
	std::vector<std::string> m_LayerIds;
	std::vector<SRow> m_Rows;
	QTimer m_Refresh;
	bool m_Refreshing = false;
	int m_RoleWidth = 0;
	/// The width of the names, the same in every set.
	int m_NameWidth = 0;
	bool m_Reflowing = false;
	bool m_Wrapped = false;
	/// What the tooltips of the drop-downs say after the item that is chosen.
	QString m_PresetTip;
	QString m_LightmapSettingsTip;
};

#endif // NL_MATERIAL_EDITOR_LIGHTING_PANEL_H
