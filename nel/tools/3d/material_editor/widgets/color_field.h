/**
 * \file color_field.h
 * \brief The hue by blackness field and the two-part swatch of the colour selector.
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

#ifndef MTLED_COLOR_FIELD_H
#define MTLED_COLOR_FIELD_H

#include <QColor>
#include <QImage>
#include <QWidget>

#include "widgets/interaction.h"

namespace NLMTLUI {

/// The large field of the colour selector: the hue runs along the horizontal axis (0 on the left, 255 on the right)
/// and the blackness down the vertical axis (0 at the top, 255 at the bottom, where every hue is black). The colours
/// shown are those of the current whiteness, which the strip beside the field sets. A cross hair marks the colour.
/// Press and drag moves the cross hair; Escape during the drag puts it back.
class CColorField : public QWidget
{
	Q_OBJECT

public:
	explicit CColorField(QWidget *parent = nullptr);

	int hue() const { return m_Hue; }
	int blackness() const { return m_Blackness; }
	int whiteness() const { return m_Whiteness; }

	/// Moves the cross hair without a signal
	void setPosition(int hue, int blackness);
	/// Sets the whiteness the field is drawn with, without a signal
	void setWhiteness(int whiteness);

	/// The area the colours are drawn in, in widget coordinates
	QRect fieldRect() const;
	/// The point of the cross hair for a hue and a blackness
	QPoint positionOf(int hue, int blackness) const;
	/// The hue and blackness under a point of the widget (limited to the field)
	void valuesAt(const QPoint &pos, int &hue, int &blackness) const;
	/// The colours as they are drawn, at the size of the field
	QImage fieldImage() const;

	bool isInteracting() const { return m_Phase.active(); }

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	void interactionStarted();
	/// The cross hair moved because of the user
	void positionChanging(int hue, int blackness);
	void interactionFinished(bool committed);

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;

private:
	void moveTo(const QPoint &pos);
	void renderField() const;

	int m_Hue = 0;
	int m_Blackness = 0;
	int m_Whiteness = 0;
	int m_StartHue = 0;
	int m_StartBlackness = 0;
	CInteractionPhase m_Phase;
	mutable QImage m_Image;
	mutable QSize m_ImageSize;
	mutable int m_ImageWhiteness = -1;
};

/// The swatch under the field: the colour as it is now on the left, the colour the dialog opened with on the right.
/// A click on the original colour asks for it back.
class CColorCompare : public QWidget
{
	Q_OBJECT

public:
	explicit CColorCompare(QWidget *parent = nullptr);

	QColor newColor() const { return m_New; }
	QColor originalColor() const { return m_Original; }
	void setNewColor(const QColor &color);
	void setOriginalColor(const QColor &color);

	/// The two halves of the swatch, in widget coordinates
	QRect newRect() const;
	QRect originalRect() const;

	QSize sizeHint() const override;

signals:
	/// The user clicked the original colour
	void originalClicked();

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;

private:
	QRect swatchRect() const;

	QColor m_New = Qt::black;
	QColor m_Original = Qt::black;
};

} // namespace NLMTLUI

#endif // MTLED_COLOR_FIELD_H
