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

// display_information_d3d_dlg.cpp : implementation file
//

#include "StdAfx.h"
#include "client_config.h"
#include "display_information_d3d_dlg.h"

// ***************************************************************************

namespace {

const int s_RowCount = 3;
const int s_Labels[s_RowCount] = { IDC_D3D_DESCRIPTION_TEXT, IDC_D3D_DRIVER_TEXT, IDC_D3D_DRIVER_VERSION_TEXT };
const int s_Values[s_RowCount] = { IDC_D3D_DESCRIPTION, IDC_D3D_DRIVER, IDC_D3D_DRIVER_VERSION };

} /* anonymous namespace */

// ***************************************************************************
// CDisplayInformationD3DDlg dialog
// ***************************************************************************

CDisplayInformationD3DDlg::CDisplayInformationD3DDlg(CWnd *pParent /*=nullptr*/)
    : CBaseDialog(CDisplayInformationD3DDlg::IDD, pParent)
{
	//{{AFX_DATA_INIT(CDisplayInformationD3DDlg)
	//}}AFX_DATA_INIT
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CDisplayInformationD3DDlg, CBaseDialog)
	//{{AFX_MSG_MAP(CDisplayInformationD3DDlg)
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************
// CDisplayInformationD3DDlg message handlers
// ***************************************************************************

BOOL CDisplayInformationD3DDlg::OnInitDialog()
{
	CBaseDialog::OnInitDialog();

	const CLIENT_CONFIG::CHardware::CDirect3DInfo &info = theApp.getSystem().Hardware.getDirect3DInfo();
	setText(IDC_D3D_DESCRIPTION, info.Description);
	setText(IDC_D3D_DRIVER, info.Driver);
	setText(IDC_D3D_DRIVER_VERSION, info.DriverVersion);

	return TRUE; // return TRUE unless you set the focus to a control
	             // EXCEPTION: OCX Property Pages should return FALSE
}

// ***************************************************************************

void CDisplayInformationD3DDlg::layout()
{
	// the group box takes the page
	CFormLayout form = getLayout();
	const int x = FORM::PageMargin;
	const int y = FORM::PageMargin;
	const int width = FORM::PageWidth - 2 * FORM::PageMargin;
	form.place(GetDlgItem(IDC_D3D_GROUP), x, y, width, FORM::PageHeight - 2 * FORM::PageMargin);
	layoutInfoRows(form, s_Labels, s_Values, s_RowCount, x + FORM::GroupLeft, y + FORM::GroupTop, width - FORM::GroupLeft - FORM::GroupRight);
}

// ***************************************************************************
