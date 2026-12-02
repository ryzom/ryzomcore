/**
 * \file spinner.h
 * \brief The legacy spinner: a numeric field with a narrow pair of arrows that also drag.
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

#ifndef MTLED_SPINNER_H
#define MTLED_SPINNER_H

#include <QTimer>
#include <QWidget>

#include "widgets/interaction.h"

class QLineEdit;

namespace NLMTLUI {

/// The spinner of the old material editor: a field showing the number and, on its right, two small arrows.
///
///  - A click on an arrow steps the value once (the step is the `scale` of the script's spinner); holding the button
///    repeats the step.
///  - Dragging up or down from an arrow changes the value continuously, one step per pixel. Ctrl makes a pixel a
///    tenth of a step (fine), Alt a hundredth (finer). Escape during the drag puts the value from before the drag back.
///  - A right click on the arrows sets the minimum.
///  - The wheel steps the value while the spinner has the focus; otherwise it scrolls the panel the spinner is in.
///  - A number typed into the field is taken at Enter, Tab or when the focus leaves. A text that is not a number is
///    replaced by the current value. Up and Down (Page Up and Page Down ten times as far) in the field step the value.
///
/// The signals follow the convention of interaction.h: a drag or a hold on the arrows is a gesture (started, changing,
/// finished), and so is a burst of wheel notches and key steps: it starts with the first of them and ends after a
/// pause of burstPause() without another, when the focus leaves, when the arrows, the field or another control are
/// used (finishBurst), or with Escape, which puts the value from before the burst back. A typed value and a reset
/// are single `valueEdited` changes.
/// An integer spinner shows whole numbers and never steps by less than 1.
class CSpinner : public QWidget
{
	Q_OBJECT
	Q_PROPERTY(double value READ value WRITE setValue)

public:
	enum TKind
	{
		Float,
		Integer
	};

	/// Fraction of a step per pixel of a drag with Ctrl held
	static constexpr double FineFactor = 0.1;
	/// Fraction of a step per pixel of a drag with Alt held
	static constexpr double FinerFactor = 0.01;

	explicit CSpinner(QWidget *parent = nullptr);

	TKind kind() const { return m_Kind; }
	/// An integer spinner has no decimals
	void setKind(TKind kind);

	double minimum() const { return m_Minimum; }
	double maximum() const { return m_Maximum; }
	void setRange(double minimum, double maximum);

	/// The amount of one step: of a click on an arrow, of a pixel of a drag, of a wheel notch
	double singleStep() const { return m_SingleStep; }
	void setSingleStep(double step);

	/// The number of decimals the field shows (a float spinner)
	int decimals() const { return m_Decimals; }
	void setDecimals(int decimals);

	double value() const { return m_Value; }
	int intValue() const { return int(m_Value < 0 ? m_Value - 0.5 : m_Value + 0.5); }
	/// Sets the value from the application. It is limited to the range and emits none of the edit signals; the spinner
	/// is no longer mixed.
	void setValue(double value);
	/// The spinner stands for several values that differ (setValue gave it the first of them): the field shows no number,
	/// the arrows, a drag and the keys start from that value, and a number typed is an edit even when it is that value.
	/// An edit, or setValue, ends it.
	bool isMixed() const { return m_Mixed; }
	void setMixed(bool mixed);

	/// The text field, for the application to give the focus to
	QLineEdit *lineEdit() const { return m_Edit; }

	/// The two arrows of the right edge, in widget coordinates
	QRect upArrowRect() const;
	QRect downArrowRect() const;
	QRect arrowRect() const;

	/// \return true while a gesture (a drag, a hold on an arrow, a burst of wheel notches or key steps) runs
	bool isInteracting() const { return m_Phase.active(); }
	/// \return true while a burst of wheel notches or key steps runs
	bool isInBurst() const { return m_Burst; }
	/// Ends a burst of wheel notches or key steps now (kept); nothing when none runs. The application calls it when
	/// another control is used.
	void finishBurst();
	/// The pause after which a burst ends, in milliseconds
	int burstPause() const { return m_BurstPauseMs; }
	void setBurstPause(int milliseconds);
	/// The pause of a burst for the spinners made from now on (tests shorten it)
	static void setDefaultBurstPause(int milliseconds);
	static int defaultBurstPause();

	/// The delay before a held arrow repeats, and the time between repeats, in milliseconds
	void setRepeatTiming(int delayMs, int intervalMs);

	/// The fraction of a step that a pixel of a drag, a click or a notch of the wheel is worth with the modifiers held
	static double modifierFactor(Qt::KeyboardModifiers modifiers);

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	void interactionStarted();
	void valueChanging(double value);
	void interactionFinished(bool committed);
	void valueEdited(double value);

protected:
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void wheelEvent(QWheelEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void changeEvent(QEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
	void onTextEdited();
	void onRepeat();

private:
	double normalised(double value) const;
	QString formatted(double value) const;
	void updateText();
	void setValueInternal(double value);
	/// The step of one click or notch with the factor of the modifiers
	double stepAmount(double factor) const;
	/// Moves the value one step; \return true when it changed
	bool stepBy(int direction, double factor);
	void commitText();
	void beginGesture();
	void endGesture(bool committed);
	void cancelGesture();
	void applyDrag(int y, Qt::KeyboardModifiers modifiers);
	/// A wheel notch or a key step: one step of the burst, which starts with it when none runs
	void burstStep(int direction, double factor);

	QLineEdit *m_Edit = nullptr;
	QTimer m_RepeatTimer;
	QTimer m_BurstTimer;
	CInteractionPhase m_Phase;
	bool m_Burst = false;
	int m_BurstPauseMs = 600;

	TKind m_Kind = Float;
	double m_Minimum = 0.0;
	double m_Maximum = 100.0;
	double m_SingleStep = 1.0;
	int m_Decimals = 2;
	double m_Value = 0.0;
	bool m_TextDirty = false;
	bool m_Mixed = false;

	int m_RepeatDelayMs = 400;
	int m_RepeatIntervalMs = 70;

	// state of the gesture
	int m_PressedArrow = 0; ///< 1 up, -1 down, 0 none
	bool m_Dragging = false;
	bool m_Cancelled = false; ///< the gesture was cancelled with Escape: the rest of the mouse events do nothing
	int m_PressY = 0;
	int m_AnchorY = 0;
	double m_AnchorValue = 0.0;
	double m_StartValue = 0.0;
	double m_LastFactor = 1.0;
	Qt::KeyboardModifiers m_Modifiers;
	int m_WheelRemainder = 0;
};

} // namespace NLMTLUI

#endif // MTLED_SPINNER_H
