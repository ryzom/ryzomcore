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

#ifndef WIDGETBASE_H
#define WIDGETBASE_H

#include <QWidget>

#include "nel/misc/types_nl.h"

namespace CLIENT_CONFIG {
struct CSettings;
}

/**
 @brief Base class for the config tool's settings page widgets.
 @details A page shows a part of the settings (client_config_common/settings.h) and reads it back. What the
          settings are in the configuration file is not its business.
*/
class CWidgetBase : public QWidget
{
	Q_OBJECT

public:
	CWidgetBase(QWidget *parent = nullptr)
	    : QWidget(parent)
	    , m_Loading(false)
	{
	}
	~CWidgetBase() { }

	/**
	 @brief Tells the widget to show the settings.
	*/
	void load(const CLIENT_CONFIG::CSettings &settings)
	{
		m_Loading = true;
		loadSettings(settings);
		m_Loading = false;
	}

	/**
	 @brief Tells the widget to put what it shows into the settings.
	*/
	virtual void save(CLIENT_CONFIG::CSettings &settings) const = 0;

	/**
	 @brief Tells the widget to set its texts that are not the labels of its form (the values beside the sliders,
	        the lists), once the language is loaded and each time it changes.
	*/
	void retranslate()
	{
		m_Loading = true;
		retranslateTexts();
		m_Loading = false;
	}

signals:
	/**
	 @brief Emitted when the user changes a setting.
	*/
	void changed();

protected:
	virtual void loadSettings(const CLIENT_CONFIG::CSettings &settings) = 0;
	virtual void retranslateTexts() { }

	/// The widget is setting its controls: their signals are not changes of the user
	bool isLoading() const { return m_Loading; }

protected slots:
	/**
	 @brief Triggered when something changes in the widget, emits the changed() signal unless the widget itself
	        is setting its controls.
	*/
	void onSomethingChanged()
	{
		if (!m_Loading)
			emit changed();
	}

private:
	bool m_Loading;
};

#endif
