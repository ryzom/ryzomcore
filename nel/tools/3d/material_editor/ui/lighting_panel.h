/**
 * \file lighting_panel.h
 * \brief The Lighting panel, the page of the Lights tab of the window, in rollouts as the Material and the Node page: the
 * lighting as a whole, the lightmaps, the three sets of lights with a switch per set and per light, the colour swatches and
 * the directions of the built-in lights, and the layers of the lightmaps.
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

#ifndef NL_MATERIAL_EDITOR_LIGHTING_PANEL_H
#define NL_MATERIAL_EDITOR_LIGHTING_PANEL_H

#include "ui/edit_interfaces.h"
#include "viewport/lighting.h"

#include <QCheckBox>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <string>
#include <vector>

class CInfoSplit;
class CLightingController;
class CNoteList;
class QAbstractButton;
class QComboBox;
class QLabel;
class QToolButton;
struct SLightmapLayerState;

namespace NLMTLUI {
class CColorSwatch;
class CRollout;
class CRolloutStack;
class CSpinner;
class CWrapRowsLayout;
class IRolloutStateStore;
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
 * reach lightmapped surfaces in the engine has a small "LM" marker beside its name, the engine's rule as
 * its tooltip. All sets share their columns.
 *
 * It is built as the Material and the Node page are: the rollouts from the top, nothing that comes and goes between them, a
 * remark in the title bar of a rollout for what it shows now (how many lights of a set are on, which light is the sun, the
 * progress of the lightmaps while they are calculated), and under them the section with what there is to say (infoSplit). The
 * section is there for an error or a warning alone: how a calculation went well, and what the per-model limit does, are in it
 * then, and else in the tooltips of the remarks. The layers of the lightmaps, which come once a calculation has them, are the
 * last rollout, so that they move nothing.
 *
 * The panel is as wide as it is given and never needs to scroll sideways. Where its rollouts hold all the columns
 * a light is one line. Where they do not, every light of every set is two lines: its switch and name,
 * its colour and its menu, and under them, indented, the role and the direction (rowsWrapped).
 * The lights wrap together, exactly where one line no longer fits, so the columns stay in line. The names
 * and the roles are cut where their columns are narrower than they are (the tooltips have them whole).
 */
class CLightingPanel : public QWidget
{
	Q_OBJECT

public:
	enum TRollout
	{
		RolloutLighting,
		RolloutLightmaps,
		/// The sets, in the order of TLightSet.
		RolloutViewLights,
		RolloutSceneLights,
		RolloutFileLights,
		RolloutLayers,
		RolloutCount
	};

	/// The open state of each rollout is kept in the store (not owned; may be null). colourParent: the window the shared Colour
	/// Selector belongs to.
	CLightingPanel(CLightingController *controller, NLMTLUI::IRolloutStateStore *store, QWidget *colourParent, QWidget *parent = nullptr);
	~CLightingPanel() override;

	CLightingController *controller() const { return m_Controller; }

	/// The rollouts, and under them the section of what there is to say.
	NLMTLUI::CRolloutStack *rolloutStack() const { return m_Stack; }
	NLMTLUI::CRollout *rollout(TRollout id) const { return m_Rollouts[id]; }
	CInfoSplit *infoSplit() const { return m_Split; }
	/// The notes of the section: what the Lightmaps switch does now and what is wrong with it (CLightingController::lightmapNotes),
	/// and lights of the file that cannot be read. Its details have the receivers whose calculation failed, each with its reason.
	CNoteList *noteList() const { return m_Notes; }
	/// The most serious level of what is wrong (information for nothing), for a mark on the tab of the panel.
	TProblemLevel noticeLevel() const { return m_NoticeLevel; }

	/// The parts, for the tests and the control endpoint.
	QComboBox *presetCombo() const { return m_Preset; }
	QAbstractButton *resetButton() const { return m_Reset; }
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
	/// Why the File set has no lights, in the place of its rows; hidden when it has.
	QLabel *fileMessage() const { return m_FileMessage; }
	/// What the engine makes of the lights that are on, in a few words each, in the section; the tooltip has the sentences.
	QLabel *summary() const { return m_Summary; }
	/// The Lightmaps switch, the layers of the shown model (their switches and, for the file's, their colours).
	QCheckBox *lightmapsCheck() const { return m_Lightmaps; }
	/// The settings of the calculation beside the switch: as the project builds them, or fast (SLighting::LightmapSettings).
	QComboBox *lightmapSettingsCombo() const { return m_LightmapSettings; }
	QCheckBox *layerCheck(const std::string &id) const;
	NLMTLUI::CColorSwatch *layerSwatch(const std::string &id) const;
	/// Whether the lights are on two lines each, as the panel was last laid out.
	bool rowsWrapped() const { return m_Wrapped; }
	/// The line of a control of a light or of a layer: 0, or 1 for the second line of a light on two lines; -1 for another widget.
	int lineOf(const QWidget *control) const;
	/// The least width of the panel for one line per light. The room of the scroll bar beside the rollouts is in it whether the bar is
	/// there or not: it comes and goes by itself, with the section and the layers, and must not wrap the lights.
	int oneLineWidth() const;
	/// Opens the Colour Selector on a colour of a light (0 diffuse, 1 ambient, 2 specular), as the
	/// swatch and the row's menu do.
	void editColour(const std::string &id, int which);

