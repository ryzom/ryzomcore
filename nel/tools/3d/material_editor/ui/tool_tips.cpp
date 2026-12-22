/**
 * \file tool_tips.cpp
 * \brief The tooltips of the window, wrapped where their text is longer than a line.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#include "ui/tool_tips.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QHelpEvent>
#include <QMenu>
#include <QTabBar>
#include <QTextDocument>
#include <QToolTip>

QString wrappedToolTip(const QString &text)
{
	if (Qt::mightBeRichText(text))
		return text;
	const QStringList lines = text.split('\n');
	for (const QString &line : lines)
	{
		if (line.size() > ToolTipLine)
			return Qt::convertFromPlainText(text, Qt::WhiteSpaceNormal);
	}
	return text;
}

CToolTipWrapper::CToolTipWrapper(QObject *parent)
    : QObject(parent)
{
}

void CToolTipWrapper::install()
{
	if (qApp->findChild<CToolTipWrapper *>(QString(), Qt::FindDirectChildrenOnly))
		return;
	qApp->installEventFilter(new CToolTipWrapper(qApp));
}

bool CToolTipWrapper::eventFilter(QObject *watched, QEvent *event)
{
	QWidget *widget = event->type() == QEvent::ToolTip ? qobject_cast<QWidget *>(watched) : nullptr;
	if (!widget)
		return false;
	const QHelpEvent *help = static_cast<const QHelpEvent *>(event);
	// the text Qt would show at the point
	QString text;
	QRect area;
	QAbstractItemView *view = qobject_cast<QAbstractItemView *>(widget->parentWidget());
	if (QMenu *menu = qobject_cast<QMenu *>(widget))
	{
		const QAction *action = menu->toolTipsVisible() ? menu->actionAt(help->pos()) : nullptr;
		if (action)
		{
			text = action->toolTip();
			area = menu->actionGeometry(menu->actionAt(help->pos()));
		}
	}
	else if (QTabBar *tabs = qobject_cast<QTabBar *>(widget))
	{
		const int tab = tabs->tabAt(help->pos());
		if (tab >= 0)
		{
			text = tabs->tabToolTip(tab);
			area = tabs->tabRect(tab);
		}
	}
	else if (view && view->viewport() == widget)
	{
		const QModelIndex index = view->indexAt(help->pos());
		if (index.isValid())
		{
			text = index.data(Qt::ToolTipRole).toString();
			area = view->visualRect(index);
		}
	}
	else
	{
		text = widget->toolTip();
	}
	const QString wrapped = wrappedToolTip(text);
	if (wrapped == text)
		return false;
	QToolTip::showText(help->globalPos(), wrapped, widget, area);
	event->accept();
	return true;
}
