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
    : CWidgetBase(parent)
{
	setupUi(this);

	const CLIENT_CONFIG::CHardware &hardware = CSystem::GetInstance().Hardware;
	const CLIENT_CONFIG::CHardware::CSystemInfo &info = hardware.getSystemInfo();
	osLabel->setText(QString::fromUtf8(info.OS.c_str()));
	cpuLabel->setText(QString::fromUtf8(info.CPU.c_str()));
	ramLabel->setText(QString::fromUtf8(info.PhysicalMemory.c_str()));

	// a driver that is not installed has no row
	openglTextLabel->setVisible(hardware.isDriver3DInstalled(CLIENT_CONFIG::Driver3DOpenGL));
	openglStateLabel->setVisible(hardware.isDriver3DInstalled(CLIENT_CONFIG::Driver3DOpenGL));
	opengl3TextLabel->setVisible(hardware.isDriver3DInstalled(CLIENT_CONFIG::Driver3DOpenGL3));
	opengl3StateLabel->setVisible(hardware.isDriver3DInstalled(CLIENT_CONFIG::Driver3DOpenGL3));
	direct3dTextLabel->setVisible(hardware.isDriver3DInstalled(CLIENT_CONFIG::Driver3DDirect3D));
	direct3dStateLabel->setVisible(hardware.isDriver3DInstalled(CLIENT_CONFIG::Driver3DDirect3D));
	opengles3TextLabel->setVisible(hardware.isDriver3DInstalled(CLIENT_CONFIG::Driver3DOpenGLES3));
	opengles3StateLabel->setVisible(hardware.isDriver3DInstalled(CLIENT_CONFIG::Driver3DOpenGLES3));
}

CSysInfoWidget::~CSysInfoWidget()
{
}

void CSysInfoWidget::save(CLIENT_CONFIG::CSettings & /* settings */) const
{
}

void CSysInfoWidget::loadSettings(const CLIENT_CONFIG::CSettings & /* settings */)
{
}

void CSysInfoWidget::retranslateTexts()
{
	const CSystem &system = CSystem::GetInstance();

	// The graphics card the game renders on, as the probes of the drivers tell it; and the primary display adapter
	// in a row of its own when that is another device
	CLIENT_CONFIG::CGameVideoDevice device;
	system.Probes.getGameVideoDevice(system.Hardware, device);
	gfxcardLabel->setText(QString::fromUtf8(device.Device.c_str()));
	gfxdriverLabel->setText(QString::fromUtf8(device.DriverVersion.c_str()));
	primaryAdapterLabel->setText(QString::fromUtf8(device.PrimaryAdapter.c_str()));
	primaryAdapterTextLabel->setVisible(!device.PrimaryAdapter.empty());
	primaryAdapterLabel->setVisible(!device.PrimaryAdapter.empty());

	// the driver the game takes for Auto; no driver when none is installed
	CLIENT_CONFIG::TDriver3D autoDriver = system.Hardware.getAutoDriver3D();
	autoDriverLabel->setText(autoDriver == CLIENT_CONFIG::Driver3DAuto ? QString() : QString::fromUtf8(CLIENT_CONFIG::getDriver3DText(autoDriver).c_str()));

	openglStateLabel->setText(QString::fromUtf8(CLIENT_CONFIG::getDriverStateText(system.Probes.getResult(CLIENT_CONFIG::Driver3DOpenGL)).c_str()));
	opengl3StateLabel->setText(QString::fromUtf8(CLIENT_CONFIG::getDriverStateText(system.Probes.getResult(CLIENT_CONFIG::Driver3DOpenGL3)).c_str()));
	direct3dStateLabel->setText(QString::fromUtf8(CLIENT_CONFIG::getDriverStateText(system.Probes.getResult(CLIENT_CONFIG::Driver3DDirect3D)).c_str()));
	opengles3StateLabel->setText(QString::fromUtf8(CLIENT_CONFIG::getDriverStateText(system.Probes.getResult(CLIENT_CONFIG::Driver3DOpenGLES3)).c_str()));
}
