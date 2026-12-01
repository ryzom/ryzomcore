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

// driver_information_dlg.cpp : implementation file
//

#include "StdAfx.h"
#include "client_config.h"
#include "driver_information_dlg.h"

// ***************************************************************************

namespace {

/// The state of the driver, then the lines that name its device
const int s_RowCount = 1 + CLIENT_CONFIG::DriverPageRowCount;
const int s_Labels[s_RowCount] = { IDC_DRV_STATE_TEXT, IDC_DRV_ROW1_TEXT, IDC_DRV_ROW2_TEXT, IDC_DRV_ROW3_TEXT };
const int s_Values[s_RowCount] = { IDC_DRV_STATE, IDC_DRV_ROW1, IDC_DRV_ROW2, IDC_DRV_ROW3 };

/// Around the text of the report, as the text box of the Qt tool has it
const int s_TextMargin = 2;

} /* anonymous namespace */

// ***************************************************************************

CDriverInformationDlg::CDriverInformationDlg(CLIENT_CONFIG::TDriver3D driver, CWnd *pParent /*=nullptr*/)
    : CBaseDialog(CDriverInformationDlg::IDD, pParent)
    , m_Driver(driver)
{
	//{{AFX_DATA_INIT(CDriverInformationDlg)
	//}}AFX_DATA_INIT
}

// ***************************************************************************

BEGIN_MESSAGE_MAP(CDriverInformationDlg, CBaseDialog)
	//{{AFX_MSG_MAP(CDriverInformationDlg)
	ON_WM_CTLCOLOR()
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()

// ***************************************************************************

BOOL CDriverInformationDlg::OnInitDialog()
{
	// The texts of the template that depend on the driver (its name, and what its device is told by) are named by
	// their keys here, before the keys of the dialog are remembered
	::SetDlgItemTextA(m_hWnd, IDC_DRV_GROUP, CLIENT_CONFIG::getDriver3DTextKey(m_Driver));
	for (uint i = 0; i < CLIENT_CONFIG::DriverPageRowCount; ++i)
		::SetDlgItemTextA(m_hWnd, s_Labels[1 + i], CLIENT_CONFIG::getDriverPageRowKey(m_Driver, i));

	CBaseDialog::OnInitDialog();

	return TRUE; // return TRUE unless you set the focus to a control
	             // EXCEPTION: OCX Property Pages should return FALSE
}

// ***************************************************************************

void CDriverInformationDlg::retranslateTexts()
{
	const CLIENT_CONFIG::CDriverProbeResult &result = theApp.getSystem().Probes.getResult(m_Driver);
	setText(IDC_DRV_STATE, CLIENT_CONFIG::getDriverStateText(result));
	for (uint i = 0; i < CLIENT_CONFIG::DriverPageRowCount; ++i)
		setText(s_Values[1 + i], CLIENT_CONFIG::getDriverPageRowValue(m_Driver, result, i));

	// the report is set again only when it changed: the player may be reading it, somewhere down the text
	std::string report = CLIENT_CONFIG::getDriverReportText(result);
	if (report != m_Report)
	{
		m_Report = report;
		// the lines of a text box of the system end with a carriage return and a line feed
		std::string text;
		text.reserve(report.size() + report.size() / 16);
		for (size_t i = 0; i < report.size(); ++i)
		{
			if (report[i] == '\n')
				text += '\r';
			text += report[i];
		}
		setText(IDC_DRV_REPORT, text);
	}
}

// ***************************************************************************

HBRUSH CDriverInformationDlg::OnCtlColor(CDC *pDC, CWnd *pWnd, UINT nCtlColor)
{
	// The report is a text that can be selected and copied, not a field that is disabled: it has the colours of a
	// field
	if (pWnd->GetDlgCtrlID() == IDC_DRV_REPORT)
	{
		pDC->SetTextColor(::GetSysColor(COLOR_WINDOWTEXT));
		pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
		return ::GetSysColorBrush(COLOR_WINDOW);
	}
	return CBaseDialog::OnCtlColor(pDC, pWnd, nCtlColor);
}

// ***************************************************************************

void CDriverInformationDlg::layout()
{
	// the group box takes the page
	CFormLayout form = getLayout();
	const int x = FORM::PageMargin;
	const int width = FORM::PageWidth - 2 * FORM::PageMargin;
	const int innerX = x + FORM::GroupLeft;
	const int innerWidth = width - FORM::GroupLeft - FORM::GroupRight;
	const int bottom = FORM::PageHeight - FORM::PageMargin - FORM::GroupBottom;
	form.place(GetDlgItem(IDC_DRV_GROUP), x, FORM::PageMargin, width, FORM::PageHeight - 2 * FORM::PageMargin);

	// the report has what the rows above it leave
	int y = layoutInfoRows(form, s_Labels, s_Values, s_RowCount, innerX, FORM::PageMargin + FORM::GroupTop, innerWidth) + FORM::Spacing;
	y += form.placeText(GetDlgItem(IDC_DRV_GPU_NOTE), innerX, y, innerWidth) + FORM::Spacing;
	y += form.placeText(GetDlgItem(IDC_DRV_REPORT_TEXT), innerX, y, innerWidth) + FORM::Spacing;
	CWnd *report = GetDlgItem(IDC_DRV_REPORT);
	form.place(report, innerX, y, innerWidth, bottom - y);

	CRect textRect;
	report->GetClientRect(&textRect);
	int margin = FormMetrics.toPixels(s_TextMargin);
	textRect.DeflateRect(margin, margin, 0, 0);
	report->SendMessage(EM_SETRECT, 0, (LPARAM)&textRect);
}
