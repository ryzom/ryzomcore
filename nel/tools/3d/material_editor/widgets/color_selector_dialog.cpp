/**
 * \file color_selector_dialog.cpp
 * \brief The colour selector: the legacy modeless colour dialog, retargeted at the swatch that was clicked.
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

#include "widgets/color_selector_dialog.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "widgets/color_field.h"
#include "widgets/color_swatch.h"
#include "widgets/gradient_slider.h"
#include "widgets/spinner.h"

namespace NLMTLUI {

namespace {

QPointer<CColorSelectorDialog> s_Shared;

QRgb toQRgb(const ColorMath::SRgb &rgb)
{
	return qRgb(rgb.R, rgb.G, rgb.B);
}

} // namespace

CColorSelectorDialog::CColorSelectorDialog(QWidget *parent)
    : QDialog(parent)
{
	buildUi();
	m_Model.setRgb(ColorMath::SRgb());
	refresh();
}

CColorSelectorDialog::~CColorSelectorDialog()
{
	// the swatch is not left in a gesture when the dialog goes away
	finishSession();
}

CColorSelectorDialog *CColorSelectorDialog::shared(QWidget *parent)
{
	if (!s_Shared)
		s_Shared = new CColorSelectorDialog(parent);
	return s_Shared.data();
}

CColorSelectorDialog *CColorSelectorDialog::current()
{
	return s_Shared.data();
}

void CColorSelectorDialog::buildUi()
{
	setWindowFlags(Qt::Tool | Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
	setWindowTitle(tr("Color Selector"));
	setSizeGripEnabled(false);

	QVBoxLayout *outer = new QVBoxLayout(this);
	outer->setContentsMargins(8, 8, 8, 8);
	outer->setSpacing(8);
	outer->setSizeConstraint(QLayout::SetFixedSize);

	QHBoxLayout *top = new QHBoxLayout;
	top->setSpacing(12);

	// the field and the whiteness strip
	QHBoxLayout *left = new QHBoxLayout;
	left->setSpacing(4);
	m_Field = new CColorField(this);
	left->addWidget(m_Field, 0, Qt::AlignTop);
	m_Whiteness = new CGradientSlider(Qt::Vertical, this);
	m_Whiteness->setFixedHeight(m_Field->sizeHint().height());
	m_Whiteness->setToolTip(tr("Whiteness"));
	left->addWidget(m_Whiteness, 0, Qt::AlignTop);
	top->addLayout(left);

	// the sliders
	const QString names[6] = { tr("Red"), tr("Green"), tr("Blue"), tr("Hue"), tr("Sat"), tr("Value") };
	const int rows[6] = { 0, 1, 2, 4, 5, 6 };
	QGridLayout *grid = new QGridLayout;
	grid->setHorizontalSpacing(6);
	grid->setVerticalSpacing(5);
	grid->setRowMinimumHeight(3, 10);
	for (int i = 0; i < 6; ++i)
	{
		QLabel *label = new QLabel(names[i], this);
		m_Sliders[i] = new CGradientSlider(Qt::Horizontal, this);
		m_Sliders[i]->setMinimumWidth(150);
		m_Spinners[i] = new CSpinner(this);
		m_Spinners[i]->setKind(CSpinner::Integer);
		m_Spinners[i]->setRange(0, 255);
		m_Spinners[i]->setFixedWidth(50);
		m_Spinners[i]->setFixedHeight(m_Spinners[i]->sizeHint().height());
		grid->addWidget(label, rows[i], 0, Qt::AlignLeft | Qt::AlignVCenter);
		grid->addWidget(m_Sliders[i], rows[i], 1, Qt::AlignVCenter);
		grid->addWidget(m_Spinners[i], rows[i], 2, Qt::AlignVCenter);
		connectSlider(i);
	}
	grid->setColumnStretch(1, 1);
	top->addLayout(grid, 1);
	top->setAlignment(grid, Qt::AlignTop);
	outer->addLayout(top);

	// the swatch and the buttons
	QHBoxLayout *bottom = new QHBoxLayout;
	bottom->setSpacing(6);
	m_Compare = new CColorCompare(this);
	bottom->addWidget(m_Compare, 0, Qt::AlignBottom);
	bottom->addStretch(1);
	m_ResetButton = new QPushButton(tr("Reset"), this);
	m_CloseButton = new QPushButton(tr("Close"), this);
	m_ResetButton->setAutoDefault(false);
	m_CloseButton->setAutoDefault(false);
	bottom->addWidget(m_ResetButton, 0, Qt::AlignBottom);
	bottom->addWidget(m_CloseButton, 0, Qt::AlignBottom);
	outer->addLayout(bottom);

	connect(m_Field, &CColorField::positionChanging, this, &CColorSelectorDialog::onFieldMoved);
	connect(m_Whiteness, &CGradientSlider::valueChanging, this, &CColorSelectorDialog::onWhiteness);
	connect(m_Whiteness, &CGradientSlider::valueEdited, this, &CColorSelectorDialog::onWhiteness);
	connect(m_Compare, &CColorCompare::originalClicked, this, &CColorSelectorDialog::reset);
	connect(m_ResetButton, &QPushButton::clicked, this, &CColorSelectorDialog::reset);
	connect(m_CloseButton, &QPushButton::clicked, this, &QDialog::accept);
}

void CColorSelectorDialog::connectSlider(int index)
{
	connect(m_Sliders[index], &CGradientSlider::valueChanging, this, [this, index](int value) { onChannel(index, value); });
	connect(m_Sliders[index], &CGradientSlider::valueEdited, this, [this, index](int value) { onChannel(index, value); });
	connect(m_Spinners[index], &CSpinner::valueChanging, this, [this, index](double value) { onChannel(index, int(value)); });
	connect(m_Spinners[index], &CSpinner::valueEdited, this, [this, index](double value) { onChannel(index, int(value)); });
}

QColor CColorSelectorDialog::color() const
{
	const ColorMath::SRgb rgb = m_Model.rgb();
	return QColor(rgb.R, rgb.G, rgb.B);
}

void CColorSelectorDialog::updateTitle()
{
	const QString what = m_Target ? m_Target->label() : QString();
	setWindowTitle(what.isEmpty() ? tr("Color Selector") : tr("Color Selector: %1").arg(what));
}

void CColorSelectorDialog::edit(CColorSwatch *swatch)
{
	if (!swatch)
		return;
	if (m_Target != swatch)
	{
		finishSession();
		m_Target = swatch;
		connect(swatch, &CColorSwatch::colorChanged, this, &CColorSelectorDialog::onTargetColorChanged);
		// a swatch that goes away while it is edited takes the dialog with it
		connect(swatch, &QObject::destroyed, this, &QWidget::close);

		m_Original = swatch->color();
		m_Model.setRgb(ColorMath::SRgb { m_Original.red(), m_Original.green(), m_Original.blue() });
		m_Compare->setOriginalColor(m_Original);
		refresh();
		updateTitle();
		swatch->beginDialogEdit();
	}
	show();
	raise();
	activateWindow();
}

void CColorSelectorDialog::finishSession()
{
	if (!m_Target)
		return;
	CColorSwatch *swatch = m_Target;
	m_Target = nullptr;
	disconnect(swatch, &CColorSwatch::colorChanged, this, &CColorSelectorDialog::onTargetColorChanged);
	disconnect(swatch, &QObject::destroyed, this, &QWidget::close);
	swatch->endDialogEdit(true);
	updateTitle();
}

void CColorSelectorDialog::done(int result)
{
	finishSession();
	QDialog::done(result);
}

void CColorSelectorDialog::setColor(const QColor &color)
{
	m_Model.setRgb(ColorMath::SRgb { color.red(), color.green(), color.blue() });
	refresh();
	publish();
}

void CColorSelectorDialog::reset()
{
	setColor(m_Original);
}

void CColorSelectorDialog::onChannel(int index, int value)
{
	if (m_Refreshing)
		return;
	if (index < 3)
		m_Model.setRgbChannel(index, value);
	else
		m_Model.setHsvComponent(index - 3, value);
	refresh();
	publish();
}

void CColorSelectorDialog::onFieldMoved(int hue, int blackness)
{
	if (m_Refreshing)
		return;
	ColorMath::SHbw hbw = m_Model.hbw();
	hbw.H = hue;
	hbw.B = blackness;
	m_Model.setHbw(hbw);
	refresh();
	publish();
}

void CColorSelectorDialog::onWhiteness(int value)
{
	if (m_Refreshing)
		return;
	ColorMath::SHbw hbw = m_Model.hbw();
	hbw.W = value;
	m_Model.setHbw(hbw);
	refresh();
	publish();
}

void CColorSelectorDialog::onTargetColorChanged(const QColor &color)
{
	if (m_Publishing || color == this->color())
		return;
	m_Model.setRgb(ColorMath::SRgb { color.red(), color.green(), color.blue() });
	refresh();
	emit colorChanged(this->color());
}

void CColorSelectorDialog::publish()
{
	const QColor current = color();
	if (m_Target)
	{
		m_Publishing = true;
		m_Target->changeFromDialog(current);
		m_Publishing = false;
	}
	emit colorChanged(current);
}

void CColorSelectorDialog::refresh()
{
	m_Refreshing = true;
	const ColorMath::SRgb rgb = m_Model.rgb();
	const ColorMath::SHsv hsv = m_Model.hsv();
	const ColorMath::SHbw hbw = m_Model.hbw();

	m_Field->setPosition(hbw.H, hbw.B);
	m_Field->setWhiteness(hbw.W);
	m_Whiteness->setValue(hbw.W);
	m_Compare->setNewColor(QColor(rgb.R, rgb.G, rgb.B));

	const int values[6] = { rgb.R, rgb.G, rgb.B, hsv.H, hsv.S, hsv.V };
	for (int i = 0; i < 6; ++i)
	{
		m_Sliders[i]->setValue(values[i]);
		m_Spinners[i]->setValue(values[i]);
	}

	// each strip shows the colour the slider would make
	QVector<QRgb> strip(256);
	for (int v = 0; v < 256; ++v)
	{
		ColorMath::SRgb moved = rgb;
		moved.R = v;
		strip[v] = toQRgb(moved);
	}
	m_Sliders[0]->setGradient(strip);
	for (int v = 0; v < 256; ++v)
	{
		ColorMath::SRgb moved = rgb;
		moved.G = v;
		strip[v] = toQRgb(moved);
	}
	m_Sliders[1]->setGradient(strip);
	for (int v = 0; v < 256; ++v)
	{
		ColorMath::SRgb moved = rgb;
		moved.B = v;
		strip[v] = toQRgb(moved);
	}
	m_Sliders[2]->setGradient(strip);
	for (int v = 0; v < 256; ++v)
	{
		ColorMath::SHsv moved = hsv;
		moved.H = v;
		strip[v] = toQRgb(ColorMath::hsvToRgb(moved));
	}
	m_Sliders[3]->setGradient(strip);
	for (int v = 0; v < 256; ++v)
	{
		ColorMath::SHsv moved = hsv;
		moved.S = v;
		strip[v] = toQRgb(ColorMath::hsvToRgb(moved));
	}
	m_Sliders[4]->setGradient(strip);
	for (int v = 0; v < 256; ++v)
	{
		ColorMath::SHsv moved = hsv;
		moved.V = v;
		strip[v] = toQRgb(ColorMath::hsvToRgb(moved));
	}
	m_Sliders[5]->setGradient(strip);
	for (int v = 0; v < 256; ++v)
	{
		ColorMath::SHbw moved = hbw;
		moved.W = v;
		strip[v] = toQRgb(ColorMath::hbwToRgb(moved));
	}
	m_Whiteness->setGradient(strip);
	m_Refreshing = false;
}

} // namespace NLMTLUI
