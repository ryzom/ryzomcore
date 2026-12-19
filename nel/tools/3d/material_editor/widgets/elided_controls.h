/**
 * \file elided_controls.h
 * \brief A check box and a push button whose text is cut with an ellipsis instead of being clipped.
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

#ifndef MTLED_ELIDED_CONTROLS_H
#define MTLED_ELIDED_CONTROLS_H

#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>

namespace NLMTLUI {

/// A check box that cuts its text with an ellipsis when the box is narrower than the text (the rollouts give a control
/// the width of its column, and the old panels cut the text of what did not fit). The tooltip shows the whole text
/// while it is cut, unless a tooltip was set.
class CElidedCheckBox : public QCheckBox
{
public:
	explicit CElidedCheckBox(const QString &text, QWidget *parent = nullptr);

	/// \return true when the text does not fit the width of the box and is shown cut
	bool isElided() const;
	/// Where the text is cut: at its end (the default), or in its middle for names that differ at their end.
	void setElideMode(Qt::TextElideMode mode);
	Qt::TextElideMode elideMode() const { return m_ElideMode; }
	/// The text as the box shows it at its width: whole, or cut with an ellipsis.
	QString shownText() const;

	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;
	bool event(QEvent *event) override;

private:
	Qt::TextElideMode m_ElideMode = Qt::ElideRight;
};

/// A push button that cuts its text with an ellipsis instead of clipping it
class CElidedPushButton : public QPushButton
{
public:
	explicit CElidedPushButton(const QString &text, QWidget *parent = nullptr);

	bool isElided() const;

	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent *event) override;
	bool event(QEvent *event) override;
};

/// A drop-down that cuts the text of its current item with an ellipsis instead of clipping it (six lists in a row of
/// a slot rollout are narrower than their items; the opened list shows them whole). The tooltip shows the whole item
/// while it is cut, unless a tooltip was set.
class CElidedComboBox : public QComboBox
{
public:
	explicit CElidedComboBox(QWidget *parent = nullptr);

	bool isElided() const;

protected:
	void paintEvent(QPaintEvent *event) override;
	bool event(QEvent *event) override;

private:
	int textWidth() const;
};

} // namespace NLMTLUI

#endif // MTLED_ELIDED_CONTROLS_H
