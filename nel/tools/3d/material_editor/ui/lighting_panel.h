/**
 * \file lighting_panel.h
 * \brief The Lighting panel that drops down from the toolbar's lighting button: the presets, the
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
class QComboBox;
class QGridLayout;
class QLabel;
class QPlainTextEdit;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

namespace NLMTLUI {
class CColorSwatch;
class CSpinner;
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
 * reach lightmapped surfaces in the engine has a small "LM" marker after its name, the engine's rule as
 * its tooltip. All sets share their columns. The lines at the bottom say which light is the sun and what
 * the per-model limit does.
 */
class CLightingPanel : public QFrame
{
	Q_OBJECT

public:
	/// `colourParent`: the window the shared Colour Selector belongs to (not the popup).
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
	QLabel *fileMessage() const { return m_FileMessage; }
	QLabel *summary() const { return m_Summary; }
	/// The Lightmaps switch, the line of the preview's state, the layers of the shown model (their
	/// switches and, for the file's, their colours) and the layer rule.
	QCheckBox *lightmapsCheck() const { return m_Lightmaps; }
	/// The settings of the calculation beside the switch: as the project builds them, or fast (SLighting::LightmapSettings).
	QComboBox *lightmapSettingsCombo() const { return m_LightmapSettings; }
	QLabel *lightmapStatus() const { return m_LightmapStatus; }
	/// The list of the receivers whose calculation failed, each with its reason, which "Show them" of the status opens.
	QPlainTextEdit *lightmapFailures() const { return m_LightmapFailures; }
	QWidget *layersBox() const { return m_Layers; }
	QCheckBox *layerCheck(const std::string &id) const;
	NLMTLUI::CColorSwatch *layerSwatch(const std::string &id) const;
	/// Opens the Colour Selector on a colour of a light (0 diffuse, 1 ambient, 2 specular), as the
	/// swatch and the row's menu do.
	void editColour(const std::string &id, int which);

	/// The values of the controller into the controls (also every few hundred milliseconds while
	/// shown, for what the engine made of the lights in the last frames).
	void refresh();

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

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
		QGridLayout *Grid = nullptr;
		/// The row of the grid of the first light (the View and Scene sets have their check box in
		/// row 0; the File set's is above the scrolling rows).
		int FirstRow = 0;
	};

	void buildBuiltinRows(TLightSet set);
	void rebuildFileRows();
	SRow makeRow(const SLight &light, QGridLayout *grid, int line);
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
	QLabel *m_FileMessage = nullptr;
	QLabel *m_Summary = nullptr;
	QCheckBox *m_Lightmaps = nullptr;
	QComboBox *m_LightmapSettings = nullptr;
	QLabel *m_LightmapStatus = nullptr;
	QPlainTextEdit *m_LightmapFailures = nullptr;
	QWidget *m_Layers = nullptr;
	QGridLayout *m_LayersGrid = nullptr;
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
	/// The width of the shared columns, which the wrapped lines take too.
	int m_ContentWidth = 0;
};

/// The drop-down that holds the panel under the toolbar's lighting button: a frameless window over the main
/// window, closed by a press outside it, Escape, or the application losing the focus, as a popup is. Unlike a
/// popup window, which closes at any press outside it, it stays open while the Color Selector edits one of its
/// swatches (the light follows the selector live), and while a menu or a drop-down list of it is open. The
/// property "dropDownPanel" marks it for the control endpoint, which reports it as a popup.
class CLightingPopup : public QFrame
{
	Q_OBJECT

public:
	CLightingPopup(CLightingController *controller, QWidget *colourParent, QWidget *parent = nullptr);

	CLightingPanel *panel() const { return m_Panel; }
	/// Shows the popup under a widget (the toolbar button), inside the screen.
	void showBelow(QWidget *anchor);
	/// Whether a press on this widget closes the drop-down: one outside it, its menus and lists, and the Color
	/// Selector while that edits a swatch of it.
	bool closesOnPressAt(QWidget *widget) const;

protected:
	void resizeEvent(QResizeEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	void place();

	CLightingPanel *m_Panel;
	QPointer<QWidget> m_Anchor;
};

#endif // NL_MATERIAL_EDITOR_LIGHTING_PANEL_H
