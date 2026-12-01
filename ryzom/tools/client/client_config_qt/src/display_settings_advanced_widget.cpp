// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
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
#include "display_settings_advanced_widget.h"

#include "button_text.h"

#include "client_config_common/settings.h"

CDisplaySettingsAdvancedWidget::CDisplaySettingsAdvancedWidget(QWidget *parent)
    : CWidgetBase(parent)
{
	setupUi(this);
	ButtonText::wrapAll(this);

	connect(texcompressionCheckBox, SIGNAL(clicked(bool)), this, SLOT(onSomethingChanged()));
	connect(vertexshaderCheckBox, SIGNAL(clicked(bool)), this, SLOT(onSomethingChanged()));
	connect(verticesagpCheckBox, SIGNAL(clicked(bool)), this, SLOT(onSomethingChanged()));
	connect(pixelshadersCheckBox, SIGNAL(clicked(bool)), this, SLOT(onSomethingChanged()));
}

CDisplaySettingsAdvancedWidget::~CDisplaySettingsAdvancedWidget()
{
}

void CDisplaySettingsAdvancedWidget::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	texcompressionCheckBox->setChecked(settings.DisableTextureCompression);
	vertexshaderCheckBox->setChecked(settings.DisableVertexProgram);
	verticesagpCheckBox->setChecked(settings.DisableVertexAGP);
	pixelshadersCheckBox->setChecked(settings.DisableTextureShader);
}

void CDisplaySettingsAdvancedWidget::save(CLIENT_CONFIG::CSettings &settings) const
{
	settings.DisableTextureCompression = texcompressionCheckBox->isChecked();
	settings.DisableVertexProgram = vertexshaderCheckBox->isChecked();
	settings.DisableVertexAGP = verticesagpCheckBox->isChecked();
	settings.DisableTextureShader = pixelshadersCheckBox->isChecked();
}
