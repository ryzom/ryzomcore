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

#ifndef SOUNDSETTINGSWIDGET_H
#define SOUNDSETTINGSWIDGET_H

#include "ui_sound_settings_widget.h"
#include "widget_base.h"

#include "client_config_common/settings.h"

class QButtonGroup;

/**
 @brief The sound settings page of the configuration tool
*/
class CSoundSettingsWidget : public CWidgetBase, public Ui::sound_settings_widget
{
	Q_OBJECT
public:
	CSoundSettingsWidget(QWidget *parent = nullptr);
	virtual ~CSoundSettingsWidget();

	void save(CLIENT_CONFIG::CSettings &settings) const NL_OVERRIDE;

protected:
	void loadSettings(const CLIENT_CONFIG::CSettings &settings) NL_OVERRIDE;
	void retranslateTexts() NL_OVERRIDE;

private slots:
	void onDriverClicked();
	void onTracksSliderChange();
	void onSoundChanged();

private:
	/**
	 @brief Updates the text on the tracks label.
	*/
	void updateTracksLabel();

	/**
	 @brief Enables the other controls when the sound is on.
	*/
	void updateState();

	QButtonGroup *m_DriverGroup;
	/// The driver that is selected, to tell a click that changes it from a click on what is selected already
	CLIENT_CONFIG::TSoundDriver m_Driver;
	/// The places of the tracks slider
	CLIENT_CONFIG::CTrackRange m_Range;
};

#endif // SOUNDSETTINGSWIDGET_H
