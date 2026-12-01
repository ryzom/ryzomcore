// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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
#include "general_settings_widget.h"

#include "button_text.h"

#include "client_config_common/localization.h"
#include "client_config_common/settings.h"

CGeneralSettingsWidget::CGeneralSettingsWidget(QWidget *parent)
    : CWidgetBase(parent)
{
	setupUi(this);
	ButtonText::wrapAll(this);

	// the languages of the game, each under its own name
	const std::vector<CLIENT_CONFIG::CLanguage> &languages = CLIENT_CONFIG::getLanguages();
	for (size_t i = 0; i < languages.size(); ++i)
		languageComboBox->addItem(QString::fromUtf8(languages[i].Name.c_str()), QString::fromUtf8(languages[i].Code.c_str()));

	connect(languageComboBox, SIGNAL(currentIndexChanged(int)), this, SLOT(onLanguageChanged(int)));
	connect(saveConfigOnQuitCheckBox, SIGNAL(stateChanged(int)), this, SLOT(onSomethingChanged()));
	connect(lowPriorityProcessCheckBox, SIGNAL(stateChanged(int)), this, SLOT(onSomethingChanged()));
}

CGeneralSettingsWidget::~CGeneralSettingsWidget()
{
}

void CGeneralSettingsWidget::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	QString languageCode = QString::fromUtf8(settings.LanguageCode.c_str());
	int index = languageComboBox->findData(languageCode);
	if (index < 0)
	{
		// a language of the file the game does not have: it is shown as it is written, and stays until another
		// one is chosen
		languageComboBox->addItem(languageCode, languageCode);
		index = languageComboBox->count() - 1;
	}
	languageComboBox->setCurrentIndex(index);

	saveConfigOnQuitCheckBox->setChecked(settings.SaveConfig);
	lowPriorityProcessCheckBox->setChecked(settings.LowPriority);
}

void CGeneralSettingsWidget::save(CLIENT_CONFIG::CSettings &settings) const
{
	settings.LanguageCode = languageComboBox->itemData(languageComboBox->currentIndex()).toString().toUtf8().constData();
	settings.SaveConfig = saveConfigOnQuitCheckBox->isChecked();
	settings.LowPriority = lowPriorityProcessCheckBox->isChecked();
}

void CGeneralSettingsWidget::onLanguageChanged(int index)
{
	if (isLoading() || index < 0)
		return;

	emit languageSelected(languageComboBox->itemData(index).toString());
	emit changed();
}
