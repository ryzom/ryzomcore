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

#ifndef DISPLAYSETTINGSWIDGET_H
#define DISPLAYSETTINGSWIDGET_H

#include "ui_display_settings_widget.h"
#include "widget_base.h"
#include <nel/misc/types_nl.h>

#include "client_config_common/hardware.h"

class QButtonGroup;

/**
 @brief The display settings page of the configuration tool
*/
class CDisplaySettingsWidget : public CWidgetBase, public Ui::display_settings_widget
{
	Q_OBJECT
public:
	CDisplaySettingsWidget(QWidget *parent = nullptr);
	virtual ~CDisplaySettingsWidget();

	void save(CLIENT_CONFIG::CSettings &settings) const NL_OVERRIDE;

	/**
	 @brief Fills the video modes combo box with what is known of the modes of the selected driver, and selects the
	        mode of the settings in it. Also called when the probe of a driver tells something new: it changes
	        nothing of the settings.
	*/
	void updateVideoModes();

protected:
	void loadSettings(const CLIENT_CONFIG::CSettings &settings) NL_OVERRIDE;
	void retranslateTexts() NL_OVERRIDE;

private slots:
	/**
	 @brief The user clicked a driver: the video modes are those of that driver.
	*/
	void onDriverClicked();

	/**
	 @brief The user clicked full screen or window.
	*/
	void onWindowedClicked();

	/**
	 @brief The user selected a video mode.
	*/
	void onVideoModeChanged(int index);

private:
	/**
	 @brief The driver that is selected, Driver3DOther when none is.
	*/
	CLIENT_CONFIG::TDriver3D currentDriver() const;

	/**
	 @brief Enables the controls of the full screen mode or those of the window.
	*/
	void updateState();

	QButtonGroup *m_DriverGroup;
	/// Full screen (1) or window (0)
	QButtonGroup *m_ModeGroup;
	/// What is selected, to tell a click that changes it from a click on what is selected already
	CLIENT_CONFIG::TDriver3D m_Driver;
	bool m_FullScreen;
	/// The full screen mode of the settings: it stays until the user selects another one
	CLIENT_CONFIG::CVideoMode m_VideoMode;
	/// The modes the combo box lists
	std::vector<CLIENT_CONFIG::CVideoMode> m_VideoModes;
};

#endif // DISPLAYSETTINGSWIDGET_H
