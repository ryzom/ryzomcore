/**
 * \file tabbed_panel.cpp
 * \brief A panel of pages behind a tab bar on one of its edges, which can fold to its tab bar.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#include "widgets/tabbed_panel.h"

#include <QBoxLayout>
#include <QFrame>
#include <QLabel>
#include <QPixmap>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QTransform>

namespace NLMTLUI {

namespace {

QTabBar::Shape shapeOf(CTabbedPanel::TEdge edge)
{
	switch (edge)
	{
	case CTabbedPanel::EdgeWest:
		return QTabBar::RoundedWest;
	case CTabbedPanel::EdgeEast:
		return QTabBar::RoundedEast;
	case CTabbedPanel::EdgeSouth:
		return QTabBar::RoundedSouth;
	default:
		return QTabBar::RoundedNorth;
	}
}

/// An icon for a tab of an upright strip: the style turns what a tab holds with its text (a quarter turn to the right
/// at the right edge, to the left at the left edge), so the icon is given turned the other way and is drawn upright.
QIcon turnedFor(CTabbedPanel::TEdge edge, const QIcon &icon)
{
	if (icon.isNull() || (edge != CTabbedPanel::EdgeWest && edge != CTabbedPanel::EdgeEast))
		return icon;
	QTransform turn;
	turn.rotate(edge == CTabbedPanel::EdgeEast ? -90 : 90);
	QList<QSize> sizes = icon.availableSizes();
	if (sizes.isEmpty())
		sizes << QSize(16, 16) << QSize(32, 32);
	QIcon turned;
	for (const QSize &size : sizes)
		turned.addPixmap(icon.pixmap(size).transformed(turn));
	return turned;
}

} // namespace

CTabbedPanel::CTabbedPanel(TEdge edge, QWidget *parent)
    : QWidget(parent)
    , m_Edge(edge)
{
	m_Bar = new QTabBar(this);
	m_Bar->setObjectName("panelTabs");
	m_Bar->setShape(shapeOf(edge));
	m_Bar->setExpanding(false);
	m_Bar->setDrawBase(false);
	// a click on a tab leaves the keys where they are
	m_Bar->setFocusPolicy(Qt::NoFocus);

	m_Fold = new QToolButton(this);
	m_Fold->setObjectName("panelFold");
	m_Fold->setAutoRaise(true);
	m_Fold->setFocusPolicy(Qt::NoFocus);
	m_Fold->hide();

	// the strip: the tabs from its start, the fold button at its end
	m_Strip = new QWidget(this);
	m_Strip->setObjectName("panelStrip");
	QBoxLayout *stripLayout = new QBoxLayout(isUpright() ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, m_Strip);
	stripLayout->setContentsMargins(0, 0, 0, 0);
	stripLayout->setSpacing(0);
	stripLayout->addWidget(m_Bar);
	stripLayout->addStretch(1);
	stripLayout->addWidget(m_Fold, 0, Qt::AlignCenter);

	// the pages in a frame, under the title line
	m_Body = new QFrame(this);
	m_Body->setObjectName("panelBody");
	m_Body->setFrameShape(QFrame::StyledPanel);
	m_Body->setFrameShadow(QFrame::Plain);
	QVBoxLayout *bodyLayout = new QVBoxLayout(m_Body);
	bodyLayout->setContentsMargins(1, 1, 1, 1);
	bodyLayout->setSpacing(0);
	// the title strip: the button shade of the palette, so it follows the theme
	m_Title = new QLabel(m_Body);
	m_Title->setObjectName("panelTitle");
	m_Title->setAutoFillBackground(true);
	m_Title->setBackgroundRole(QPalette::Button);
	m_Title->setForegroundRole(QPalette::ButtonText);
	m_Title->setContentsMargins(6, 3, 6, 3);
	QFont bold = m_Title->font();
	bold.setBold(true);
	m_Title->setFont(bold);
	m_Title->hide();
	bodyLayout->addWidget(m_Title);
	m_Pages = new QStackedWidget(m_Body);
	m_Pages->setObjectName("panelPages");
	bodyLayout->addWidget(m_Pages, 1);

	QBoxLayout *layout = new QBoxLayout(isUpright() ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom, this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	if (edge == EdgeWest || edge == EdgeNorth)
	{
		layout->addWidget(m_Strip);
		layout->addWidget(m_Body, 1);
	}
	else
	{
		layout->addWidget(m_Body, 1);
		layout->addWidget(m_Strip);
	}

	connect(m_Bar, &QTabBar::tabBarClicked, this, &CTabbedPanel::onTabClicked);
	connect(m_Bar, &QTabBar::currentChanged, this, [this](int index) {
		if (index < 0 || index >= m_Pages->count())
			return;
		m_Pages->setCurrentIndex(index);
		updateTitle();
		emit currentChanged(index);
	});
	connect(m_Fold, &QToolButton::clicked, this, [this]() { setFolded(!m_Folded); });
	updateFold();
}

int CTabbedPanel::addTab(QWidget *page, const QIcon &icon, const QString &text, const QString &name)
{
	// the page first: the bar says that the first tab is the one shown as it is added
	const int index = m_Pages->addWidget(page);
	m_Names.append(name);
	m_Icons.append(icon);
	m_Bar->addTab(turnedFor(m_Edge, icon), text);
	updateTitle();
	return index;
}

int CTabbedPanel::count() const
{
	return m_Pages->count();
}

QWidget *CTabbedPanel::page(int index) const
{
	return m_Pages->widget(index);
}

QString CTabbedPanel::tabName(int index) const
{
	return m_Names.value(index);
}

int CTabbedPanel::indexOf(const QString &name) const
{
	return name.isEmpty() ? -1 : (int)m_Names.indexOf(name);
}

int CTabbedPanel::indexOf(QWidget *page) const
{
	return m_Pages->indexOf(page);
}

QIcon CTabbedPanel::tabIcon(int index) const
{
	return m_Icons.value(index);
}

void CTabbedPanel::setTabIcon(int index, const QIcon &icon)
{
	if (index < 0 || index >= m_Icons.size())
		return;
	m_Icons[index] = icon;
	m_Bar->setTabIcon(index, turnedFor(m_Edge, icon));
}

QString CTabbedPanel::tabText(int index) const
{
	return m_Bar->tabText(index);
}

void CTabbedPanel::setTabText(int index, const QString &text)
{
	m_Bar->setTabText(index, text);
	if (index == currentIndex())
		updateTitle();
}

void CTabbedPanel::setTabToolTip(int index, const QString &toolTip)
{
	m_Bar->setTabToolTip(index, toolTip);
}

int CTabbedPanel::currentIndex() const
{
	return m_Pages->currentIndex();
}

QString CTabbedPanel::currentName() const
{
	return m_Names.value(currentIndex());
}

QWidget *CTabbedPanel::currentPage() const
{
	return m_Pages->currentWidget();
}

void CTabbedPanel::setCurrentIndex(int index)
{
	if (index < 0 || index >= count())
		return;
	m_Bar->setCurrentIndex(index);
}

bool CTabbedPanel::setCurrentName(const QString &name)
{
	const int index = indexOf(name);
	if (index < 0)
		return false;
	setCurrentIndex(index);
	return true;
}

void CTabbedPanel::setTitleShown(bool shown)
{
	m_TitleShown = shown;
	m_Title->setVisible(shown);
}

void CTabbedPanel::setFoldable(bool foldable)
{
	m_Foldable = foldable;
	m_Fold->setVisible(foldable);
}

void CTabbedPanel::setFolded(bool folded)
{
	if (folded == m_Folded)
		return;
	// (the limit of a folded panel brings it to the size of its strip at once)
	if (folded)
		m_UnfoldedSize = size();
	m_Folded = folded;
	m_Body->setVisible(!folded);
	updateFold();
	emit foldedChanged(folded);
}

void CTabbedPanel::onTabClicked(int index)
{
	// (the bar says the click before it shows the tab: the tab shown is still the one of before)
	if (!m_Foldable || index < 0)
		return;
	if (m_Folded)
	{
		m_Bar->setCurrentIndex(index);
		setFolded(false);
	}
	else if (index == m_Bar->currentIndex())
	{
		setFolded(true);
	}
}

void CTabbedPanel::updateTitle()
{
	m_Title->setText(m_Bar->tabText(m_Bar->currentIndex()));
}

void CTabbedPanel::updateFold()
{
	// folded, the panel is its strip and takes no more room than that
	const int limit = m_Folded ? (isUpright() ? m_Strip->sizeHint().width() : m_Strip->sizeHint().height()) : QWIDGETSIZE_MAX;
	if (isUpright())
		setMaximumWidth(limit);
	else
		setMaximumHeight(limit);
	// the arrow points where the pages go: away from the strip to open, toward it to fold
	Qt::ArrowType open = Qt::UpArrow, fold = Qt::DownArrow;
	switch (m_Edge)
	{
	case EdgeWest:
		open = Qt::RightArrow;
		fold = Qt::LeftArrow;
		break;
	case EdgeEast:
		open = Qt::LeftArrow;
		fold = Qt::RightArrow;
		break;
	case EdgeNorth:
		open = Qt::DownArrow;
		fold = Qt::UpArrow;
		break;
	default:
		break;
	}
	m_Fold->setArrowType(m_Folded ? open : fold);
}

} // namespace NLMTLUI
