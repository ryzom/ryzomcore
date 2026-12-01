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
#include "sys_info_d3d_widget.h"

#include "system.h"

CSysInfoD3DWidget::CSysInfoD3DWidget(QWidget *parent)
    : QWidget(parent)
{
	setupUi(this);

	const CLIENT_CONFIG::CHardware::CDirect3DInfo &info = CSystem::GetInstance().Hardware.getDirect3DInfo();
	descriptionLabel->setText(QString::fromUtf8(info.Description.c_str()));
	driverLabel->setText(QString::fromUtf8(info.Driver.c_str()));
	versionLabel->setText(QString::fromUtf8(info.DriverVersion.c_str()));
}

CSysInfoD3DWidget::~CSysInfoD3DWidget()
{
}
