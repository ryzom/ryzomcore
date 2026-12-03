/**
 * \file elided_label.h
 * \brief A one line label that cuts its text with an ellipsis instead of growing the panel.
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

#ifndef MTLED_ELIDED_LABEL_H
#define MTLED_ELIDED_LABEL_H

#include <QWidget>

namespace NLMTLUI {

/// A label for one line of text that is cut with an ellipsis when the widget is narrower than the text. Its
/// minimum size is small, so a layout can shrink it; its size hint is the full text. The tooltip shows the whole text
/// while it is cut (unless a tooltip was set).
class CElidedLabel : public QWidget
{
	Q_OBJECT

public:
	explicit CElidedLabel(const QString &text = QString(), QWidget *parent = nullptr);

	QString text() const { return m_Text; }
	void setText(const QString &text);

	Qt::TextElideMode elideMode() const { return m_ElideMode; }
	void setElideMode(Qt::TextElideMode mode);

	Qt::Alignment alignment() const { return m_Alignment; }
	void setAlignment(Qt::Alignment alignment);

	/// \return true when the text does not fit the current width and is shown cut
	bool isElided() const;

	/// \return the text as it is drawn at the current width
	QString displayedText() const;

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;
	bool event(QEvent *event) override;

private:
	QString m_Text;
	Qt::TextElideMode m_ElideMode = Qt::ElideRight;
	Qt::Alignment m_Alignment = Qt::AlignLeft | Qt::AlignVCenter;
};

} // namespace NLMTLUI

#endif // MTLED_ELIDED_LABEL_H
