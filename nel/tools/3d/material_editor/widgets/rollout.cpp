/**
 * \file rollout.cpp
 * \brief The collapsible rollouts of the material panel and the scrolling stack that holds them.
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

#include "widgets/rollout.h"

#include <QAbstractButton>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSettings>
#include <QVBoxLayout>

#include "widgets/qt_compat.h"

namespace NLMTLUI {

CSettingsRolloutStateStore::CSettingsRolloutStateStore(QSettings *settings, const QString &group)
    : m_Settings(settings)
    , m_Group(group)
{
}

QString CSettingsRolloutStateStore::key(const QString &stack, const QString &title) const
{
	// a slash would make a group of the key
	QString safeTitle = title;
	safeTitle.replace(QLatin1Char('/'), QLatin1Char('|'));
	QString safeStack = stack;
	safeStack.replace(QLatin1Char('/'), QLatin1Char('|'));
	return m_Group + QLatin1Char('/') + safeStack + QLatin1Char('/') + safeTitle;
}

bool CSettingsRolloutStateStore::isOpen(const QString &stack, const QString &title, bool defaultOpen) const
{
	return m_Settings->value(key(stack, title), defaultOpen).toBool();
}

void CSettingsRolloutStateStore::setOpen(const QString &stack, const QString &title, bool open)
{
	m_Settings->setValue(key(stack, title), open);
}

/// The title bar: a full width button with a minus or plus sign and the title in the middle
class CRolloutTitle : public QAbstractButton
{
public:
	explicit CRolloutTitle(CRollout *rollout)
	    : QAbstractButton(rollout)
	    , m_Rollout(rollout)
	{
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		setFocusPolicy(Qt::NoFocus);
		setCursor(Qt::ArrowCursor);
	}

	QSize sizeHint() const override
	{
		return QSize(fontMetrics().horizontalAdvance(m_Rollout->title()) + 40, fontMetrics().height() + 5);
	}

	QSize minimumSizeHint() const override { return QSize(40, fontMetrics().height() + 5); }

protected:
	void paintEvent(QPaintEvent *event) override
	{
		Q_UNUSED(event);
		QPainter painter(this);
		const QPalette::ColorGroup group = isEnabled() ? QPalette::Active : QPalette::Disabled;
		const QRect box = rect();
		painter.fillRect(box, palette().color(group, QPalette::Button));

		// raised, or sunken while pressed: a light and a dark line along the edges
		const QRect edge = box.adjusted(0, 0, -1, -1);
		const QColor light = palette().color(group, QPalette::Light);
		const QColor dark = palette().color(group, QPalette::Mid);
		painter.setPen(isDown() ? dark : light);
		painter.drawLine(edge.topLeft(), edge.topRight());
		painter.drawLine(edge.topLeft(), edge.bottomLeft());
		painter.setPen(isDown() ? light : dark);
		painter.drawLine(edge.bottomLeft(), edge.bottomRight());
		painter.drawLine(edge.topRight(), edge.bottomRight());

		// the sign at the left: a small square with a minus (open) or a plus (closed)
		const int signSize = 9;
		const QRect sign(7, (box.height() - signSize) / 2, signSize, signSize);
		painter.setPen(palette().color(group, QPalette::ButtonText));
		painter.setBrush(palette().color(group, QPalette::Base));
		painter.drawRect(sign.adjusted(0, 0, -1, -1));
		const QPoint centre = sign.center();
		painter.drawLine(centre.x() - 2, centre.y(), centre.x() + 2, centre.y());
		if (!m_Rollout->isOpen())
			painter.drawLine(centre.x(), centre.y() - 2, centre.x(), centre.y() + 2);

		painter.setPen(palette().color(group, QPalette::ButtonText));
		painter.drawText(box.adjusted(signSize + 14, 0, -(signSize + 14), 0), Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine, fontMetrics().elidedText(m_Rollout->title(), Qt::ElideRight, box.width() - 2 * (signSize + 14)));
		// the remark at the right, up to the title
		if (!m_Rollout->remark().isEmpty())
		{
			const int room = (box.width() - fontMetrics().horizontalAdvance(m_Rollout->title())) / 2 - 12;
			painter.setPen(palette().color(group, QPalette::PlaceholderText));
			painter.drawText(box.adjusted(0, 0, -6, 0), Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, fontMetrics().elidedText(m_Rollout->remark(), Qt::ElideRight, room));
		}
	}

private:
	CRollout *m_Rollout;
};

/// The content area: a thin frame, and the background that scrolls the stack when it is dragged
class CRolloutBody : public QWidget
{
public:
	explicit CRolloutBody(CRollout *rollout)
	    : QWidget(rollout)
	    , m_Rollout(rollout)
	{
		setCursor(Qt::OpenHandCursor);
		setAutoFillBackground(true);
	}

protected:
	void paintEvent(QPaintEvent *event) override
	{
		Q_UNUSED(event);
		QPainter painter(this);
		painter.setPen(palette().color(QPalette::Mid));
		painter.setBrush(Qt::NoBrush);
		painter.drawRect(rect().adjusted(0, -1, -1, -1)); // the top edge is the bottom edge of the title bar
	}

	void mousePressEvent(QMouseEvent *event) override
	{
		if (event->button() != Qt::LeftButton)
		{
			event->ignore();
			return;
		}
		event->accept();
		m_Dragging = true;
		m_LastY = eventGlobalPos(event).y();
		setCursor(Qt::ClosedHandCursor);
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		if (!m_Dragging)
		{
			event->ignore();
			return;
		}
		event->accept();
		const int y = eventGlobalPos(event).y();
		const int delta = y - m_LastY;
		m_LastY = y;
		if (delta != 0)
			emit m_Rollout->scrollRequested(delta);
	}

	void mouseReleaseEvent(QMouseEvent *event) override
	{
		if (event->button() != Qt::LeftButton || !m_Dragging)
		{
			event->ignore();
			return;
		}
		event->accept();
		m_Dragging = false;
		setCursor(Qt::OpenHandCursor);
	}

private:
	CRollout *m_Rollout;
	bool m_Dragging = false;
	int m_LastY = 0;
};

CRollout::CRollout(const QString &title, QWidget *parent)
    : QWidget(parent)
    , m_Title(title)
{
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	m_TitleBar = new CRolloutTitle(this);
	layout->addWidget(m_TitleBar);
	m_Body = new CRolloutBody(this);
	m_BodyLayout = new QVBoxLayout(m_Body);
	m_BodyLayout->setContentsMargins(1, 0, 1, 1);
	m_BodyLayout->setSpacing(0);
	layout->addWidget(m_Body);

	connect(m_TitleBar, &QAbstractButton::clicked, this, [this]() { setOpen(!m_Open); });
}

QAbstractButton *CRollout::titleButton() const
{
	return m_TitleBar;
}

QWidget *CRollout::body() const
{
	return m_Body;
}

void CRollout::setTitle(const QString &title)
{
	m_Title = title;
	m_TitleBar->updateGeometry();
	m_TitleBar->update();
}

void CRollout::setRemark(const QString &remark, const QString &toolTip)
{
	m_Remark = remark;
	m_TitleBar->setToolTip(remark.isEmpty() ? QString() : toolTip);
	m_TitleBar->update();
}

void CRollout::setContent(QWidget *content)
{
	if (m_Content)
	{
		m_BodyLayout->removeWidget(m_Content);
		delete m_Content;
	}
	m_Content = content;
	if (content)
	{
		content->setParent(m_Body);
		m_BodyLayout->addWidget(content, 0, m_FillWidth ? Qt::Alignment(Qt::AlignTop) : Qt::Alignment(Qt::AlignLeft | Qt::AlignTop));
		content->show();
	}
}

void CRollout::setFillWidth(bool fill)
{
	if (fill == m_FillWidth)
		return;
	m_FillWidth = fill;
	if (m_Content)
		m_BodyLayout->setAlignment(m_Content, fill ? Qt::Alignment(Qt::AlignTop) : Qt::Alignment(Qt::AlignLeft | Qt::AlignTop));
}

void CRollout::setOpen(bool open)
{
	if (open == m_Open)
		return;
	m_Open = open;
	m_Body->setVisible(open);
	m_TitleBar->update();
	updateGeometry();
	emit toggled(open);
}

CRolloutStack::CRolloutStack(QWidget *parent)
    : QScrollArea(parent)
{
	setWidgetResizable(true);
	setFrameShape(QFrame::NoFrame);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

	m_Container = new QWidget;
	m_Layout = new QVBoxLayout(m_Container);
	m_Layout->setContentsMargins(2, 2, 2, 2);
	m_Layout->setSpacing(2);
	m_Layout->addStretch(1);
	setWidget(m_Container);
}

CRollout *CRolloutStack::addRollout(const QString &title, QWidget *content, bool openByDefault)
{
	CRollout *rollout = new CRollout(title, m_Container);
	rollout->setFillWidth(m_FillWidth);
	rollout->setContent(content);
	const bool open = m_Store ? m_Store->isOpen(m_Name, title, openByDefault) : openByDefault;
	rollout->setOpen(open);
	// the stretch is the last item: the rollouts go above it. They take the width of the stack, like the rollouts of a
	// command panel do; the content keeps its own width at the left.
	m_Layout->insertWidget(m_Layout->count() - 1, rollout);
	m_Rollouts.append(rollout);

	// (under the title it is read by, whatever the title bar shows by then)
	connect(rollout, &CRollout::toggled, this, [this, title](bool isOpen) {
		if (m_Store && !m_Unsaved)
			m_Store->setOpen(m_Name, title, isOpen);
	});
	connect(rollout, &CRollout::scrollRequested, this, &CRolloutStack::onScrollRequested);
	return rollout;
}

void CRolloutStack::setOpenUnsaved(CRollout *rollout, bool open)
{
	if (!m_Rollouts.contains(rollout))
		return;
	m_Unsaved = true;
	rollout->setOpen(open);
	m_Unsaved = false;
}

void CRolloutStack::clear()
{
	for (CRollout *rollout : m_Rollouts)
	{
		m_Layout->removeWidget(rollout);
		rollout->hide();
		rollout->deleteLater();
	}
	m_Rollouts.clear();
}

CRollout *CRolloutStack::rollout(const QString &title) const
{
	for (CRollout *rollout : m_Rollouts)
		if (rollout->title() == title)
			return rollout;
	return nullptr;
}

void CRolloutStack::setMaximumContentWidth(int pixels)
{
	m_Container->setMaximumWidth(pixels > 0 ? pixels : QWIDGETSIZE_MAX);
}

void CRolloutStack::onScrollRequested(int delta)
{
	QScrollBar *bar = verticalScrollBar();
	bar->setValue(bar->value() - delta);
}

QSize CRolloutStack::sizeHint() const
{
	const QSize inner = m_Container->sizeHint();
	return QSize(inner.width() + 2 * frameWidth() + verticalScrollBar()->sizeHint().width(), qMin(inner.height() + 2 * frameWidth(), 600));
}

int CRolloutStack::widthForContent(int contentWidth) const
{
	// a rollout with content of that width, measured
	CRollout rollout(QString(), nullptr);
	QWidget *content = new QWidget();
	content->setFixedWidth(contentWidth);
	rollout.setContent(content);
	rollout.setOpen(true);
	const QMargins margins = m_Layout->contentsMargins();
	return rollout.minimumSizeHint().width() + margins.left() + margins.right() + 2 * frameWidth() + verticalScrollBar()->sizeHint().width();
}

int CRolloutStack::contentWidth() const
{
	return qMin(viewport()->width(), m_Container->maximumWidth()) - widthAroundContent();
}

int CRolloutStack::widthAroundContent() const
{
	// (of content wider than a title bar, which has a least width of its own)
	const int content = 1000;
	return widthForContent(content) - content - 2 * frameWidth() - verticalScrollBar()->sizeHint().width();
}

} // namespace NLMTLUI
