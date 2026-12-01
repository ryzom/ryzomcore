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
#include "sys_info_widget.h"

#include "system.h"

CSysInfoWidget::CSysInfoWidget(QWidget *parent)
    : QWidget(parent)
{
	setupUi(this);

	const CLIENT_CONFIG::CHardware::CSystemInfo &info = CSystem::GetInstance().Hardware.getSystemInfo();
	osLabel->setText(QString::fromUtf8(info.OS.c_str()));
	cpuLabel->setText(QString::fromUtf8(info.CPU.c_str()));
	ramLabel->setText(QString::fromUtf8(info.PhysicalMemory.c_str()));
	gfxcardLabel->setText(QString::fromUtf8(info.VideoDevice.c_str()));
	gfxdriverLabel->setText(QString::fromUtf8(info.VideoDriverVersion.c_str()));
}

CSysInfoWidget::~CSysInfoWidget()
{
}
