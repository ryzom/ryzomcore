/**
 * \file spinner.cpp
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

#include "widgets/spinner.h"

#include <algorithm>
#include <cmath>

#include <QFocusEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygon>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QStyle>
#include <QWheelEvent>

#include "widgets/qt_compat.h"

namespace NLMTLUI {

namespace {

/// Pixels the pointer has to move from the press before the press is a drag and no longer a hold
const int s_DragThreshold = 2;

/// The pause that ends a burst of wheel notches or key steps
int s_BurstPauseMs = 600;

/// The width of the pair of arrows for a spinner of this height
int spinnerArrowWidth(int height)
{
	return std::max(8, int(std::floor(height * 0.7 + 0.5)));
}

} // namespace

CSpinner::CSpinner(QWidget *parent)
    : QWidget(parent)
{
	m_Edit = new QLineEdit(this);
	m_Edit->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	m_Edit->installEventFilter(this);
	setFocusProxy(m_Edit);
	setFocusPolicy(Qt::StrongFocus);
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	connect(m_Edit, &QLineEdit::textEdited, this, &CSpinner::onTextEdited);

	m_RepeatTimer.setSingleShot(false);
	connect(&m_RepeatTimer, &QTimer::timeout, this, &CSpinner::onRepeat);
	m_BurstPauseMs = s_BurstPauseMs;
	m_BurstTimer.setSingleShot(true);
	connect(&m_BurstTimer, &QTimer::timeout, this, &CSpinner::finishBurst);

	setKind(Float);
	updateText();
}

void CSpinner::setKind(TKind kind)
{
	m_Kind = kind;
	if (kind == Integer)
	{
		m_Decimals = 0;
		m_Edit->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[-+]?[0-9]*")), m_Edit));
	}
	else
	{
		if (m_Decimals == 0)
			m_Decimals = 2;
		m_Edit->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[-+]?[0-9]*[.,]?[0-9]*([eE][-+]?[0-9]+)?")), m_Edit));
	}
	m_Value = normalised(m_Value);
	updateText();
}

void CSpinner::setRange(double minimum, double maximum)
{
	if (maximum < minimum)
		std::swap(minimum, maximum);
	m_Minimum = minimum;
	m_Maximum = maximum;
	m_Value = normalised(m_Value);
	updateText();
}

void CSpinner::setSingleStep(double step)
{
	if (step > 0.0)
		m_SingleStep = step;
}

void CSpinner::setDecimals(int decimals)
{
	m_Decimals = m_Kind == Integer ? 0 : std::max(0, std::min(10, decimals));
	updateText();
}

void CSpinner::setValue(double value)
{
	setValueInternal(normalised(value));
}

void CSpinner::setMixed(bool mixed)
{
	if (mixed == m_Mixed)
		return;
	m_Mixed = mixed;
	updateText();
}

void CSpinner::setBurstPause(int milliseconds)
{
	m_BurstPauseMs = std::max(1, milliseconds);
}

void CSpinner::setDefaultBurstPause(int milliseconds)
{
	s_BurstPauseMs = std::max(1, milliseconds);
}

int CSpinner::defaultBurstPause()
{
	return s_BurstPauseMs;
}

void CSpinner::setRepeatTiming(int delayMs, int intervalMs)
{
	m_RepeatDelayMs = std::max(1, delayMs);
	m_RepeatIntervalMs = std::max(1, intervalMs);
}

double CSpinner::modifierFactor(Qt::KeyboardModifiers modifiers)
{
	if (modifiers & Qt::AltModifier)
		return FinerFactor;
	if (modifiers & Qt::ControlModifier)
		return FineFactor;
	return 1.0;
}

double CSpinner::normalised(double value) const
{
	if (!std::isfinite(value))
		value = m_Minimum;
	value = std::max(m_Minimum, std::min(m_Maximum, value));
	if (m_Kind == Integer)
		return std::floor(value + 0.5);
	// the noise of repeated float additions is not part of the value
	return std::floor(value * 1e9 + 0.5) / 1e9;
}

QString CSpinner::formatted(double value) const
{
	if (m_Kind == Integer)
		return QString::number(qlonglong(std::floor(value + 0.5)));
	return QString::number(value, 'f', m_Decimals);
}

void CSpinner::updateText()
{
	m_TextDirty = false;
	// several values: no number of them is shown
	const QString text = m_Mixed ? QString() : formatted(m_Value);
	if (m_Edit->text() != text)
		m_Edit->setText(text);
}

void CSpinner::setValueInternal(double value)
{
	m_Value = value;
	m_Mixed = false;
	updateText();
}

double CSpinner::stepAmount(double factor) const
{
	const double amount = m_SingleStep * factor;
	return m_Kind == Integer ? std::max(1.0, amount) : amount;
}

bool CSpinner::stepBy(int direction, double factor)
{
	const double next = normalised(m_Value + direction * stepAmount(factor));
	if (next == m_Value)
		return false;
	setValueInternal(next);
	return true;
}

void CSpinner::onTextEdited()
{
	m_TextDirty = true;
}

void CSpinner::commitText()
{
	if (!m_TextDirty)
		return;
	m_TextDirty = false;

	QString text = m_Edit->text().trimmed();
	text.replace(QLatin1Char(','), QLatin1Char('.'));
	bool ok = false;
	const double parsed = text.toDouble(&ok);
	if (!ok || !std::isfinite(parsed))
	{
		updateText();
		return;
	}
	const double next = normalised(parsed);
	// of several values, the one typed is an edit even when it is the one the spinner starts from
	const bool changed = next != m_Value || m_Mixed;
	setValueInternal(next);
	if (changed)
		emit valueEdited(m_Value);
}

void CSpinner::beginGesture()
{
	if (m_Phase.begin())
	{
		m_StartValue = m_Value;
		emit interactionStarted();
	}
}

void CSpinner::endGesture(bool committed)
{
	if (m_Phase.end())
		emit interactionFinished(committed);
}

void CSpinner::burstStep(int direction, double factor)
{
	if (!m_Burst)
	{
		if (m_Phase.active())
			return;
		m_Burst = true;
		beginGesture();
	}
	if (stepBy(direction, factor))
		emit valueChanging(m_Value);
	m_BurstTimer.start(m_BurstPauseMs);
}

void CSpinner::finishBurst()
{
	if (!m_Burst)
		return;
	m_BurstTimer.stop();
	m_Burst = false;
	endGesture(true);
}

void CSpinner::cancelGesture()
{
	if (!m_Phase.active())
		return;
	m_RepeatTimer.stop();
	m_BurstTimer.stop();
	m_Burst = false;
	if (m_Value != m_StartValue)
	{
		setValueInternal(m_StartValue);
		emit valueChanging(m_Value);
	}
	m_Cancelled = true;
	endGesture(false);
	update();
}

void CSpinner::applyDrag(int y, Qt::KeyboardModifiers modifiers)
{
	const double factor = modifierFactor(modifiers);
	if (factor != m_LastFactor)
	{
		// the pixel is worth another amount now: continue from here instead of jumping
		m_AnchorY = y;
		m_AnchorValue = m_Value;
		m_LastFactor = factor;
		return;
	}
	const double next = normalised(m_AnchorValue + double(m_AnchorY - y) * m_SingleStep * factor);
	if (next != m_Value)
	{
		setValueInternal(next);
		emit valueChanging(m_Value);
	}
}

void CSpinner::onRepeat()
{
	if (!m_Phase.active() || m_Dragging || m_PressedArrow == 0)
	{
		m_RepeatTimer.stop();
		return;
	}
	m_RepeatTimer.setInterval(m_RepeatIntervalMs);
	if (stepBy(m_PressedArrow, modifierFactor(m_Modifiers)))
	{
		m_AnchorValue = m_Value;
		emit valueChanging(m_Value);
	}
}

QRect CSpinner::arrowRect() const
{
	const int arrowWidth = spinnerArrowWidth(height());
	return QRect(width() - arrowWidth, 0, arrowWidth, height());
}

QRect CSpinner::upArrowRect() const
{
	const QRect arrows = arrowRect();
	return QRect(arrows.left(), arrows.top(), arrows.width(), arrows.height() / 2);
}

QRect CSpinner::downArrowRect() const
{
	const QRect arrows = arrowRect();
	const int half = arrows.height() / 2;
	return QRect(arrows.left(), arrows.top() + half, arrows.width(), arrows.height() - half);
}

QSize CSpinner::sizeHint() const
{
	const int textWidth = fontMetrics().horizontalAdvance(QStringLiteral("-0000.000"));
	const int height = std::max(16, fontMetrics().height() + 4);
	return QSize(textWidth + spinnerArrowWidth(height) + 8, height);
}

QSize CSpinner::minimumSizeHint() const
{
	const int height = std::max(16, fontMetrics().height() + 4);
	return QSize(spinnerArrowWidth(height) + 24, height);
}

void CSpinner::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	m_Edit->setGeometry(0, 0, width() - arrowRect().width(), height());
}

void CSpinner::hideEvent(QHideEvent *event)
{
	// a burst does not outlive the spinner on the screen (a rollout closes, the panel shows another material)
	finishBurst();
	QWidget::hideEvent(event);
}

void CSpinner::changeEvent(QEvent *event)
{
	if (event->type() == QEvent::EnabledChange && !isEnabled())
		finishBurst();
	QWidget::changeEvent(event);
	if (event->type() == QEvent::EnabledChange || event->type() == QEvent::FontChange)
	{
		updateGeometry();
		update();
	}
}

void CSpinner::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QPainter painter(this);
	const QPalette::ColorGroup group = isEnabled() ? QPalette::Active : QPalette::Disabled;

	const QRect halves[2] = { upArrowRect(), downArrowRect() };
	for (int i = 0; i < 2; ++i)
	{
		const bool up = i == 0;
		const bool pressed = m_PressedArrow == (up ? 1 : -1) && m_Phase.active();
		const QRect box = halves[i];

		// the small raised button of the old spinner: one light and one dark line
		painter.fillRect(box, palette().color(group, QPalette::Button));
		const QColor light = palette().color(group, QPalette::Light);
		const QColor dark = palette().color(group, QPalette::Mid);
		painter.setPen(pressed ? dark : light);
		painter.drawLine(box.topLeft(), box.topRight());
		painter.drawLine(box.topLeft(), box.bottomLeft());
		painter.setPen(pressed ? light : dark);
		painter.drawLine(box.bottomLeft(), box.bottomRight());
		painter.drawLine(box.topRight(), box.bottomRight());

		// the triangle
		const QPoint centre = box.center() + (pressed ? QPoint(1, 1) : QPoint(0, 0));
		const int half = std::max(2, box.width() / 4);
		QPolygon triangle;
		if (up)
			triangle << QPoint(centre.x() - half, centre.y() + half / 2 + 1) << QPoint(centre.x() + half, centre.y() + half / 2 + 1) << QPoint(centre.x(), centre.y() - half / 2);
		else
			triangle << QPoint(centre.x() - half, centre.y() - half / 2) << QPoint(centre.x() + half, centre.y() - half / 2) << QPoint(centre.x(), centre.y() + half / 2 + 1);
		painter.setPen(Qt::NoPen);
		painter.setBrush(palette().color(group, QPalette::ButtonText));
		painter.drawPolygon(triangle);
	}
}

void CSpinner::mousePressEvent(QMouseEvent *event)
{
	const QPoint pos = eventPos(event);
	if (!isEnabled() || !arrowRect().contains(pos))
	{
		event->ignore();
		return;
	}
	event->accept();
	// the arrows end a burst of the wheel or the keys
	finishBurst();

	if (event->button() == Qt::RightButton)
	{
		if (!m_Phase.active())
		{
			commitText();
			if (m_Value != m_Minimum || m_Mixed)
			{
				setValueInternal(m_Minimum);
				emit valueEdited(m_Value);
			}
		}
		return;
	}
	if (event->button() != Qt::LeftButton || m_Phase.active())
		return;

	commitText();
	m_Edit->setFocus(Qt::MouseFocusReason);
	m_PressedArrow = upArrowRect().contains(pos) ? 1 : -1;
	m_Dragging = false;
	m_Cancelled = false;
	m_PressY = pos.y();
	m_Modifiers = event->modifiers();

	beginGesture();
	const double factor = modifierFactor(m_Modifiers);
	if (stepBy(m_PressedArrow, factor))
		emit valueChanging(m_Value);
	m_AnchorY = pos.y();
	m_AnchorValue = m_Value;
	m_LastFactor = factor;
	m_RepeatTimer.setInterval(m_RepeatDelayMs);
	m_RepeatTimer.start();
	update();
}

void CSpinner::mouseMoveEvent(QMouseEvent *event)
{
	if (!m_Phase.active() || m_PressedArrow == 0 || !(event->buttons() & Qt::LeftButton))
	{
		event->ignore();
		return;
	}
	event->accept();
	const int y = eventPos(event).y();
	m_Modifiers = event->modifiers();
	if (!m_Dragging && std::abs(y - m_PressY) >= s_DragThreshold)
	{
		m_Dragging = true;
		m_RepeatTimer.stop();
	}
	if (m_Dragging)
		applyDrag(y, m_Modifiers);
}

void CSpinner::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton || m_PressedArrow == 0)
	{
		event->ignore();
		return;
	}
	event->accept();
	m_RepeatTimer.stop();
	m_PressedArrow = 0;
	m_Dragging = false;
	if (m_Phase.active())
		endGesture(true);
	m_Cancelled = false;
	update();
}

void CSpinner::wheelEvent(QWheelEvent *event)
{
	if (!isEnabled() || !hasFocus() || (m_Phase.active() && !m_Burst))
	{
		event->ignore();
		return;
	}
	const int delta = event->angleDelta().y();
	if (delta == 0)
	{
		event->ignore();
		return;
	}
	event->accept();
	m_WheelRemainder += delta;
	const int notches = m_WheelRemainder / 120;
	m_WheelRemainder -= notches * 120;
	if (notches == 0)
		return;

	if (m_TextDirty)
	{
		// a typed value is taken first, as a change of its own
		finishBurst();
		commitText();
	}
	const int direction = notches > 0 ? 1 : -1;
	for (int i = 0; i < std::abs(notches); ++i)
		burstStep(direction, modifierFactor(event->modifiers()));
}

void CSpinner::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape && m_Phase.active())
	{
		cancelGesture();
		event->accept();
		return;
	}
	QWidget::keyPressEvent(event);
}

bool CSpinner::eventFilter(QObject *watched, QEvent *event)
{
	if (watched != m_Edit)
		return QWidget::eventFilter(watched, event);

	switch (event->type())
	{
	case QEvent::KeyPress: {
		QKeyEvent *key = static_cast<QKeyEvent *>(event);
		switch (key->key())
		{
		case Qt::Key_Escape:
			if (m_Phase.active())
			{
				cancelGesture();
				return true;
			}
			if (m_TextDirty)
			{
				updateText();
				m_Edit->selectAll();
				return true;
			}
			return false;
		case Qt::Key_Return:
		case Qt::Key_Enter:
			// consumed: Enter must not reach the default button of a dialog the spinner is in
			finishBurst();
			commitText();
			m_Edit->selectAll();
			return true;
		case Qt::Key_Up:
		case Qt::Key_Down:
		case Qt::Key_PageUp:
		case Qt::Key_PageDown: {
			if (m_TextDirty)
			{
				// a typed value is taken first, as a change of its own
				finishBurst();
				commitText();
			}
			const bool up = key->key() == Qt::Key_Up || key->key() == Qt::Key_PageUp;
			const double page = (key->key() == Qt::Key_PageUp || key->key() == Qt::Key_PageDown) ? 10.0 : 1.0;
			burstStep(up ? 1 : -1, modifierFactor(key->modifiers()) * page);
			return true;
		}
		default:
			return false;
		}
	}
	case QEvent::FocusOut:
		finishBurst();
		commitText();
		return false;
	case QEvent::FocusIn: {
		const QFocusEvent *focus = static_cast<const QFocusEvent *>(event);
		if (focus->reason() == Qt::TabFocusReason || focus->reason() == Qt::BacktabFocusReason || focus->reason() == Qt::ShortcutFocusReason)
			m_Edit->selectAll();
		return false;
	}
	default:
		return false;
	}
}

} // namespace NLMTLUI
