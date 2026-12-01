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

const int s_RowCount = 5;
const int s_Labels[s_RowCount] = { IDC_SYS_INFO_OS_TEXT, IDC_SYS_INFO_CPU_TEXT, IDC_SYS_INFO_PHY_MEM_TEXT, IDC_SYS_INFO_VIDEO_TEXT, IDC_SYS_INFO_VIDEO_DRIVER_TEXT };
const int s_Values[s_RowCount] = { IDC_SYS_INFO_OS, IDC_SYS_INFO_CPU, IDC_SYS_INFO_PHY_MEM, IDC_SYS_INFO_VIDEO, IDC_SYS_INFO_VIDEO_DRIVER };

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

	const CLIENT_CONFIG::CHardware::CSystemInfo &info = theApp.getSystem().Hardware.getSystemInfo();
	setText(IDC_SYS_INFO_OS, info.OS);
	setText(IDC_SYS_INFO_CPU, info.CPU);
	setText(IDC_SYS_INFO_PHY_MEM, info.PhysicalMemory);
	setText(IDC_SYS_INFO_VIDEO, info.VideoDevice);
	setText(IDC_SYS_INFO_VIDEO_DRIVER, info.VideoDriverVersion);

	return TRUE; // return TRUE unless you set the focus to a control
	             // EXCEPTION: OCX Property Pages should return FALSE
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
	layoutInfoRows(form, s_Labels, s_Values, s_RowCount, x + FORM::GroupLeft, y + FORM::GroupTop, width - FORM::GroupLeft - FORM::GroupRight);
}

// ***************************************************************************
