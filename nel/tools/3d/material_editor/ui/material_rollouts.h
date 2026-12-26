/**
 * \file material_rollouts.h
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

#ifndef NL_MATERIAL_EDITOR_MATERIAL_ROLLOUTS_H
#define NL_MATERIAL_EDITOR_MATERIAL_ROLLOUTS_H

#include "ui/edit_interfaces.h"
#include "widgets/rollout_layout.h"

#include <QColor>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

#include <functional>

class QCheckBox;
class QLineEdit;
class QMenu;
class QPushButton;

namespace NLMTLUI {
class CMapButton;
class CRollout;
class CRolloutStack;
}

/// How the panel asks the user for a texture file; the window implements it with the Select
/// Texture dialog, the tests with a fixed answer.
class ITextureChooser
{
public:
	virtual ~ITextureChooser() { }
	/// The file chosen (absolute); false when the user chose none. currentFile is the file the
	/// slot shows now (absolute, may be empty): the dialog opens on it.
	virtual bool chooseTexture(QWidget *parent, const QString &title, const QString &currentFile, QString &chosen) = 0;
	/// Shows a file in the file manager of the system.
	virtual void showInFolder(const QString &file) = 0;
};

/**
 * The rollouts of the NeL Material script for one material, in the script's order: "NeL Basic
 * Parameters", "NeL Material", "NeL Textures", "Additional bitmaps" (shown for the texture slot
 * being edited when it holds a Multi Bitmap), "NeL Slot 1" to "NeL Slot 4".
 *
 * Every control of a parameter is made from the catalogue (NLMTL::paramCatalogue: its kind from
 * the type, the caption, the range and step, the drop-down items, the tooltip); the description of
 * each rollout here carries only what the catalogue does not: the order, across, align, widths,
 * groups, the plain labels and buttons. The texture slot rows carry a placement panel each (the
 * texmap's Coordinates in compact form), opened with the triangle of the map button.
 *
 * Binding: the values come from the edit target (params()) whenever it says they changed, without
 * emitting any edit; what the user does goes to the target as requests, a gesture (a spinner drag,
 * a colour selector session, a colour drop) as one interaction. After every change the controls
 * are enabled after the target's enableState().
 */
class CMaterialRollouts : public QObject
{
	Q_OBJECT

public:
	enum TRolloutId
	{
		RolloutBasic,
		RolloutMaterial,
		RolloutTextures,
		RolloutMultiBitmap,
		RolloutSlot1,
		RolloutSlot2,
		RolloutSlot3,
		RolloutSlot4,
		RolloutCount
	};

	/// The title of the multi bitmap rollout, as the script names it.
	static const char *MultiBitmapTitle;

	/// Builds every rollout into the stack. scale: of the layouts (0 follows the screen).
	explicit CMaterialRollouts(NLMTLUI::CRolloutStack *stack, double scale = 0.0, QObject *parent = nullptr);
	~CMaterialRollouts() override;

	/// The content of one rollout of the script, built as the panel builds it but bound to
	/// nothing: for the tests that compare it with the script. The caller owns the panel.
	static QWidget *buildPanel(NLMTL::TRollout rollout, double scale, NLMTLUI::CRolloutLayout **layout);

	/// The material shown; null shows nothing (every control disabled).
	void setTarget(IMaterialEditTarget *target);
	IMaterialEditTarget *target() const { return m_Target; }
	void setTextureChooser(ITextureChooser *chooser) { m_Chooser = chooser; }
	/// A line about what the view shows of a texture file (absolute; its panoply colors), under the tooltips of the
	/// texture slots and the Multi Bitmap IDs; empty for none. refreshTextureNotes takes the lines again.
	typedef std::function<QString(const QString &file)> TTextureNote;
	void setTextureNote(const TTextureNote &note) { m_TextureNote = note; }
	void refreshTextureNotes();

	/// Shows or hides all rollouts (a material that is not edited shows none).
	void setRolloutsVisible(bool visible);
	/// The short page of a Standard material that is edited in place: of the rollouts of the script, the NeL Basic
	/// Parameters alone, under the title "Standard Material" (they are the values the export reads of a Standard
	/// material), and after it the rollout Maps (the maps the export reads of it), which only this page shows.
	void setStandardOnly(bool standardOnly);
	bool standardOnly() const { return m_StandardOnly; }

