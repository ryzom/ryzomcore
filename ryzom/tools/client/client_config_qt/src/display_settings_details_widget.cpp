// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2012  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include "stdpch.h"
#include "display_settings_details_widget.h"

#include "localize.h"

#include "client_config_common/settings.h"

CDisplaySettingsDetailsWidget::CDisplaySettingsDetailsWidget(QWidget *parent)
    : CWidgetBase(parent)
{
	setupUi(this);

	landscapeSlider->setRange(0, CLIENT_CONFIG::QualityCount - 1);
	charactersSlider->setRange(0, CLIENT_CONFIG::QualityCount - 1);
	fxSlider->setRange(0, CLIENT_CONFIG::QualityCount - 1);

	connect(landscapeSlider, SIGNAL(valueChanged(int)), this, SLOT(onSliderChange()));
	connect(charactersSlider, SIGNAL(valueChanged(int)), this, SLOT(onSliderChange()));
	connect(fxSlider, SIGNAL(valueChanged(int)), this, SLOT(onSliderChange()));
	connect(texturesSlider, SIGNAL(valueChanged(int)), this, SLOT(onSliderChange()));
}

CDisplaySettingsDetailsWidget::~CDisplaySettingsDetailsWidget()
{
}

void CDisplaySettingsDetailsWidget::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	landscapeSlider->setValue(settings.Quality[CLIENT_CONFIG::DetailLandscape]);
	charactersSlider->setValue(settings.Quality[CLIENT_CONFIG::DetailCharacters]);
	fxSlider->setValue(settings.Quality[CLIENT_CONFIG::DetailFX]);

	// the high level needs the high definition textures
	texturesSlider->setRange(0, settings.MaxTextureQuality);
	texturesSlider->setValue(settings.TextureQuality);

	updateLabels();
}

void CDisplaySettingsDetailsWidget::save(CLIENT_CONFIG::CSettings &settings) const
{
	settings.Quality[CLIENT_CONFIG::DetailLandscape] = landscapeSlider->value();
	settings.Quality[CLIENT_CONFIG::DetailCharacters] = charactersSlider->value();
	settings.Quality[CLIENT_CONFIG::DetailFX] = fxSlider->value();
	settings.TextureQuality = texturesSlider->value();
}

void CDisplaySettingsDetailsWidget::retranslateTexts()
{
	updateLabels();
}

void CDisplaySettingsDetailsWidget::onSliderChange()
{
	updateLabels();
	onSomethingChanged();
}

void CDisplaySettingsDetailsWidget::updateLabels()
{
	landscapeValLabel->setText(Localize::text(CLIENT_CONFIG::getQualityTextKey(landscapeSlider->value())));
	characterValLabel->setText(Localize::text(CLIENT_CONFIG::getQualityTextKey(charactersSlider->value())));
	fxValLabel->setText(Localize::text(CLIENT_CONFIG::getQualityTextKey(fxSlider->value())));
	texturesValLabel->setText(Localize::text(CLIENT_CONFIG::getTextureQualityTextKey(texturesSlider->value())));
}
