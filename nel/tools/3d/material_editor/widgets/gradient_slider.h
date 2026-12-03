/**
 * \file gradient_slider.h
 * \brief A slider that is a strip of colour: the strip shows what the colour becomes along the slider.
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

#ifndef MTLED_GRADIENT_SLIDER_H
#define MTLED_GRADIENT_SLIDER_H

#include <QVector>
#include <QWidget>

#include "widgets/interaction.h"

namespace NLMTLUI {

/// A slider for a value from 0 to 255 whose groove is a colour gradient (the sliders of the colour selector). A
/// horizontal one has 0 on the left, a vertical one 0 at the bottom and 255 at the top. A small triangle under (or beside)
/// the strip marks the value. The signals follow the convention of interaction.h: a drag is a gesture, a key is a
/// single change.
class CGradientSlider : public QWidget
{
	Q_OBJECT

public:
	explicit CGradientSlider(Qt::Orientation orientation = Qt::Horizontal, QWidget *parent = nullptr);

	Qt::Orientation orientation() const { return m_Orientation; }

	int value() const { return m_Value; }
	/// Sets the value without a signal
	void setValue(int value);

	/// The colours along the slider, indexed by value (0 .. 255; any number of entries of two or more is stretched)
	void setGradient(const QVector<QRgb> &colors);
	QVector<QRgb> gradient() const { return m_Colors; }

	/// The strip the colour is drawn in, in widget coordinates
	QRect stripRect() const;
	/// The value at a position of the widget (limited to the strip)
	int valueAt(const QPoint &pos) const;
	/// The position of the centre of the marker of a value along the slider axis
	int positionOf(int value) const;

	bool isInteracting() const { return m_Phase.active(); }

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	void interactionStarted();
	void valueChanging(int value);
	void interactionFinished(bool committed);
	void valueEdited(int value);

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;

private:
	int margin() const;
	int markerSize() const;
	void changeTo(int value);
	void cancelGesture();

	Qt::Orientation m_Orientation;
	QVector<QRgb> m_Colors;
	int m_Value = 0;
	int m_StartValue = 0;
	CInteractionPhase m_Phase;
};

} // namespace NLMTLUI

#endif // MTLED_GRADIENT_SLIDER_H