	/// The maps of the page of a Standard material, in the order of the rollout
	enum TStandardMap
	{
		StandardMapDiffuse,
		StandardMapOpacity,
		StandardMapSpecular,
		StandardMapCount
	};
	/// The rollout Maps of that page: the switch of each map, the map button of the Diffuse map with its placement
	/// panel (the controls of texture slot 1, which is where a Standard material's Diffuse map is edited), and for
	/// the Opacity and the Specular map what the slot holds.
	NLMTLUI::CRollout *standardMapsRollout() const { return m_StandardMaps.Rollout; }
	NLMTLUI::CRolloutLayout *standardMapsLayout() const { return m_StandardMaps.Layout; }
	QCheckBox *standardMapCheck(TStandardMap map) const;
	NLMTLUI::CMapButton *standardDiffuseButton() const { return m_StandardDiffuse; }
	QWidget *standardPlacementPanel() const { return m_StandardPlacement; }
	/// What the page says the Opacity or the Specular map slot holds
	QString standardMapHolds(TStandardMap map) const;

	NLMTLUI::CRollout *rollout(TRolloutId id) const;
	NLMTLUI::CRolloutLayout *layout(TRolloutId id) const;
	/// The control bound to a key (a parameter, a texmap field of a slot, or a value of a Standard material) on
	/// the page shown: on the page of a Standard material the control of its Maps where the key has one there
	/// (the switches, the map button of the Diffuse map and its placement), else the control of the script's
	/// rollouts, else the control of the Maps (a key only they have); null when none.
	QWidget *control(const NLMTL::CParamKey &key) const;
	/// The control of a key in the Maps of the page of a Standard material, whatever page is shown; null when the
	/// key has none there.
	QWidget *standardMapsControl(const NLMTL::CParamKey &key) const;
	/// How many controls of the script's rollouts are bound to a key.
	int bindingCount(const NLMTL::CParamKey &key) const;
	/// The keys with a control: those of the script's rollouts, and on the page of a Standard material also the
	/// keys only its Maps have (the switch of the Opacity map).
	QVector<NLMTL::CParamKey> boundKeys() const;
	QPushButton *alphaPresetButton(NLMTL::TAlphaPreset preset) const;
	QPushButton *stagePresetButton() const { return m_StagePreset; }
	QWidget *vertexProgramControl() const { return m_VertexProgram; }
	NLMTLUI::CMapButton *mapButton(uint slot) const;
	/// The placement panel of a texture slot, and whether it is open.
	QWidget *placementPanel(uint slot) const;
	bool isPlacementOpen(uint slot) const;
	void setPlacementOpen(uint slot, bool open);
	/// The texture slot the multi bitmap rollout shows; -1 when none.
	int multiBitmapSlot() const { return m_MultiSlot; }
	void setMultiBitmapSlot(int slot);
	QLineEdit *multiFileField(int index) const;
	QPushButton *multiFileGetButton(int index) const;
	/// The menu of the file of an ID of the multi bitmap shown, as it would open now: Clear, Copy and Paste, as those of a map
	/// button. The caller owns it; null when no multi bitmap is shown.
	QMenu *createMultiFileMenu(int index);

	/// Takes every value from the target again.
	void refresh();

signals:
	/// A passing message for the status bar.
	void hint(const QString &text);

private:
	enum TBindingKind
	{
		BindCheck,
		BindSpinner,
		BindColor,
		BindDropDown,
		BindShaderType,
		BindMapButton
	};

	struct SBinding
	{
		NLMTL::CParamKey Key;
		TBindingKind Kind = BindCheck;
		QWidget *Widget = nullptr;
		QWidget *Caption = nullptr;
		/// shown = stored * Factor (percent, degrees)
		double Factor = 1.0;
		/// A float parameter on an integer spinner.
		bool IntegerFloat = false;
		quint64 Gesture = 0;
		/// The value stored when the gesture began, and what the control showed of it: a value the
		/// control shows as it was then (a drag back, a cancel, Reset of the colour selector) is
		/// sent as the stored one, not as the rounded value of the control.
		NLMTL::CParamValue GestureStart;
		double GestureShown = 0.0;
		QColor GestureColour;
		/// The tooltip of the control as it was made (a reason replaces it while the control cannot
		/// be used).
		QString ToolTip;
		/// The control keeps that tooltip: the catalogue's is not about it (a switch of the Maps of a
		/// Standard material).
		bool OwnToolTip = false;
		/// A control of the Maps of a Standard material, not of a rollout of the script.
		bool StandardMaps = false;
	};

	struct SRolloutPanel
	{
		NLMTLUI::CRollout *Rollout = nullptr;
		QWidget *Panel = nullptr;
		NLMTLUI::CRolloutLayout *Layout = nullptr;
	};

