// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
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

#ifndef SYSINFOWIDGET_H
#define SYSINFOWIDGET_H

#include "ui_sys_info_widget.h"

#include "widget_base.h"

/**
 @brief The system information page of the configuration tool
 @details What the computer is, the 3D driver the game takes for Auto, and whether each 3D driver that is installed
          starts on this computer, which is known once its probe is back (client_config_common/driver_probe.h).
*/
class CSysInfoWidget : public CWidgetBase, public Ui::sys_info_widget
{
	Q_OBJECT
public:
	CSysInfoWidget(QWidget *parent = nullptr);
	virtual ~CSysInfoWidget();

	void save(CLIENT_CONFIG::CSettings &settings) const NL_OVERRIDE;

protected:
	void loadSettings(const CLIENT_CONFIG::CSettings &settings) NL_OVERRIDE;
	/// Shows what is known of the drivers, in the language that is loaded
	void retranslateTexts() NL_OVERRIDE;
};

#endif // SYSINFOWIDGET_H
