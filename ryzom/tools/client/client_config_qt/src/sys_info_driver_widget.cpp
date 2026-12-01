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
#include "sys_info_driver_widget.h"

#include "localize.h"
#include "system.h"

CSysInfoDriverWidget::CSysInfoDriverWidget(CLIENT_CONFIG::TDriver3D driver, QWidget *parent)
    : CWidgetBase(parent)
    , m_Driver(driver)
{
	setupUi(this);

	// the texts of the form that depend on the driver: its name, and what its device is told by
	groupBox->setProperty(Localize::KeyProperty, QLatin1String(CLIENT_CONFIG::getDriver3DTextKey(driver)));
	QLabel *const rowLabels[CLIENT_CONFIG::DriverPageRowCount] = { row1TextLabel, row2TextLabel, row3TextLabel };
	for (uint i = 0; i < CLIENT_CONFIG::DriverPageRowCount; ++i)
		rowLabels[i]->setProperty(Localize::KeyProperty, QLatin1String(CLIENT_CONFIG::getDriverPageRowKey(driver, i)));

#ifndef Q_OS_WIN
	// the note is about a setting of Windows
	gpuNoteLabel->hide();
#endif
}

CSysInfoDriverWidget::~CSysInfoDriverWidget()
{
}

void CSysInfoDriverWidget::save(CLIENT_CONFIG::CSettings & /* settings */) const
{
}

void CSysInfoDriverWidget::loadSettings(const CLIENT_CONFIG::CSettings & /* settings */)
{
}

void CSysInfoDriverWidget::retranslateTexts()
{
	const CLIENT_CONFIG::CDriverProbeResult &result = CSystem::GetInstance().Probes.getResult(m_Driver);
	stateLabel->setText(QString::fromUtf8(CLIENT_CONFIG::getDriverStateText(result).c_str()));
	QLabel *const rowLabels[CLIENT_CONFIG::DriverPageRowCount] = { row1Label, row2Label, row3Label };
	for (uint i = 0; i < CLIENT_CONFIG::DriverPageRowCount; ++i)
		rowLabels[i]->setText(QString::fromUtf8(CLIENT_CONFIG::getDriverPageRowValue(m_Driver, result, i).c_str()));

	// the report is set again only when it changed: the player may be reading it, somewhere down the text
	QString report = QString::fromUtf8(CLIENT_CONFIG::getDriverReportText(result).c_str());
	if (reportBox->toPlainText() != report)
		reportBox->setPlainText(report);
}
