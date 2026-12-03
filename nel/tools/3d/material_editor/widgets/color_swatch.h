/**
 * \file color_swatch.h
 * \brief The framed colour rectangle of the rollouts: click to edit, drag to copy or swap.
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

#ifndef MTLED_COLOR_SWATCH_H
#define MTLED_COLOR_SWATCH_H

#include <QColor>
#include <QPoint>
#include <QPointer>
#include <QWidget>

#include "widgets/interaction.h"

class QMimeData;

namespace NLMTLUI {

/// A rectangle filled with a colour inside a sunken frame. A click opens the colour selector for the swatch (one
/// dialog, shared and retargeted; see CColorSelectorDialog). Dragging a swatch onto another copies its colour; with
/// Shift held at the drop the two swap colours. A colour dragged from another program (the colour mime type) is
/// copied too.
///
/// Signals (interaction.h):
///  - While the colour selector edits the swatch, the whole session is one gesture: interactionStarted() when the
///    selector takes the swatch, valueChanging(color) for every change the user makes in the selector, and
///    interactionFinished(true) when the selector is closed or moves to another swatch. The application therefore
///    gets one undo step for the session.
///  - A drop is a single change: valueEdited(color) on the swatch that receives the colour, and on the one that gave
///    it when the colours are swapped. dropStarted() comes before and dropFinished() after those, so that the
///    application can make a swap one undo step.
///  - colorChanged(color) is the plain "the colour is now this" notification of every change, whoever made it,
///    including setColor(): for views that follow the colour.
class CColorSwatch : public QWidget
{
	Q_OBJECT

public:
	explicit CColorSwatch(QWidget *parent = nullptr);
	~CColorSwatch() override;

	QColor color() const { return m_Color; }
	/// Sets the colour from the application: colorChanged() is emitted, none of the edit signals. The alpha of the
	/// colour is ignored.
	void setColor(const QColor &color);

	/// What the swatch is the colour of ("Ambient"): it names the swatch in the title of the colour selector
	QString label() const { return m_Label; }
	void setLabel(const QString &label) { m_Label = label; }

	/// With false a click only emits clicked(), and the application opens whatever it wants
	bool opensSelectorOnClick() const { return m_OpensSelector; }
	/// The swatch stands for several values that differ: it is drawn hatched over the color it has (the first of
	/// them) until setMixed(false); neither setColor nor an edit ends it (the application says when the values are one).
	bool isMixed() const { return m_Mixed; }
	void setMixed(bool mixed);
	void setOpensSelectorOnClick(bool opens) { m_OpensSelector = opens; }

	/// \return true while the colour selector edits this swatch
	bool isBeingEdited() const { return m_Phase.active(); }

	/// The data a drag of this swatch carries. This swatch becomes the drag source that a following drop can swap
	/// with. The caller owns the data. (A drag started by the mouse does exactly this; tests do it directly.)
	QMimeData *createDragData();

	QSize sizeHint() const override;

signals:
	void interactionStarted();
	void valueChanging(const QColor &color);
	void interactionFinished(bool committed);
	void valueEdited(const QColor &color);

	void colorChanged(const QColor &color);
	void clicked();
	void dropStarted(NLMTLUI::CColorSwatch *source, bool swap);
	void dropFinished();

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void dragEnterEvent(QDragEnterEvent *event) override;
	void dragMoveEvent(QDragMoveEvent *event) override;
	void dropEvent(QDropEvent *event) override;

private:
	friend class CColorSelectorDialog;

	void beginDialogEdit();
	void changeFromDialog(const QColor &color);
	void endDialogEdit(bool committed);

	void openSelector();
	void startDrag();
	bool acceptsDrop(const QMimeData *data) const;

	QColor m_Color = Qt::black;
	QString m_Label;
	bool m_OpensSelector = true;
	bool m_Mixed = false;
	CInteractionPhase m_Phase;
	bool m_Pressed = false;
	QPoint m_PressPos;
};

} // namespace NLMTLUI

#endif // MTLED_COLOR_SWATCH_H
