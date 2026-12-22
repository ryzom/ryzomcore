/**
 * \file rollout_layout.h
 * \brief The flow layout of the scripting language of the old tooling, for the panels of the material editor.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
 *
 * The NeL Material script positions nothing by pixel. It lists controls in order, with the attributes `across`,
 * `align`, `width`, `height`, `offset` and `group`, and the scripting language of the modelling program flows them. A
 * panel built here from the same list in the same order comes out arranged the same way, at the width of the legacy
 * rollouts (328 pixels at 100 % scale). The widths and heights of the controls are in the legacy pixel scale and are
 * multiplied by the scale of the display.
 *
 * THE RULES. "Exact" means taken from the script and the documented behaviour of the language; "reconstruction"
 * means the language does not document it and these numbers and choices are this library's, made to give the
 * arrangement of the old panels and to be changed in one place (CRolloutLayout::SMetrics).
 *
 * Rows
 *  1. (exact) Controls flow top to bottom in the order they are added. A control with `across: N` starts a row of
 *     N columns that it fills with the next N - 1 controls; every other control is a row of its own. A group ends a
 *     row that is not yet full. A row of fewer controls than its `across` keeps the N columns.
 *  2. (exact) A row is as high as its highest control; the rows are separated by a vertical gap.
 *  3. (reconstruction) The gap between rows is 4, between the columns of a row 4. Margin of the panel on all sides 4.
 *  4. (reconstruction) The controls of a row are centred on the row's height.
 *
 * Columns (the cells of a row)
 *  5. (exact) The N columns of a row have equal widths. A control sits in its column according to `align`: #left at
 *     the left edge of the column, #center in the middle, #right at the right edge. The default is #left.
 *  6. (reconstruction) Column widths are (row width - gaps) / N; the integer remainder goes to the last columns, so
 *     the widths differ by at most one pixel.
 *  7. (exact) A control with `width` is that wide; `height` sets its height (the height of a colour picker or a
 *     button; a drop-down list ignores it, as in the language, where it is the number of lines of the opened list).
 *  8. (reconstruction) A control without `width` is as wide as its content (a label, a check box), or fills its
 *     column (spinner, colour picker, drop-down list, button, map button, radio buttons, custom widget).
 *  9. (reconstruction) The unit of a spinner or a colour picker is its caption on the left and the field after it;
 *     `width` is the width of the field and the unit is right aligned as a whole. The caption of a drop-down list
 *     and of radio buttons is above the control.
 * 10. (reconstruction) When a control is wider than its column (a label of 200 pixels in a column of 77) the language
 *     lets it overflow. Here a row is first tried with the controls aligned in equal columns; a control that does not
 *     fit overflows toward the free side (a left aligned one to the right, a right aligned one to the left, a centred
 *     one both ways) as long as it keeps two pixels from its neighbours and stays inside the row ("overflow").
 *     When that is not possible (the "Texture N" rows: a 110 pixel check box, a 160 pixel map button and a check box
 *     in three columns of 104) the equal columns are given up for this row and the controls are packed in order from
 *     the left, a gap apart; a run of right aligned controls at the end of the row sits at the right edge; the
 *     controls that fill their column share the width that is left; when the controls do not fit at all, labels and
 *     then check boxes without a width give up width first (their text is cut with an ellipsis), then the others.
 *     The mode a row ended up in is recorded in its placements.
 *
 * Groups
 * 11. (exact) `group "x" ( ... )` draws a captioned box around the controls inside it, which flow as in a panel of
 *     their own width; `across` inside a group divides the width of the group.
 * 12. (reconstruction) The controls are inset 6 from the sides of the box, 5 from the bottom, and start a caption
 *     height and 3 below the top edge.
 *
 * Default sizes at 100 % (reconstruction, from the controls of the old dialogs): label, check box, radio button 15;
 * spinner and colour picker 16; drop-down list 21 under a caption row of 15; button and map button 24. Every height is
 * at least what the font needs. The panel is `LegacyWidth` wide; a panel can be given another width (rolloutWidth).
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

#ifndef MTLED_ROLLOUT_LAYOUT_H
#define MTLED_ROLLOUT_LAYOUT_H

#include <memory>
#include <vector>

#include <QColor>
#include <QHash>
#include <QLayout>
#include <QList>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>

#include "widgets/spinner.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QPushButton;
class QRadioButton;

namespace NLMTLUI {

class CColorSwatch;
class CElidedLabel;
class CGroupBox;
class CMapButton;

/// The attributes of a control in the script: `across`, `align`, `width`, `height`, `offset`. The sizes are in the
/// legacy pixel scale. Written as a chain: `attrs().across(3).right().width(70)`.
struct SAttrs
{
	enum TAlign
	{
		AlignDefault,
		AlignLeft,
		AlignCenter,
		AlignRight
	};

	int Across = 1;
	TAlign Align = AlignDefault;
	int Width = -1;
	int Height = -1;
	int OffsetX = 0;
	int OffsetY = 0;

	SAttrs &across(int columns)
	{
		Across = columns;
		return *this;
	}
	SAttrs &left()
	{
		Align = AlignLeft;
		return *this;
	}
	SAttrs &center()
	{
		Align = AlignCenter;
		return *this;
	}
	SAttrs &right()
	{
		Align = AlignRight;
		return *this;
	}
	SAttrs &width(int pixels)
	{
		Width = pixels;
		return *this;
	}
	SAttrs &height(int pixels)
	{
		Height = pixels;
		return *this;
	}
	SAttrs &offset(int x, int y)
	{
		OffsetX = x;
		OffsetY = y;
		return *this;
	}
};

/// Leaves the wheel over a control that has not the focus to the panel it is in, which scrolls, as every drop-down list of a
/// rollout does: a scroll over the panel changes no value on its way.
void leaveWheelToPanel(QWidget *control);

/// A new attribute set to chain on
inline SAttrs attrs()
{
	return SAttrs();
}

/// `range:[min,max,value] type: scale:` of a script spinner
struct SSpinnerSpec
{
	CSpinner::TKind Kind = CSpinner::Float;
	double Minimum = 0.0;
	double Maximum = 100.0;
	double Value = 0.0;
	double Scale = 1.0;
	/// -1: as many as the scale needs
	int Decimals = -1;

	static SSpinnerSpec integer(int minimum, int maximum, int value, int scale = 1);
	static SSpinnerSpec floating(double minimum, double maximum, double value, double scale, int decimals = -1);
};

/// The radio buttons the builder made
struct SRadioButtons
{
	QButtonGroup *Group = nullptr;
	QList<QRadioButton *> Buttons;
};

/// The layout of one rollout. Build it with the add functions in the order of the script; the widgets are created
/// and owned by the panel the layout belongs to. See the header of this file for the rules.
class CRolloutLayout : public QLayout
{
	Q_OBJECT

public:
	/// The width of a rollout of the old tooling in pixels at 100 % scale
	static const int LegacyWidth = 328;

	enum TKind
	{
		KindLabel,
		KindCheckBox,
		KindRadioButtons,
		KindSpinner,
		KindColor,
		KindDropDown,
		KindButton,
		KindMapButton,
		KindWidget
	};

	/// How a row was arranged (rule 10)
	enum TMode
	{
		ModeColumns, ///< every control fits its column
		ModeOverflow, ///< columns, with controls that reach into free space beside their column
		ModePacked ///< no columns: the controls follow each other
	};

	/// The metrics of the arrangement at the scale of the layout (pixels of the screen)
	struct SMetrics
	{
		int Margin = 0;
		int RowGap = 0;
		int ColumnGap = 0;
		int MinSeparation = 0;
		int GroupInsetX = 0;
		int GroupInsetTop = 0; ///< below the caption
		int GroupInsetBottom = 0;
		int LabelHeight = 0;
		int CheckHeight = 0;
		int SpinnerHeight = 0;
		int ColorHeight = 0;
		int DropDownHeight = 0;
		int DropDownCaptionHeight = 0;
		int DropDownCaptionGap = 0;
		int ButtonHeight = 0;
		int MapButtonHeight = 0;
		int CaptionGap = 0; ///< between the caption of a spinner or colour picker and its field
		int RadioRowGap = 0;
		int MinFieldWidth = 0;
		int MinTextWidth = 0;
	};

	/// Where a control ended up
	struct SPlacement
	{
		QString Id;
		TKind Kind = KindLabel;
		int Row = 0; ///< running number of the row over the whole panel
		int Column = 0;
		int Columns = 1;
		int GroupIndex = -1; ///< index into groups(), -1 outside of groups
		TMode Mode = ModeColumns;
		SAttrs::TAlign Align = SAttrs::AlignLeft;
		QRect Rect; ///< the control with its caption
		QRect ControlRect; ///< the widget
		QRect CaptionRect; ///< the caption beside or above the control; empty without one
		QRect ColumnRect; ///< the column of the row the control was assigned
		QRect InnerRect; ///< the row's area: the width of the panel or of the group the control is in, less the insets
		QRect RowRect; ///< the row with its full height
	};

	struct SGroupPlacement
	{
		QString Title;
		QRect Rect;
		int Parent = -1; ///< index of the group this one is in
	};

	/// \param parent the panel the layout is installed on
	/// \param scale the scale of the display (1.0 is 100 %); with 0 or less the logical dots per inch of the panel's
	///        screen divided by 96
	explicit CRolloutLayout(QWidget *parent, double scale = 0.0);
	~CRolloutLayout() override;

	double scale() const { return m_Scale; }
	void setScale(double scale);
	const SMetrics &metrics() const { return m_Metrics; }

	/// The width of the panel; the legacy width times the scale unless it was set
	int rolloutWidth() const;
	void setRolloutWidth(int pixels);

	/// With fill width on, the panel takes the width it is given (a wider side bar shows the longer texts of the script
	/// uncut) and is as high as its rows need at that width; rolloutWidth() is then its minimum width. Off (the
	/// default), the panel has the fixed size of the arrangement at rolloutWidth().
	void setFillWidth(bool fill);
	bool fillWidth() const { return m_FillWidth; }

	/// A collapsed control is left out of the arrangement, as if it was not there, and hidden with its caption (a panel
	/// that opens under a row). A control that is only hidden keeps its place, as in the script.
	void setCollapsed(const QString &id, bool collapsed);
	bool isCollapsed(const QString &id) const;

	/// \name Builder: add controls in the order of the script. Each returns the widget it created.
	///@{
	CElidedLabel *addLabel(const QString &id, const QString &text, const SAttrs &a = SAttrs());
	QCheckBox *addCheckBox(const QString &id, const QString &label, const SAttrs &a = SAttrs());
	CSpinner *addSpinner(const QString &id, const QString &caption, const SSpinnerSpec &spec, const SAttrs &a = SAttrs());
	CColorSwatch *addColorSwatch(const QString &id, const QString &caption, const QColor &color, const SAttrs &a = SAttrs());
	QComboBox *addDropDown(const QString &id, const QString &caption, const QStringList &items, const SAttrs &a = SAttrs());
	CMapButton *addMapButton(const QString &id, const SAttrs &a = SAttrs());
	QPushButton *addButton(const QString &id, const QString &text, const SAttrs &a = SAttrs());
	SRadioButtons addRadioButtons(const QString &id, const QString &caption, const QStringList &items, int columns = 1, const SAttrs &a = SAttrs());
	/// Any other widget; the layout takes it over as a child of the panel
	QWidget *addWidget(const QString &id, QWidget *widget, const SAttrs &a = SAttrs());
	/// Opens a group box around the controls that follow, until endGroup()
	CGroupBox *beginGroup(const QString &title, const QString &id = QString());
	void endGroup();
	///@}

	/// The widget added with this id, null when there is none
	QWidget *widget(const QString &id) const { return m_ById.value(id); }
	template <class T>
	T *find(const QString &id) const
	{
		return qobject_cast<T *>(widget(id));
	}
	/// The caption label of a spinner, colour picker, drop-down list or radio buttons
	CElidedLabel *caption(const QString &id) const;
	QStringList ids() const { return m_Order; }

	/// \name The arrangement as computed for the current width
	///@{
	QVector<SPlacement> placements() const;
	QVector<SGroupPlacement> groups() const;
	SPlacement placement(const QString &id) const;
	int rowCount() const;
	///@}

	// QLayout
	void addItem(QLayoutItem *item) override;
	int count() const override;
	QLayoutItem *itemAt(int index) const override;
	QLayoutItem *takeAt(int index) override;
	QSize sizeHint() const override;
	QSize minimumSize() const override;
	bool hasHeightForWidth() const override;
	int heightForWidth(int width) const override;
	void setGeometry(const QRect &rect) override;
	void invalidate() override;

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	struct SNode;
	struct SCell;

	SNode *newNode(TKind kind, const QString &id, const SAttrs &a);
	SNode *findNode(const QString &id) const;
	void registerWidget(const QString &id, QWidget *widget);
	QWidget *adopt(QWidget *widget);
	void computeLayout(int totalWidth) const;
	int layoutList(const std::vector<std::unique_ptr<SNode>> &nodes, int left, int width, int top, int groupIndex) const;
	int layoutGroup(SNode *group, int left, int width, int top, int parentGroup) const;
	int layoutRow(const std::vector<SNode *> &row, int columns, int left, int width, int top, int groupIndex) const;
	SCell measure(SNode *node) const;
	void placeNode(SNode *node, const SCell &cell, const QRect &unit) const;
	void forget(QWidget *widget);
	void applyGeometry(const std::vector<std::unique_ptr<SNode>> &nodes, const QPoint &origin) const;
	int scaled(int pixels) const;

	double m_Scale = 1.0;
	int m_RolloutWidth = 0;
	bool m_FillWidth = false;
	SMetrics m_Metrics;

	std::vector<std::unique_ptr<SNode>> m_Roots;
	std::vector<SNode *> m_GroupStack;
	QHash<QString, QWidget *> m_ById;
	QStringList m_Order;
	QList<QLayoutItem *> m_Items;

	mutable bool m_Valid = false;
	mutable int m_ComputedWidth = -1;
	mutable int m_ComputedHeight = 0;
	mutable int m_RowCounter = 0;
	mutable QVector<SPlacement> m_Placements;
	mutable QVector<SGroupPlacement> m_GroupPlacements;
};

} // namespace NLMTLUI

#endif // MTLED_ROLLOUT_LAYOUT_H
