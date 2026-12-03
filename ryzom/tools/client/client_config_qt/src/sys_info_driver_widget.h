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

#ifndef SYSINFODRIVERWIDGET_H
#define SYSINFODRIVERWIDGET_H

#include "ui_sys_info_driver_widget.h"

#include "widget_base.h"

#include "client_config_common/hardware.h"

/**
 @brief The information page of a 3D driver of the configuration tool
 @details Whether the driver starts on this computer, its device, and what the driver reports of itself: what the
          game gets with it, what the device can do, what the driver chose for its display, its extensions. The
          driver is probed in the background (client_config_common/driver_probe.h): the page says that it is
          being checked until its report is there.
*/
class CSysInfoDriverWidget : public CWidgetBase, public Ui::sys_info_driver_widget
{
	Q_OBJECT
public:
	CSysInfoDriverWidget(CLIENT_CONFIG::TDriver3D driver, QWidget *parent = nullptr);
	virtual ~CSysInfoDriverWidget();

	void save(CLIENT_CONFIG::CSettings &settings) const NL_OVERRIDE;

protected:
	void loadSettings(const CLIENT_CONFIG::CSettings &settings) NL_OVERRIDE;
	/// Shows what is known of the driver, in the language that is loaded
	void retranslateTexts() NL_OVERRIDE;

private:
	CLIENT_CONFIG::TDriver3D m_Driver;
};

#endif // SYSINFODRIVERWIDGET_H