	/// The values of the controller into the controls (also every few hundred milliseconds while
	/// shown, for what the engine made of the lights in the last frames).
	void refresh();

signals:
	void noticeLevelChanged(TProblemLevel level);

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	/// The rollouts got another width.
	bool eventFilter(QObject *watched, QEvent *event) override;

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
		NLMTLUI::CWrapRowsLayout *Grid = nullptr;
	};
	struct SLayerRow
	{
		std::string Id;
		QCheckBox *Check = nullptr;
		NLMTLUI::CColorSwatch *Swatch = nullptr;
		QLabel *Details = nullptr;
	};

	QWidget *makeLightingRollout();
	QWidget *makeLightmapsRollout();
	QWidget *makeSetRollout(TLightSet set);
	/// A table of the panel in a rollout: the columns of the lights.
	NLMTLUI::CWrapRowsLayout *makeTable(QWidget *content) const;
	void rebuildFileRows();
	SRow makeRow(const SLight &light, NLMTLUI::CWrapRowsLayout *grid, int line);
	void rebuildLayerRows(const std::vector<SLightmapLayerState> &layers);
	/// A control as the rollouts of the pages have it: the arrow of the pointer over it, the height of their controls.
	template <class T>
	T *placed(T *control) const;
	/// The lights on one line or on two at the width of the rollouts, all sets together, with the width that is left given to
	/// the names (and, on two lines, to the roles), so that the last column ends at the edge.
	void reflow();
	const SRow *row(const std::string &id) const;
	void onColour(const std::string &id, int which, const QColor &colour);
	void onDirection(const std::string &id, bool azimuth, double value);
	void onRadius(const std::string &id, bool end, double value);
	/// The roles of the lights, the summary, and the remarks of the rollouts of the lights.
	void updateSummary();
	/// The switch, the state and the layers from the lightmap preview, and the section.
	void refreshLightmaps();
	std::vector<NLMTLUI::CWrapRowsLayout *> tables() const;

	CLightingController *m_Controller;
	QPointer<QWidget> m_ColourParent;
	NLMTLUI::CRolloutStack *m_Stack = nullptr;
	NLMTLUI::CRollout *m_Rollouts[RolloutCount] = {};
	CInfoSplit *m_Split = nullptr;
	CNoteList *m_Notes = nullptr;
	TProblemLevel m_NoticeLevel = ProblemInformation;
	QComboBox *m_Preset = nullptr;
	QAbstractButton *m_Reset = nullptr;
	NLMTLUI::CColorSwatch *m_Ambient = nullptr;
	NLMTLUI::CSpinner *m_PerModel = nullptr;
	/// The ambient and the lights per model: side by side, or one under the other.
	NLMTLUI::CWrapRowsLayout *m_Globals = nullptr;
	SSet m_Sets[LightSetCount];
	QLabel *m_FileMessage = nullptr;
	QLabel *m_Summary = nullptr;
	QCheckBox *m_Lightmaps = nullptr;
	QComboBox *m_LightmapSettings = nullptr;
	NLMTLUI::CWrapRowsLayout *m_LayersGrid = nullptr;
	std::vector<SLayerRow> m_LayerRows;
	/// The ids of the layers the rows were made for.
	std::vector<std::string> m_LayerIds;
	std::vector<SRow> m_Rows;
	QTimer m_Refresh;
	bool m_Refreshing = false;
	/// The height of the controls of a row, and the widths of the columns of the roles and of the captions.
	int m_RowHeight = 0;
	int m_RoleWidth = 0;
	int m_CaptionWidth[2] = { 0, 0 };
	bool m_Reflowing = false;
	bool m_Wrapped = false;
	/// What the tooltips of the drop-downs say after the item that is chosen.
	QString m_PresetTip;
	QString m_LightmapSettingsTip;
};

#endif // NL_MATERIAL_EDITOR_LIGHTING_PANEL_H
