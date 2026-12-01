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

#ifndef GENERALSETTINGWIDGET_H
#define GENERALSETTINGWIDGET_H

#include "ui_general_settings_widget.h"
#include "widget_base.h"

#include "nel/misc/types_nl.h"

/**
 @brief The general settings page of the configuration tool
*/
class CGeneralSettingsWidget : public CWidgetBase, public Ui::general_settings_widget
{
	Q_OBJECT

public:
	CGeneralSettingsWidget(QWidget *parent = nullptr);
	virtual ~CGeneralSettingsWidget();

	void save(CLIENT_CONFIG::CSettings &settings) const NL_OVERRIDE;

signals:
	/**
	 @brief Emitted when the user chooses a language.
	*/
	void languageSelected(const QString &languageCode);

protected:
	void loadSettings(const CLIENT_CONFIG::CSettings &settings) NL_OVERRIDE;

private slots:
	void onLanguageChanged(int index);
};

#endif // GENERALSETTINGWIDGET_H
