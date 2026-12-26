/**
 * \file map_button.cpp
 * \brief The wide texture map button: shows the map and its file, selects on click, takes a dropped file.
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

#include "widgets/map_button.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QStyle>
#include <QStyleOptionButton>
#include <QUrl>

#include "widgets/qt_compat.h"
#include "widgets/severity_colours.h"

namespace NLMTLUI {

QStringList CMapButton::defaultExtensions()
{
	return QStringList({ QStringLiteral("tga"), QStringLiteral("png"), QStringLiteral("dds"), QStringLiteral("jpg"), QStringLiteral("jpeg") });
}

CMapButton::CMapButton(QWidget *parent)
    : QAbstractButton(parent)
    , m_Extensions(defaultExtensions())
{
	setAcceptDrops(true);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setFocusPolicy(Qt::StrongFocus);
	connect(this, &QAbstractButton::clicked, this, &CMapButton::selectRequested);
	updateToolTip();
}

QString CMapButton::displayText() const
{
	if (m_None)
		return tr("None");
	if (m_Detail.isEmpty())
		return m_Name;
	return tr("%1 (%2)").arg(m_Name, m_Detail);
}

void CMapButton::setMap(const QString &name, const QString &detail, const QString &file)
{
	m_None = false;
	m_Name = name;
	m_Detail = detail;
	m_File = file;
	updateToolTip();
	update();
}

void CMapButton::setNone()
{
	m_None = true;
	m_Name.clear();
	m_Detail.clear();
	m_File.clear();
	updateToolTip();
	update();
}

void CMapButton::setError(const QString &message)
{
	if (message == m_Error)
		return;
	m_Error = message;
	updateToolTip();
	update();
}

void CMapButton::setHint(const QString &hint)
{
	m_Hint = hint;
	updateToolTip();
}

void CMapButton::setNote(const QString &note)
{
	if (note == m_Note)
		return;
	m_Note = note;
	updateToolTip();
}

void CMapButton::updateToolTip()
{
	const QString tip = !m_Error.isEmpty() ? m_Error : (!m_File.isEmpty() ? m_File : m_Hint);
	setToolTip(m_Note.isEmpty() ? tip : (tip.isEmpty() ? m_Note : tip + "\n" + m_Note));
}

QSize CMapButton::sizeHint() const
{
	return QSize(160, qMax(24, fontMetrics().height() + 8));
}

QSize CMapButton::minimumSizeHint() const
{
	return QSize(40, qMax(24, fontMetrics().height() + 8));
}

void CMapButton::paintEvent(QPaintEvent *event)
{
	Q_UNUSED(event);
	QPainter painter(this);

	QStyleOptionButton option;
	option.initFrom(this);
	option.rect = rect();
	option.state |= QStyle::State_Raised;
	if (isDown())
		option.state = (option.state & ~QStyle::State_Raised) | QStyle::State_Sunken;
	style()->drawControl(QStyle::CE_PushButtonBevel, &option, &painter, this);

	QRect inner = rect().adjusted(6, 0, -6, 0);
	QColor textColor = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText);
	if (m_Expandable)
	{
		// the triangle of the panel under the row: pointing right when closed, down when open
		const QRect area = expanderRect();
		const QPointF c = QRectF(area).center();
		const qreal s = qMax<qreal>(3.0, area.height() * 0.22);
		QPolygonF triangle;
		if (m_Expanded)
			triangle << QPointF(c.x() - s, c.y() - s * 0.5) << QPointF(c.x() + s, c.y() - s * 0.5) << QPointF(c.x(), c.y() + s * 0.6);
		else
			triangle << QPointF(c.x() - s * 0.5, c.y() - s) << QPointF(c.x() + s * 0.6, c.y()) << QPointF(c.x() - s * 0.5, c.y() + s);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(textColor);
		painter.drawPolygon(triangle);
		painter.restore();
		painter.setPen(palette().color(QPalette::Mid));
		painter.drawLine(area.right(), area.top() + 4, area.right(), area.bottom() - 4);
		inner.setLeft(area.right() + 3);
	}
	if (hasError())
	{
		// the editor's error red, for the light or the dark palette
		textColor = severityColour(palette(), TSeverity::Error);
		painter.setPen(QPen(textColor, 1));
		painter.setBrush(Qt::NoBrush);
		painter.drawRect(rect().adjusted(1, 1, -2, -2));
	}
	painter.setPen(textColor);
	const QString text = fontMetrics().elidedText(displayText(), Qt::ElideMiddle, inner.width());
	painter.drawText(inner, Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine, text);

	if (hasFocus())
	{
		painter.setPen(QPen(palette().color(QPalette::Highlight), 1, Qt::DotLine));
		painter.setBrush(Qt::NoBrush);
		painter.drawRect(rect().adjusted(3, 3, -4, -4));
	}
}

namespace {

/// The absolute path of a file with one of the extensions; empty for any other text
QString textureFile(const QString &path, const QStringList &extensions)
{
	if (path.isEmpty() || path.contains(QLatin1Char('\n')) || !extensions.contains(QFileInfo(path).suffix().toLower()))
		return QString();
	return QFileInfo(path).absoluteFilePath();
}

} // namespace

QString CMapButton::takeDrag(QDropEvent *event, bool enabled, const QStringList &extensions)
{
	const QMimeData *data = event->mimeData();
	const QList<QUrl> urls = data && data->hasUrls() ? data->urls() : QList<QUrl>();
	const QString file = enabled && urls.size() == 1 && urls.first().isLocalFile() ? textureFile(urls.first().toLocalFile(), extensions) : QString();
	if (file.isEmpty())
	{
		event->ignore();
		return file;
	}
	event->setDropAction(Qt::CopyAction);
	event->accept();
	return file;
}

QString CMapButton::clipboardFile(const QStringList &extensions)
{
	return textureFile(QApplication::clipboard()->text().trimmed(), extensions);
}

CMapButton::SFileActions CMapButton::addFileActions(QMenu *menu, bool any, bool clearable, const QString &clearReason, const QString &file, const QStringList &extensions)
{
	SFileActions actions;
	actions.Clear = menu->addAction(tr("Clear"));
	actions.Clear->setEnabled(any && clearable);
	if (any && !clearable)
	{
		actions.Clear->setToolTip(clearReason);
		menu->setToolTipsVisible(true);
	}
	actions.Copy = menu->addAction(tr("Copy"));
	actions.Copy->setEnabled(!file.isEmpty());
	connect(actions.Copy, &QAction::triggered, menu, [file]() { QApplication::clipboard()->setText(file); });
	actions.Paste = menu->addAction(tr("Paste"));
	actions.Paste->setEnabled(!clipboardFile(extensions).isEmpty());
	return actions;
}

void CMapButton::dragEnterEvent(QDragEnterEvent *event)
{
	takeDrag(event, isEnabled(), m_Extensions);
}

void CMapButton::dragMoveEvent(QDragMoveEvent *event)
{
	takeDrag(event, isEnabled(), m_Extensions);
}

void CMapButton::dropEvent(QDropEvent *event)
{
	const QString file = takeDrag(event, isEnabled(), m_Extensions);
	if (!file.isEmpty())
		emit fileDropped(file);
}

QMenu *CMapButton::createMenu()
{
	QMenu *menu = new QMenu(this);
	const SFileActions file = addFileActions(menu, !m_None, m_Clearable, m_ClearReason, m_File, m_Extensions);
	connect(file.Clear, &QAction::triggered, this, &CMapButton::clearRequested);
	connect(file.Copy, &QAction::triggered, this, &CMapButton::copyRequested);
	connect(file.Paste, &QAction::triggered, this, [this]() {
		const QString pasted = clipboardFile(m_Extensions);
		if (!pasted.isEmpty())
			emit fileDropped(pasted);
	});

	menu->addSeparator();
	QAction *show = menu->addAction(tr("Show in Folder"));
	show->setEnabled(!m_File.isEmpty());
	connect(show, &QAction::triggered, this, [this]() { emit showInFolderRequested(m_File); });

	if (m_Kind != KindOther)
	{
		menu->addSeparator();
		QAction *bitmap = menu->addAction(tr("Bitmap"));
		QAction *multi = menu->addAction(tr("Multi Bitmap"));
		bitmap->setCheckable(true);
		multi->setCheckable(true);
		bitmap->setChecked(m_Kind == KindBitmap);
		multi->setChecked(m_Kind == KindMultiBitmap);
		bitmap->setEnabled(m_KindChangeable && m_Kind != KindBitmap);
		multi->setEnabled(m_KindChangeable && m_Kind != KindMultiBitmap);
		if (!m_KindChangeable)
		{
			bitmap->setToolTip(m_KindReason);
			multi->setToolTip(m_KindReason);
			menu->setToolTipsVisible(true);
		}
		connect(bitmap, &QAction::triggered, this, [this]() { emit kindRequested(false); });
		connect(multi, &QAction::triggered, this, [this]() { emit kindRequested(true); });
	}
	return menu;
}

void CMapButton::setClearable(bool clearable, const QString &reason)
{
	m_Clearable = clearable;
	m_ClearReason = reason;
}

void CMapButton::setKind(TKind kind, bool changeable, const QString &reason)
{
	m_Kind = kind;
	m_KindChangeable = changeable;
	m_KindReason = reason;
}

void CMapButton::setExpandable(bool expandable)
{
	if (expandable == m_Expandable)
		return;
	m_Expandable = expandable;
	if (!expandable)
		m_Expanded = false;
	update();
}

void CMapButton::setExpanded(bool expanded)
{
	if (expanded == m_Expanded || (expanded && !m_Expandable))
		return;
	m_Expanded = expanded;
	update();
}

QRect CMapButton::expanderRect() const
{
	if (!m_Expandable)
		return QRect();
	const int side = qMin(height(), qMax(14, height() - 6));
	return QRect(2, (height() - side) / 2, side, side);
}

void CMapButton::mousePressEvent(QMouseEvent *event)
{
	if (m_Expandable && event->button() == Qt::LeftButton && expanderRect().contains(eventPos(event)))
	{
		// the triangle is not part of the button: no press look, no selection
		m_ExpanderPressed = true;
		event->accept();
		return;
	}
	m_ExpanderPressed = false;
	QAbstractButton::mousePressEvent(event);
}

void CMapButton::mouseReleaseEvent(QMouseEvent *event)
{
	if (m_ExpanderPressed && event->button() == Qt::LeftButton)
	{
		m_ExpanderPressed = false;
		event->accept();
		if (expanderRect().contains(eventPos(event)) && isEnabled())
		{
			m_Expanded = !m_Expanded;
			update();
			emit expandedChanged(m_Expanded);
		}
		return;
	}
	QAbstractButton::mouseReleaseEvent(event);
}

void CMapButton::contextMenuEvent(QContextMenuEvent *event)
{
	if (!isEnabled())
		return;
	QMenu *menu = createMenu();
	menu->exec(event->globalPos());
	delete menu;
}

} // namespace NLMTLUI
