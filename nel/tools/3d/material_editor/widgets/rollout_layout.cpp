/**
 * \file rollout_layout.cpp
 * \brief The flow layout of the scripting language of the old tooling, for the panels of the material editor.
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

#include "widgets/rollout_layout.h"

#include <algorithm>
#include <cmath>

#include <QAbstractItemView>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QPushButton>
#include <QRadioButton>
#include <QStyle>
#include <QWheelEvent>
#include <QWidgetItem>

#include "widgets/color_swatch.h"
#include "widgets/elided_controls.h"
#include "widgets/elided_label.h"
#include "widgets/group_box.h"
#include "widgets/map_button.h"

namespace NLMTLUI {

const int CRolloutLayout::LegacyWidth;

namespace {

/// A drop-down list that is not focused does not take the wheel: the wheel scrolls the panel instead, as the old
/// panels did. The event goes to the parent widget, where the scroll area is.
class CWheelGuard : public QObject
{
public:
	explicit CWheelGuard(QObject *parent)
	    : QObject(parent)
	{
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (event->type() == QEvent::Wheel)
		{
			QWidget *widget = static_cast<QWidget *>(watched);
			if (!widget->hasFocus())
			{
				if (QWidget *parent = widget->parentWidget())
					QApplication::sendEvent(parent, event);
				return true;
			}
		}
		return false;
	}
};

int decimalsFor(double scale)
{
	int decimals = 0;
	double step = scale;
	while (step < 1.0 - 1e-9 && decimals < 6)
	{
		step *= 10.0;
		++decimals;
	}
	return decimals;
}

} // namespace

void leaveWheelToPanel(QWidget *control)
{
	control->setFocusPolicy(Qt::StrongFocus);
	control->installEventFilter(new CWheelGuard(control));
}

SSpinnerSpec SSpinnerSpec::integer(int minimum, int maximum, int value, int scale)
{
	SSpinnerSpec spec;
	spec.Kind = CSpinner::Integer;
	spec.Minimum = minimum;
	spec.Maximum = maximum;
	spec.Value = value;
	spec.Scale = scale;
	spec.Decimals = 0;
	return spec;
}

SSpinnerSpec SSpinnerSpec::floating(double minimum, double maximum, double value, double scale, int decimals)
{
	SSpinnerSpec spec;
	spec.Kind = CSpinner::Float;
	spec.Minimum = minimum;
	spec.Maximum = maximum;
	spec.Value = value;
	spec.Scale = scale;
	spec.Decimals = decimals;
	return spec;
}

/// One entry of the script: a control with its attributes, or a group with its entries
struct CRolloutLayout::SNode
{
	TKind Kind = KindLabel;
	QString Id;
	SAttrs A;
	QWidget *Widget = nullptr;
	QWidget *Caption = nullptr;
	QList<QWidget *> Items; ///< the buttons of radio buttons
	int Columns = 1; ///< of radio buttons
	bool IsGroup = false;
	bool Collapsed = false; ///< left out of the arrangement (setCollapsed)
	CGroupBox *Box = nullptr;
	std::vector<std::unique_ptr<SNode>> Children;

	// the result of the last layout, in the coordinates of the panel
	QRect Rect;
	QRect ControlRect;
	QRect CaptionRect;
	QVector<QRect> ItemRects;
};

/// What a control needs: its natural size, whether it takes the width of its column, and how far it can shrink
struct CRolloutLayout::SCell
{
	int Width = 0; ///< natural width of the control with its caption; the minimum width of a filling control
	bool Fill = false; ///< takes the width of its column
	bool Shrinkable = false; ///< gives up width first when a row is too wide (text of labels and check boxes)
	int MinWidth = 0;
	int Height = 0;
	int CaptionWidth = 0; ///< of a spinner or colour picker: the caption on the left
	int CaptionBlock = 0; ///< of a drop-down list or radio buttons: the caption row above
};

CRolloutLayout::CRolloutLayout(QWidget *parent, double scale)
    : QLayout(parent)
{
	if (scale <= 0.0)
		scale = parent ? parent->logicalDpiX() / 96.0 : 1.0;
	m_Scale = scale;
	setScale(scale);
	setContentsMargins(0, 0, 0, 0);
	setSizeConstraint(QLayout::SetFixedSize);
	if (parent)
		parent->installEventFilter(this);
}

CRolloutLayout::~CRolloutLayout()
{
	for (QLayoutItem *item : m_Items)
		delete item;
	m_Items.clear();
}

int CRolloutLayout::scaled(int pixels) const
{
	return int(std::floor(pixels * m_Scale + 0.5));
}

void CRolloutLayout::setScale(double scale)
{
	m_Scale = scale > 0.0 ? scale : 1.0;
	SMetrics m;
	m.Margin = scaled(4);
	m.RowGap = scaled(4);
	m.ColumnGap = scaled(4);
	m.MinSeparation = scaled(2);
	m.GroupInsetX = scaled(6);
	m.GroupInsetTop = scaled(3);
	m.GroupInsetBottom = scaled(5);
	m.LabelHeight = scaled(15);
	m.CheckHeight = scaled(15);
	m.SpinnerHeight = scaled(16);
	m.ColorHeight = scaled(16);
	m.DropDownHeight = scaled(21);
	m.DropDownCaptionHeight = scaled(15);
	m.DropDownCaptionGap = scaled(1);
	m.ButtonHeight = scaled(24);
	m.MapButtonHeight = scaled(24);
	m.CaptionGap = scaled(4);
	m.RadioRowGap = scaled(2);
	m.MinFieldWidth = scaled(24);
	m.MinTextWidth = scaled(12);
	m_Metrics = m;
	invalidate();
}

int CRolloutLayout::rolloutWidth() const
{
	return m_RolloutWidth > 0 ? m_RolloutWidth : scaled(LegacyWidth);
}

void CRolloutLayout::setRolloutWidth(int pixels)
{
	m_RolloutWidth = pixels;
	invalidate();
}

void CRolloutLayout::setFillWidth(bool fill)
{
	if (fill == m_FillWidth)
		return;
	m_FillWidth = fill;
	// the panel follows the width it is given and is never narrower than the arrangement of the script
	setSizeConstraint(fill ? QLayout::SetMinimumSize : QLayout::SetFixedSize);
	invalidate();
}

CRolloutLayout::SNode *CRolloutLayout::findNode(const QString &id) const
{
	struct SFinder
	{
		static SNode *find(const std::vector<std::unique_ptr<SNode>> &nodes, const QString &id)
		{
			for (const std::unique_ptr<SNode> &node : nodes)
			{
				if (node->Id == id)
					return node.get();
				if (node->IsGroup)
					if (SNode *found = find(node->Children, id))
						return found;
			}
			return nullptr;
		}
	};
	return SFinder::find(m_Roots, id);
}

void CRolloutLayout::setCollapsed(const QString &id, bool collapsed)
{
	SNode *node = findNode(id);
	if (!node || node->IsGroup || node->Collapsed == collapsed)
		return;
	node->Collapsed = collapsed;
	if (node->Widget)
		node->Widget->setVisible(!collapsed);
	if (node->Caption)
		node->Caption->setVisible(!collapsed);
	for (QWidget *item : node->Items)
		item->setVisible(!collapsed);
	invalidate();
	if (parentWidget())
		parentWidget()->updateGeometry();
}

bool CRolloutLayout::isCollapsed(const QString &id) const
{
	const SNode *node = findNode(id);
	return node && node->Collapsed;
}

CRolloutLayout::SNode *CRolloutLayout::newNode(TKind kind, const QString &id, const SAttrs &a)
{
	std::unique_ptr<SNode> node(new SNode);
	node->Kind = kind;
	node->Id = id;
	node->A = a;
	SNode *raw = node.get();
	if (m_GroupStack.empty())
		m_Roots.push_back(std::move(node));
	else
		m_GroupStack.back()->Children.push_back(std::move(node));
	m_Order << id;
	invalidate();
	return raw;
}

void CRolloutLayout::registerWidget(const QString &id, QWidget *widget)
{
	if (m_ById.contains(id))
		qWarning("CRolloutLayout: the id '%s' is used by two controls; the later one replaces the earlier in find()", qPrintable(id));
	m_ById.insert(id, widget);
}

QWidget *CRolloutLayout::adopt(QWidget *widget)
{
	addChildWidget(widget);
	m_Items.append(new QWidgetItem(widget));
	return widget;
}

CElidedLabel *CRolloutLayout::addLabel(const QString &id, const QString &text, const SAttrs &a)
{
	CElidedLabel *label = new CElidedLabel(text, parentWidget());
	adopt(label);
	SNode *node = newNode(KindLabel, id, a);
	node->Widget = label;
	registerWidget(id, label);
	return label;
}

QCheckBox *CRolloutLayout::addCheckBox(const QString &id, const QString &label, const SAttrs &a)
{
	QCheckBox *box = new CElidedCheckBox(label, parentWidget());
	box->setCursor(Qt::ArrowCursor);
	adopt(box);
	SNode *node = newNode(KindCheckBox, id, a);
	node->Widget = box;
	registerWidget(id, box);
	return box;
}

CSpinner *CRolloutLayout::addSpinner(const QString &id, const QString &caption, const SSpinnerSpec &spec, const SAttrs &a)
{
	CSpinner *spinner = new CSpinner(parentWidget());
	spinner->setCursor(Qt::ArrowCursor);
	spinner->setKind(spec.Kind);
	spinner->setRange(spec.Minimum, spec.Maximum);
	spinner->setSingleStep(spec.Scale);
	if (spec.Kind == CSpinner::Float)
		spinner->setDecimals(spec.Decimals >= 0 ? spec.Decimals : std::max(1, decimalsFor(spec.Scale)));
	spinner->setValue(spec.Value);
	adopt(spinner);
	SNode *node = newNode(KindSpinner, id, a);
	node->Widget = spinner;
	if (!caption.isEmpty())
	{
		node->Caption = adopt(new CElidedLabel(caption, parentWidget()));
	}
	registerWidget(id, spinner);
	return spinner;
}

CColorSwatch *CRolloutLayout::addColorSwatch(const QString &id, const QString &caption, const QColor &color, const SAttrs &a)
{
	CColorSwatch *swatch = new CColorSwatch(parentWidget());
	swatch->setCursor(Qt::ArrowCursor);
	swatch->setLabel(caption);
	swatch->setColor(color);
	adopt(swatch);
	SNode *node = newNode(KindColor, id, a);
	node->Widget = swatch;
	if (!caption.isEmpty())
		node->Caption = adopt(new CElidedLabel(caption, parentWidget()));
	registerWidget(id, swatch);
	return swatch;
}

QComboBox *CRolloutLayout::addDropDown(const QString &id, const QString &caption, const QStringList &items, const SAttrs &a)
{
	QComboBox *combo = new CElidedComboBox(parentWidget());
	combo->setCursor(Qt::ArrowCursor);
	combo->addItems(items);
	leaveWheelToPanel(combo);
	// the list may be narrower than its items, as the old panels had them (six lists in a row); the opened list is not
	int widest = 0;
	for (const QString &item : items)
		widest = std::max(widest, combo->fontMetrics().horizontalAdvance(item));
	combo->view()->setMinimumWidth(widest + 28);
	adopt(combo);
	SNode *node = newNode(KindDropDown, id, a);
	node->Widget = combo;
	if (!caption.isEmpty())
		node->Caption = adopt(new CElidedLabel(caption, parentWidget()));
	registerWidget(id, combo);
	return combo;
}

CMapButton *CRolloutLayout::addMapButton(const QString &id, const SAttrs &a)
{
	CMapButton *button = new CMapButton(parentWidget());
	button->setCursor(Qt::ArrowCursor);
	adopt(button);
	SNode *node = newNode(KindMapButton, id, a);
	node->Widget = button;
	registerWidget(id, button);
	return button;
}

QPushButton *CRolloutLayout::addButton(const QString &id, const QString &text, const SAttrs &a)
{
	QPushButton *button = new CElidedPushButton(text, parentWidget());
	button->setCursor(Qt::ArrowCursor);
	button->setAutoDefault(false);
	adopt(button);
	SNode *node = newNode(KindButton, id, a);
	node->Widget = button;
	registerWidget(id, button);
	return button;
}

SRadioButtons CRolloutLayout::addRadioButtons(const QString &id, const QString &caption, const QStringList &items, int columns, const SAttrs &a)
{
	SRadioButtons result;
	result.Group = new QButtonGroup(this);
	SNode *node = newNode(KindRadioButtons, id, a);
	node->Columns = std::max(1, columns);
	for (int i = 0; i < items.size(); ++i)
	{
		QRadioButton *button = new QRadioButton(items.at(i), parentWidget());
		button->setCursor(Qt::ArrowCursor);
		adopt(button);
		result.Group->addButton(button, i);
		result.Buttons.append(button);
		node->Items.append(button);
		registerWidget(id + QLatin1Char('.') + QString::number(i), button);
	}
	if (!caption.isEmpty())
		node->Caption = adopt(new CElidedLabel(caption, parentWidget()));
	if (!result.Buttons.isEmpty())
		node->Widget = result.Buttons.first();
	return result;
}

QWidget *CRolloutLayout::addWidget(const QString &id, QWidget *widget, const SAttrs &a)
{
	adopt(widget);
	SNode *node = newNode(KindWidget, id, a);
	node->Widget = widget;
	registerWidget(id, widget);
	return widget;
}

CGroupBox *CRolloutLayout::beginGroup(const QString &title, const QString &id)
{
	CGroupBox *box = new CGroupBox(title, parentWidget());
	adopt(box);
	box->lower();
	// a group without an id is found as "group:<title>" (the first of that title)
	const QString key = id.isEmpty() ? QStringLiteral("group:") + title : id;
	SNode *node = newNode(KindWidget, key, SAttrs());
	node->IsGroup = true;
	node->Box = box;
	node->Widget = box;
	if (!id.isEmpty())
		registerWidget(id, box);
	else if (!m_ById.contains(key))
		m_ById.insert(key, box);
	m_GroupStack.push_back(node);
	return box;
}

void CRolloutLayout::endGroup()
{
	if (m_GroupStack.empty())
	{
		qWarning("CRolloutLayout::endGroup() without a beginGroup()");
		return;
	}
	m_GroupStack.pop_back();
	invalidate();
}

CElidedLabel *CRolloutLayout::caption(const QString &id) const
{
	// the caption belongs to the node; search the tree
	struct SFinder
	{
		static CElidedLabel *find(const std::vector<std::unique_ptr<SNode>> &nodes, const QString &id)
		{
			for (const std::unique_ptr<SNode> &node : nodes)
			{
				if (!node->IsGroup && node->Id == id)
					return qobject_cast<CElidedLabel *>(node->Caption);
				if (node->IsGroup)
					if (CElidedLabel *found = find(node->Children, id))
						return found;
			}
			return nullptr;
		}
	};
	return SFinder::find(m_Roots, id);
}

void CRolloutLayout::addItem(QLayoutItem *item)
{
	QWidget *widget = item->widget();
	if (!widget)
	{
		qWarning("CRolloutLayout::addItem: only widgets can be added; use the add functions");
		delete item;
		return;
	}
	delete item;
	addWidget(QStringLiteral("widget%1").arg(m_Order.size()), widget);
}

int CRolloutLayout::count() const
{
	return m_Items.size();
}

QLayoutItem *CRolloutLayout::itemAt(int index) const
{
	return m_Items.value(index, nullptr);
}

void CRolloutLayout::forget(QWidget *widget)
{
	struct SForgetter
	{
		static void run(std::vector<std::unique_ptr<SNode>> &nodes, QWidget *widget)
		{
			for (std::unique_ptr<SNode> &node : nodes)
			{
				if (node->Widget == widget)
					node->Widget = nullptr;
				if (node->Caption == widget)
					node->Caption = nullptr;
				node->Items.removeAll(widget);
				run(node->Children, widget);
			}
		}
	};
	SForgetter::run(m_Roots, widget);
	for (QHash<QString, QWidget *>::iterator it = m_ById.begin(); it != m_ById.end();)
	{
		if (it.value() == widget)
			it = m_ById.erase(it);
		else
			++it;
	}
}

QLayoutItem *CRolloutLayout::takeAt(int index)
{
	if (index < 0 || index >= m_Items.size())
		return nullptr;
	QLayoutItem *item = m_Items.takeAt(index);
	if (QWidget *widget = item->widget())
		forget(widget);
	invalidate();
	return item;
}

void CRolloutLayout::invalidate()
{
	m_Valid = false;
	QLayout::invalidate();
}

bool CRolloutLayout::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == parentWidget() && (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange))
		invalidate();
	return QLayout::eventFilter(watched, event);
}

QSize CRolloutLayout::sizeHint() const
{
	computeLayout(rolloutWidth());
	return QSize(rolloutWidth(), m_ComputedHeight);
}

QSize CRolloutLayout::minimumSize() const
{
	return sizeHint();
}

bool CRolloutLayout::hasHeightForWidth() const
{
	return m_FillWidth;
}

int CRolloutLayout::heightForWidth(int width) const
{
	// never narrower than the script's arrangement
	computeLayout(std::max(width, rolloutWidth()));
	return m_ComputedHeight;
}

void CRolloutLayout::setGeometry(const QRect &rect)
{
	QLayout::setGeometry(rect);
	computeLayout(m_FillWidth ? std::max(rect.width(), rolloutWidth()) : rect.width());
	applyGeometry(m_Roots, rect.topLeft());
}

void CRolloutLayout::applyGeometry(const std::vector<std::unique_ptr<SNode>> &nodes, const QPoint &origin) const
{
	for (const std::unique_ptr<SNode> &node : nodes)
	{
		if (node->Collapsed)
			continue;
		if (node->IsGroup)
		{
			if (node->Box)
				node->Box->setGeometry(node->Rect.translated(origin));
			applyGeometry(node->Children, origin);
			continue;
		}
		if (node->Kind == KindRadioButtons)
		{
			for (int i = 0; i < node->Items.size() && i < node->ItemRects.size(); ++i)
				node->Items.at(i)->setGeometry(node->ItemRects.at(i).translated(origin));
		}
		else if (node->Widget)
			node->Widget->setGeometry(node->ControlRect.translated(origin));
		if (node->Caption)
			node->Caption->setGeometry(node->CaptionRect.translated(origin));
	}
}

QVector<CRolloutLayout::SPlacement> CRolloutLayout::placements() const
{
	computeLayout(m_ComputedWidth > 0 && m_Valid ? m_ComputedWidth : rolloutWidth());
	return m_Placements;
}

QVector<CRolloutLayout::SGroupPlacement> CRolloutLayout::groups() const
{
	computeLayout(m_ComputedWidth > 0 && m_Valid ? m_ComputedWidth : rolloutWidth());
	return m_GroupPlacements;
}

CRolloutLayout::SPlacement CRolloutLayout::placement(const QString &id) const
{
	for (const SPlacement &p : placements())
		if (p.Id == id)
			return p;
	return SPlacement();
}

int CRolloutLayout::rowCount() const
{
	computeLayout(m_ComputedWidth > 0 && m_Valid ? m_ComputedWidth : rolloutWidth());
	return m_RowCounter;
}

CRolloutLayout::SCell CRolloutLayout::measure(SNode *node) const
{
	const SMetrics &m = m_Metrics;
	const QWidget *context = node->Widget ? node->Widget : parentWidget();
	const QFontMetrics fm = context->fontMetrics();
	const int fontHeight = fm.height();
	SCell cell;

	const bool fixedWidth = node->A.Width >= 0;
	const int fixedPixels = fixedWidth ? scaled(node->A.Width) : 0;
	const int fixedHeight = node->A.Height >= 0 ? scaled(node->A.Height) : -1;
	const int captionWidth = node->Caption ? fm.horizontalAdvance(static_cast<CElidedLabel *>(node->Caption)->text()) + 1 : 0;

	switch (node->Kind)
	{
	case KindLabel: {
		const int natural = fm.horizontalAdvance(static_cast<CElidedLabel *>(node->Widget)->text()) + scaled(2);
		cell.Width = fixedWidth ? fixedPixels : natural;
		cell.Shrinkable = !fixedWidth;
		cell.MinWidth = m.MinTextWidth;
		cell.Height = fixedHeight >= 0 ? fixedHeight : std::max(m.LabelHeight, fontHeight);
		break;
	}
	case KindCheckBox: {
		const QCheckBox *box = static_cast<QCheckBox *>(node->Widget);
		const int indicator = box->style()->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, box);
		const int spacing = box->style()->pixelMetric(QStyle::PM_CheckBoxLabelSpacing, nullptr, box);
		const int text = box->text().isEmpty() ? 0 : spacing + fm.horizontalAdvance(box->text());
		const int natural = indicator + text + scaled(2);
		cell.Width = fixedWidth ? fixedPixels : natural;
		cell.Shrinkable = !fixedWidth;
		cell.MinWidth = indicator + scaled(2) + (box->text().isEmpty() ? 0 : spacing + m.MinTextWidth);
		cell.Height = fixedHeight >= 0 ? fixedHeight : std::max(m.CheckHeight, fontHeight);
		break;
	}
	case KindSpinner:
	case KindColor: {
		cell.CaptionWidth = captionWidth;
		const int gap = captionWidth > 0 ? m.CaptionGap : 0;
		const int minimum = captionWidth + gap + m.MinFieldWidth;
		cell.MinWidth = minimum;
		if (fixedWidth)
			cell.Width = captionWidth + gap + fixedPixels;
		else
		{
			cell.Fill = true;
			cell.Width = minimum;
		}
		const int base = node->Kind == KindSpinner ? std::max(m.SpinnerHeight, fontHeight + 1) : std::max(m.ColorHeight, fontHeight + 1);
		cell.Height = fixedHeight >= 0 ? fixedHeight : base;
		break;
	}
	case KindDropDown: {
		cell.CaptionBlock = node->Caption ? std::max(m.DropDownCaptionHeight, fontHeight) + m.DropDownCaptionGap : 0;
		cell.MinWidth = m.MinFieldWidth;
		if (fixedWidth)
			cell.Width = fixedPixels;
		else
		{
			cell.Fill = true;
			cell.Width = m.MinFieldWidth;
		}
		cell.Height = cell.CaptionBlock + std::max(m.DropDownHeight, fontHeight + 6);
		break;
	}
	case KindButton:
	case KindMapButton: {
		cell.MinWidth = m.MinFieldWidth;
		if (fixedWidth)
			cell.Width = fixedPixels;
		else
		{
			cell.Fill = true;
			cell.Width = m.MinFieldWidth;
		}
		const int base = node->Kind == KindButton ? m.ButtonHeight : m.MapButtonHeight;
		cell.Height = fixedHeight >= 0 ? fixedHeight : std::max(base, fontHeight + 8);
		break;
	}
	case KindRadioButtons: {
		cell.CaptionBlock = node->Caption ? std::max(m.DropDownCaptionHeight, fontHeight) + m.DropDownCaptionGap : 0;
		const int items = node->Items.size();
		const int rows = std::max(1, (items + node->Columns - 1) / node->Columns);
		const int itemHeight = std::max(m.CheckHeight, fontHeight);
		cell.MinWidth = m.MinFieldWidth;
		if (fixedWidth)
			cell.Width = fixedPixels;
		else
		{
			cell.Fill = true;
			cell.Width = m.MinFieldWidth;
		}
		cell.Height = cell.CaptionBlock + rows * itemHeight + (rows - 1) * m.RadioRowGap;
		break;
	}
	case KindWidget: {
		const QWidget *widget = node->Widget;
		cell.MinWidth = widget ? widget->minimumSizeHint().width() : m.MinFieldWidth;
		if (fixedWidth)
			cell.Width = fixedPixels;
		else
		{
			cell.Fill = true;
			cell.Width = cell.MinWidth;
		}
		cell.Height = fixedHeight >= 0 ? fixedHeight : (widget ? widget->sizeHint().height() : m.LabelHeight);
		break;
	}
	}
	return cell;
}

void CRolloutLayout::placeNode(SNode *node, const SCell &cell, const QRect &unit) const
{
	const SMetrics &m = m_Metrics;
	const QPoint offset(scaled(node->A.OffsetX), scaled(node->A.OffsetY));
	node->Rect = unit;
	node->CaptionRect = QRect();
	node->ItemRects.clear();

	switch (node->Kind)
	{
	case KindSpinner:
	case KindColor: {
		if (node->Caption)
		{
			const int gap = m.CaptionGap;
			const int fontHeight = node->Caption->fontMetrics().height();
			const int captionHeight = std::min(unit.height(), std::max(m.LabelHeight, fontHeight));
			node->CaptionRect = QRect(unit.x(), unit.y() + (unit.height() - captionHeight) / 2, std::min(cell.CaptionWidth, unit.width()), captionHeight);
			const int fieldX = unit.x() + cell.CaptionWidth + gap;
			node->ControlRect = QRect(fieldX, unit.y(), std::max(0, unit.right() + 1 - fieldX), unit.height());
		}
		else
			node->ControlRect = unit;
		break;
	}
	case KindDropDown: {
		if (node->Caption)
		{
			node->CaptionRect = QRect(unit.x(), unit.y(), unit.width(), cell.CaptionBlock - m.DropDownCaptionGap);
			node->ControlRect = QRect(unit.x(), unit.y() + cell.CaptionBlock, unit.width(), unit.height() - cell.CaptionBlock);
		}
		else
			node->ControlRect = unit;
		break;
	}
	case KindRadioButtons: {
		if (node->Caption)
			node->CaptionRect = QRect(unit.x(), unit.y(), unit.width(), cell.CaptionBlock - m.DropDownCaptionGap);
		const int columns = node->Columns;
		const int fontHeight = node->Widget ? node->Widget->fontMetrics().height() : m.CheckHeight;
		const int itemHeight = std::max(m.CheckHeight, fontHeight);
		const int gap = m.ColumnGap;
		for (int i = 0; i < node->Items.size(); ++i)
		{
			const int row = i / columns;
			const int column = i % columns;
			const int x0 = unit.x() + (column * (unit.width() + gap)) / columns;
			const int x1 = unit.x() + ((column + 1) * (unit.width() + gap)) / columns - gap;
			node->ItemRects.append(QRect(x0, unit.y() + cell.CaptionBlock + row * (itemHeight + m.RadioRowGap), x1 - x0, itemHeight));
		}
		node->ControlRect = QRect(unit.x(), unit.y() + cell.CaptionBlock, unit.width(), unit.height() - cell.CaptionBlock);
		break;
	}
	default:
		node->ControlRect = unit;
		break;
	}

	// `offset` moves the control after the flow has placed it, and does not move what follows
	if (!offset.isNull())
	{
		node->Rect.translate(offset);
		node->ControlRect.translate(offset);
		if (!node->CaptionRect.isNull())
			node->CaptionRect.translate(offset);
		for (QRect &item : node->ItemRects)
			item.translate(offset);
	}
}

int CRolloutLayout::layoutRow(const std::vector<SNode *> &row, int columns, int left, int width, int top, int groupIndex) const
{
	const SMetrics &m = m_Metrics;
	const int n = int(row.size());
	std::vector<SCell> cells;
	cells.reserve(n);
	int rowHeight = 0;
	for (SNode *node : row)
	{
		cells.push_back(measure(node));
		rowHeight = std::max(rowHeight, cells.back().Height);
	}

	// the equal columns
	columns = std::max(columns, n);
	std::vector<QRect> column(columns);
	for (int i = 0; i < columns; ++i)
	{
		const int x0 = left + (i * (width + m.ColumnGap)) / columns;
		const int x1 = left + ((i + 1) * (width + m.ColumnGap)) / columns - m.ColumnGap;
		column[i] = QRect(x0, top, x1 - x0, rowHeight);
	}

	auto alignOf = [](const SNode *node) { return node->A.Align == SAttrs::AlignDefault ? SAttrs::AlignLeft : node->A.Align; };

	std::vector<int> x(n);
	std::vector<int> w(n);
	TMode mode = ModeColumns;

	// rule 10, attempt 1: every control fits its column
	bool fits = true;
	for (int i = 0; i < n; ++i)
	{
		w[i] = cells[i].Fill ? column[i].width() : cells[i].Width;
		if (w[i] > column[i].width())
			fits = false;
	}
	auto position = [&](bool clampToRow) {
		for (int i = 0; i < n; ++i)
		{
			const QRect &c = column[i];
			switch (alignOf(row[i]))
			{
			case SAttrs::AlignCenter: x[i] = c.x() + (c.width() - w[i]) / 2; break;
			case SAttrs::AlignRight: x[i] = c.x() + c.width() - w[i]; break;
			default: x[i] = c.x(); break;
			}
			if (clampToRow)
			{
				x[i] = std::min(x[i], left + width - w[i]);
				x[i] = std::max(x[i], left);
			}
		}
	};

	if (fits)
		position(false);
	else
	{
		// attempt 2: columns, the wide controls reach into the free space beside their column
		mode = ModeOverflow;
		bool ok = n > 1;
		for (int i = 0; i < n && ok; ++i)
			if (w[i] > width)
				ok = false;
		if (ok)
		{
			position(true);
			for (int i = 0; i + 1 < n && ok; ++i)
				if (x[i + 1] - (x[i] + w[i]) < m.MinSeparation)
					ok = false;
		}
		if (!ok)
		{
			// attempt 3: packed in order
			mode = ModePacked;
			const int gaps = (n - 1) * m.ColumnGap;
			int available = width - gaps;
			int fixedTotal = 0;
			int fills = 0;
			int fillMinimum = 0;
			for (int i = 0; i < n; ++i)
			{
				if (cells[i].Fill)
				{
					++fills;
					fillMinimum += cells[i].MinWidth;
					w[i] = cells[i].MinWidth;
				}
				else
				{
					fixedTotal += cells[i].Width;
					w[i] = cells[i].Width;
				}
			}
			int deficit = fixedTotal + fillMinimum - available;
			if (deficit <= 0)
			{
				// the fills share what is left
				int leftover = available - fixedTotal - fillMinimum;
				if (fills > 0)
				{
					int given = 0;
					for (int i = 0; i < n; ++i)
					{
						if (!cells[i].Fill)
							continue;
						const int share = (leftover - given) / std::max(1, fills);
						w[i] += share;
						given += share;
						--fills;
					}
				}
			}
			else
			{
				// give up width: first the text of labels and check boxes, then everything that has some to give
				for (int pass = 0; pass < 2 && deficit > 0; ++pass)
				{
					int room = 0;
					for (int i = 0; i < n; ++i)
						if (pass == 1 || cells[i].Shrinkable)
							room += std::max(0, w[i] - cells[i].MinWidth);
					if (room <= 0)
						continue;
					const int take = std::min(deficit, room);
					int taken = 0;
					int remaining = room;
					for (int i = 0; i < n; ++i)
					{
						if (!(pass == 1 || cells[i].Shrinkable))
							continue;
						const int own = std::max(0, w[i] - cells[i].MinWidth);
						if (own == 0)
							continue;
						const int part = remaining > 0 ? int(std::floor(double(take - taken) * own / remaining + 0.5)) : 0;
						const int cut = std::min(own, part);
						w[i] -= cut;
						taken += cut;
						remaining -= own;
					}
					deficit -= taken;
				}
			}
			int cursor = left;
			for (int i = 0; i < n; ++i)
			{
				x[i] = cursor;
				cursor += w[i] + m.ColumnGap;
			}
			// a run of right aligned controls at the end of the row sits at the right edge
			int firstRight = n;
			while (firstRight > 0 && alignOf(row[firstRight - 1]) == SAttrs::AlignRight)
				--firstRight;
			if (firstRight < n)
			{
				const int end = x[n - 1] + w[n - 1];
				const int shift = (left + width) - end;
				if (shift > 0)
					for (int i = firstRight; i < n; ++i)
						x[i] += shift;
			}
		}
	}

	// the cells are in place horizontally; centre them in the row and fix the results
	for (int i = 0; i < n; ++i)
	{
		SNode *node = row[i];
		const QRect unit(x[i], top + (rowHeight - cells[i].Height) / 2, w[i], cells[i].Height);
		placeNode(node, cells[i], unit);

		SPlacement p;
		p.Id = node->Id;
		p.Kind = node->Kind;
		p.Row = m_RowCounter;
		p.Column = i;
		p.Columns = columns;
		p.GroupIndex = groupIndex;
		p.Mode = mode;
		p.Align = alignOf(node);
		p.Rect = node->Rect;
		p.ControlRect = node->ControlRect;
		p.CaptionRect = node->CaptionRect;
		p.ColumnRect = column[i];
		p.InnerRect = QRect(left, top, width, rowHeight);
		p.RowRect = QRect(left, top, width, rowHeight);
		m_Placements.append(p);
	}
	++m_RowCounter;
	return top + rowHeight;
}

int CRolloutLayout::layoutGroup(SNode *group, int left, int width, int top, int parentGroup) const
{
	const SMetrics &m = m_Metrics;
	const int titleHeight = group->Box ? group->Box->titleHeight() : 0;
	const int insetTop = titleHeight + m.GroupInsetTop;

	const int index = m_GroupPlacements.size();
	SGroupPlacement placement;
	placement.Title = group->Box ? group->Box->title() : QString();
	placement.Parent = parentGroup;
	m_GroupPlacements.append(placement);

	int bottom = top + insetTop;
	if (!group->Children.empty())
		bottom = layoutList(group->Children, left + m.GroupInsetX, width - 2 * m.GroupInsetX, top + insetTop, index);
	const int height = bottom - top + m.GroupInsetBottom;
	group->Rect = QRect(left, top, width, height);
	m_GroupPlacements[index].Rect = group->Rect;
	return top + height;
}

int CRolloutLayout::layoutList(const std::vector<std::unique_ptr<SNode>> &nodes, int left, int width, int top, int groupIndex) const
{
	int y = top;
	bool first = true;
	size_t i = 0;
	while (i < nodes.size())
	{
		SNode *node = nodes[i].get();
		if (!node->IsGroup && (!node->Widget || node->Collapsed))
		{
			// the widget was taken out of the layout, or is collapsed
			++i;
			continue;
		}
		if (!first)
			y += m_Metrics.RowGap;
		first = false;
		if (node->IsGroup)
		{
			y = layoutGroup(node, left, width, y, groupIndex);
			++i;
			continue;
		}
		const int across = std::max(1, node->A.Across);
		std::vector<SNode *> row;
		row.push_back(node);
		++i;
		while (int(row.size()) < across && i < nodes.size() && !nodes[i]->IsGroup)
		{
			if (nodes[i]->Widget && !nodes[i]->Collapsed)
				row.push_back(nodes[i].get());
			++i;
		}
		y = layoutRow(row, across, left, width, y, groupIndex);
	}
	return y;
}

void CRolloutLayout::computeLayout(int totalWidth) const
{
	if (m_Valid && m_ComputedWidth == totalWidth)
		return;
	m_Placements.clear();
	m_GroupPlacements.clear();
	m_RowCounter = 0;
	const int margin = m_Metrics.Margin;
	const int bottom = layoutList(m_Roots, margin, totalWidth - 2 * margin, margin, -1);
	m_ComputedHeight = bottom + margin;
	m_ComputedWidth = totalWidth;
	m_Valid = true;
}

} // namespace NLMTLUI
