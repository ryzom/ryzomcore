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

// system_information_dlg.cpp : implementation file
//

#include "StdAfx.h"
#include "client_config.h"
#include "system_information_dlg.h"

// ***************************************************************************

namespace {

/// What the computer is, with the graphics card the game renders on; the primary display adapter, a row that is
/// there when it is another device; and the 3D driver the game takes for Auto
const int s_RowCount = 7;
const int s_PrimaryRow = 5;
const int s_Labels[s_RowCount] = { IDC_SYS_INFO_OS_TEXT, IDC_SYS_INFO_CPU_TEXT, IDC_SYS_INFO_PHY_MEM_TEXT, IDC_SYS_INFO_VIDEO_TEXT, IDC_SYS_INFO_VIDEO_DRIVER_TEXT, IDC_SYS_INFO_PRIMARY_TEXT, IDC_SYS_INFO_AUTO_TEXT };
const int s_Values[s_RowCount] = { IDC_SYS_INFO_OS, IDC_SYS_INFO_CPU, IDC_SYS_INFO_PHY_MEM, IDC_SYS_INFO_VIDEO, IDC_SYS_INFO_VIDEO_DRIVER, IDC_SYS_INFO_PRIMARY, IDC_SYS_INFO_AUTO };

/// Whether each 3D driver starts on this computer: a row for each driver that is installed
const int s_DriverCount = 4;
const CLIENT_CONFIG::TDriver3D s_Drivers[s_DriverCount] = { CLIENT_CONFIG::Driver3DOpenGL, CLIENT_CONFIG::Driver3DOpenGL3, CLIENT_CONFIG::Driver3DDirect3D, CLIENT_CONFIG::Driver3DOpenGLES3 };
const int s_DriverLabels[s_DriverCount] = { IDC_SYS_INFO_OPENGL_TEXT, IDC_SYS_INFO_OPENGL3_TEXT, IDC_SYS_INFO_DIRECT3D_TEXT, IDC_SYS_INFO_OPENGLES3_TEXT };
const int s_DriverValues[s_DriverCount] = { IDC_SYS_INFO_OPENGL, IDC_SYS_INFO_OPENGL3, IDC_SYS_INFO_DIRECT3D, IDC_SYS_INFO_OPENGLES3 };

} /* anonymous namespace */

// ***************************************************************************
// CSystemInformationDlg dialog
// ***************************************************************************

CSystemInformationDlg::CSystemInformationDlg(CWnd *pParent /*=nullptr*/)
    : CBaseDialog(CSystemInformationDlg::IDD, pParent)
{
	//{{AFX_DATA_INIT(CSystemInformationDlg)
	//}}AFX_DATA_INIT
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CSystemInformationDlg, CBaseDialog)
	//{{AFX_MSG_MAP(CSystemInformationDlg)
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************
// CSystemInformationDlg message handlers
// ***************************************************************************

BOOL CSystemInformationDlg::OnInitDialog()
{
	CBaseDialog::OnInitDialog();

	const CLIENT_CONFIG::CHardware &hardware = theApp.getSystem().Hardware;
	const CLIENT_CONFIG::CHardware::CSystemInfo &info = hardware.getSystemInfo();
	setText(IDC_SYS_INFO_OS, info.OS);
	setText(IDC_SYS_INFO_CPU, info.CPU);
	setText(IDC_SYS_INFO_PHY_MEM, info.PhysicalMemory);

	// a driver that is not installed has no row
	for (int i = 0; i < s_DriverCount; ++i)
	{
		int show = hardware.isDriver3DInstalled(s_Drivers[i]) ? SW_SHOWNA : SW_HIDE;
		GetDlgItem(s_DriverLabels[i])->ShowWindow(show);
		GetDlgItem(s_DriverValues[i])->ShowWindow(show);
	}

	return TRUE; // return TRUE unless you set the focus to a control
	             // EXCEPTION: OCX Property Pages should return FALSE
}

// ***************************************************************************

void CSystemInformationDlg::retranslateTexts()
{
	const CSystem &system = theApp.getSystem();

	// The graphics card the game renders on, as the probes of the drivers tell it; and the primary display adapter
	// in a row of its own when that is another device
	CLIENT_CONFIG::CGameVideoDevice device;
	system.Probes.getGameVideoDevice(system.Hardware, device);
	setText(IDC_SYS_INFO_VIDEO, device.Device);
	setText(IDC_SYS_INFO_VIDEO_DRIVER, device.DriverVersion);
	setText(IDC_SYS_INFO_PRIMARY, device.PrimaryAdapter);
	int show = device.PrimaryAdapter.empty() ? SW_HIDE : SW_SHOWNA;
	GetDlgItem(IDC_SYS_INFO_PRIMARY_TEXT)->ShowWindow(show);
	GetDlgItem(IDC_SYS_INFO_PRIMARY)->ShowWindow(show);

	// the driver the game takes for Auto; no driver when none is installed
	CLIENT_CONFIG::TDriver3D autoDriver = system.Hardware.getAutoDriver3D();
	setText(IDC_SYS_INFO_AUTO, autoDriver == CLIENT_CONFIG::Driver3DAuto ? std::string() : CLIENT_CONFIG::getDriver3DText(autoDriver));

	for (int i = 0; i < s_DriverCount; ++i)
		setText(s_DriverValues[i], CLIENT_CONFIG::getDriverStateText(system.Probes.getResult(s_Drivers[i])));
}

// ***************************************************************************

void CSystemInformationDlg::layout()
{
	// the group box takes the page
	CFormLayout form = getLayout();
	const int x = FORM::PageMargin;
	const int y = FORM::PageMargin;
	const int width = FORM::PageWidth - 2 * FORM::PageMargin;
	form.place(GetDlgItem(IDC_SYS_INFO_GROUP), x, y, width, FORM::PageHeight - 2 * FORM::PageMargin);

	// the rows that are shown
	int labels[s_RowCount + s_DriverCount];
	int values[s_RowCount + s_DriverCount];
	int count = 0;
	for (int i = 0; i < s_RowCount; ++i)
	{
		if (i == s_PrimaryRow && !(GetDlgItem(s_Values[i])->GetStyle() & WS_VISIBLE))
			continue;
		labels[count] = s_Labels[i];
		values[count] = s_Values[i];
		++count;
	}
	const CLIENT_CONFIG::CHardware &hardware = theApp.getSystem().Hardware;
	for (int i = 0; i < s_DriverCount; ++i)
	{
		if (!hardware.isDriver3DInstalled(s_Drivers[i]))
			continue;
		labels[count] = s_DriverLabels[i];
		values[count] = s_DriverValues[i];
		++count;
	}
	layoutInfoRows(form, labels, values, count, x + FORM::GroupLeft, y + FORM::GroupTop, width - FORM::GroupLeft - FORM::GroupRight);
}

// ***************************************************************************