	void buildRollouts(NLMTLUI::CRolloutStack *stack, double scale);
	void buildStandardMaps(NLMTLUI::CRolloutStack *stack, double scale);
	/// (suffix: of the names of the controls, the number of the slot in the NeL Textures rollout)
	void buildPlacement(uint slot, NLMTLUI::CRolloutLayout *layout, const QString &suffix);
	void buildMultiBitmap(NLMTLUI::CRolloutLayout *layout);
	int addBinding(const SBinding &binding);
	void connectBinding(int index);
	void connectMapButton(uint slot, NLMTLUI::CMapButton *button);

	void sendEdit(int index, const NLMTL::CParamValue &value, const SInteraction &interaction);
	/// Sends a request to the target with the control it came from, so that a refusal puts that
	/// control back and says why on it.
	void request(QWidget *control, const std::function<void()> &send);
	/// Ends the bursts of wheel notches or keys of the spinners but one (each a step of its own)
	void endBursts(QWidget *except);
	void onEditRefused(const QString &error);
	/// Ends a running Colour Selector session on a swatch of these rollouts (as Close does).
	void finishColourSession();
	NLMTL::CParamValue valueOfSpinner(const SBinding &binding, double shown) const;
	/// The value of a spinner during its gesture: the stored start value while it shows the start.
	NLMTL::CParamValue gestureValueOfSpinner(const SBinding &binding, double shown) const;
	NLMTL::CParamValue gestureValueOfColour(const SBinding &binding, const QColor &colour) const;
	void refreshBinding(const SBinding &binding);
	/// The map buttons that show a slot: the one of the NeL Textures rollout, and for slot 1 the one of the Maps of
	/// a Standard material
	void refreshMapButton(uint slot);
	void refreshMapButtonWidget(NLMTLUI::CMapButton *button, uint slot);
	void refreshStandardMaps();
	/// The map button of a slot on the page shown
	NLMTLUI::CMapButton *shownMapButton(uint slot) const;
	/// What the texts of the page shown call a slot: "Texture 1", or on the page of a Standard material, whose
	/// Diffuse map is held in slot 1, "The Diffuse map"
	QString slotWords(uint slot) const;
	void refreshMultiBitmap();
	void updateEnabled();
	void updatePlacementRows();
	void onParamsChanged(const QVector<NLMTL::CParamKey> &keys);
	void onStateChanged();
	void selectTexture(uint slot, int multiIndex);
	void changeTexture(const STextureChange &change);
	/// The file of an ID of the multi bitmap shown, set or cleared (file empty).
	void changeMultiFile(int index, STextureChange::TKind kind, const QString &file = QString());
	QString resolvedFile(const std::string &authored, QString *error) const;

	QPointer<IMaterialEditTarget> m_Target;
	ITextureChooser *m_Chooser = nullptr;
	TTextureNote m_TextureNote;
	SRolloutPanel m_Rollouts[RolloutCount];
	QVector<SBinding> m_Bindings;
	QHash<NLMTL::CParamKey, int> m_ByKey;
	/// The same for the controls of the Maps of a Standard material
	QHash<NLMTL::CParamKey, int> m_StandardByKey;
	bool m_BuildingStandardMaps = false;
	QPushButton *m_AlphaPresets[3] = { nullptr, nullptr, nullptr };
	QPushButton *m_StagePreset = nullptr;
	QWidget *m_VertexProgram = nullptr;
	NLMTLUI::CMapButton *m_MapButtons[NLMTL::NumTextureSlots];
	QWidget *m_Placements[NLMTL::NumTextureSlots];
	bool m_PlacementOpen[NLMTL::NumTextureSlots];
	int m_MultiSlot = -1;
	QWidget *m_MultiCaption = nullptr;
	QLineEdit *m_MultiFields[NLMTL::NumMultiBitmapFiles];
	QPushButton *m_MultiGet[NLMTL::NumMultiBitmapFiles];
	QPushButton *m_MultiView[NLMTL::NumMultiBitmapFiles];
	quint64 m_DropGesture = 0;
	bool m_RolloutsVisible = true;
	bool m_StandardOnly = false;
	SRolloutPanel m_StandardMaps;
	QCheckBox *m_StandardChecks[StandardMapCount] = { nullptr, nullptr, nullptr };
	NLMTLUI::CMapButton *m_StandardDiffuse = nullptr;
	QWidget *m_StandardPlacement = nullptr;
	NLMTLUI::CElidedLabel *m_StandardHolds[StandardMapCount] = { nullptr, nullptr, nullptr };
	/// The title of the NeL Basic Parameters as the script has it
	QString m_BasicTitle;
	/// The control of the request being sent (a refusal arrives during the send).
	QPointer<QWidget> m_Requesting;
	/// The bursts of the other spinners are being ended (a request of another control)
	bool m_EndingBursts = false;
};

#endif // NL_MATERIAL_EDITOR_MATERIAL_ROLLOUTS_H
