/**
 * \file color_selector_dialog.h
 * \brief The colour selector: the legacy modeless colour dialog, retargeted at the swatch that was clicked.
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

#ifndef MTLED_COLOR_SELECTOR_DIALOG_H
#define MTLED_COLOR_SELECTOR_DIALOG_H

#include <QColor>
#include <QDialog>
#include <QPointer>

#include "widgets/color_math.h"

class QLabel;
class QPushButton;

namespace NLMTLUI {

class CColorCompare;
class CColorField;
class CColorSwatch;
class CGradientSlider;
class CSpinner;

/// The colour selector of the modelling program's versions 9, 2008 and 2010 as far as it is known (the 9 / 2008 form
/// with the buttons Reset and Close; the 2010 form has OK and Cancel instead):
///
///  - left: the hue (horizontal) by blackness (vertical) field with its cross hair, and the whiteness strip beside it;
///  - right: the sliders Red, Green, Blue, each a strip that shows the colour the slider makes, with a spinner 0..255
///    behind it, then the same for Hue, Sat, Value;
///  - below: the two-part swatch (the new colour, the colour the dialog opened with; a click on the original takes it
///    back) and the buttons Reset (back to the opening colour) and Close.
///
/// The dialog is modeless and there is one of them: a click on a swatch calls edit(), which points the dialog at that
/// swatch and shows it, or moves it from the swatch it edited before. Every change made in the dialog reaches the
/// swatch at once (CColorSwatch::valueChanging()), so the material and the viewport follow. The swatch's interaction
/// lasts from edit() until the dialog is closed or retargeted: the application gets one gesture for the session.
/// Reset and the original swatch put the opening colour back; they are changes inside that session.
class CColorSelectorDialog : public QDialog
{
	Q_OBJECT

public:
	explicit CColorSelectorDialog(QWidget *parent = nullptr);
	~CColorSelectorDialog() override;

	/// The dialog the swatches of a window share: it is created at the first call, with the parent given then, and
	/// lives as long as that parent
	static CColorSelectorDialog *shared(QWidget *parent);
	/// That dialog when it was made; null before (it is not made here)
	static CColorSelectorDialog *current();

	/// Points the dialog at a swatch ("Color Selector: <label>") and shows it. A swatch the dialog edited before is
	/// finished first. The colour the swatch has now is the colour Reset returns to.
	void edit(CColorSwatch *swatch);

	/// The swatch being edited; null when none is
	CColorSwatch *target() const { return m_Target; }

	/// The colour shown now, and the colour the dialog opened with
	QColor color() const;
	QColor originalColor() const { return m_Original; }

	/// Sets the colour from outside the user's hands (an undo while the dialog is open, a script). It reaches the swatch
	/// as any other change and emits colorChanged().
	void setColor(const QColor &color);

	/// Puts the colour the dialog opened with back
	void reset();

	/// \name The parts, for tests and for a shell that wants to place them
	///@{
	CColorField *field() const { return m_Field; }
	CGradientSlider *whitenessStrip() const { return m_Whiteness; }
	/// 0 Red, 1 Green, 2 Blue, 3 Hue, 4 Sat, 5 Value
	CGradientSlider *slider(int index) const { return m_Sliders[index]; }
	CSpinner *spinner(int index) const { return m_Spinners[index]; }
	CColorCompare *compare() const { return m_Compare; }
	QPushButton *resetButton() const { return m_ResetButton; }
	QPushButton *closeButton() const { return m_CloseButton; }
	///@}

	/// The colour model the widgets show (RGB, HSV, HBW kept consistent)
	const ColorMath::CColorModel &model() const { return m_Model; }

signals:
	/// Every change of the colour made in the dialog (or by setColor), live
	void colorChanged(const QColor &color);

protected:
	void done(int result) override;

private slots:
	void onChannel(int index, int value);
	void onFieldMoved(int hue, int blackness);
	void onWhiteness(int value);
	void onTargetColorChanged(const QColor &color);

private:
	void buildUi();
	void connectSlider(int index);
	/// Shows the model in every part
	void refresh();
	/// Passes the colour of the model on: to the swatch and to the listeners
	void publish();
	void finishSession();
	void updateTitle();

	ColorMath::CColorModel m_Model;
	QColor m_Original = Qt::black;
	QPointer<CColorSwatch> m_Target;
	bool m_Refreshing = false;
	bool m_Publishing = false;

	CColorField *m_Field = nullptr;
	CGradientSlider *m_Whiteness = nullptr;
	CGradientSlider *m_Sliders[6] = { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
	CSpinner *m_Spinners[6] = { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
	CColorCompare *m_Compare = nullptr;
	QPushButton *m_ResetButton = nullptr;
	QPushButton *m_CloseButton = nullptr;
};

} // namespace NLMTLUI

#endif // MTLED_COLOR_SELECTOR_DIALOG_H
