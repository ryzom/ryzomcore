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

// display_information_gl_dlg.cpp : implementation file
//

#include "StdAfx.h"
#include "client_config.h"
#include "display_information_gl_dlg.h"

// ***************************************************************************

namespace {

const int s_RowCount = 3;
const int s_Labels[s_RowCount] = { IDC_GL_VENDOR_TEXT, IDC_GL_RENDERER_TEXT, IDC_GL_VERSION_TEXT };
const int s_Values[s_RowCount] = { IDC_GL_VENDOR, IDC_GL_RENDERER, IDC_GL_VERSION };

/// Around the text of the list of extensions, as the text box of the Qt tool has it
const int s_TextMargin = 2;

} /* anonymous namespace */

// ***************************************************************************
// CDisplayInformationGlDlg dialog
// ***************************************************************************

CDisplayInformationGlDlg::CDisplayInformationGlDlg(CWnd *pParent /*=nullptr*/)
    : CBaseDialog(CDisplayInformationGlDlg::IDD, pParent)
{
	//{{AFX_DATA_INIT(CDisplayInformationGlDlg)
	//}}AFX_DATA_INIT
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CDisplayInformationGlDlg, CBaseDialog)
	//{{AFX_MSG_MAP(CDisplayInformationGlDlg)
	ON_WM_CTLCOLOR()
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************
// CDisplayInformationGlDlg message handlers
// ***************************************************************************

BOOL CDisplayInformationGlDlg::OnInitDialog()
{
	CBaseDialog::OnInitDialog();

	const CLIENT_CONFIG::CHardware::COpenGLInfo &info = theApp.getSystem().Hardware.getOpenGLInfo();
	setText(IDC_GL_VENDOR, info.Vendor);
	setText(IDC_GL_RENDERER, info.Renderer);
	setText(IDC_GL_VERSION, info.Version);

	// one extension per line, in the order of the library (sorted)
	std::string extensions;
	for (size_t i = 0; i < info.Extensions.size(); ++i)
	{
		if (i)
			extensions += "\r\n";
		extensions += info.Extensions[i];
	}
	setText(IDC_EXTENSION, extensions);

	return TRUE; // return TRUE unless you set the focus to a control
	             // EXCEPTION: OCX Property Pages should return FALSE
}

// ***************************************************************************

HBRUSH CDisplayInformationGlDlg::OnCtlColor(CDC *pDC, CWnd *pWnd, UINT nCtlColor)
{
	// The list of extensions is a text that can be selected and copied, not a field that is disabled: it has
	// the colours of a field
	if (pWnd->GetDlgCtrlID() == IDC_EXTENSION)
	{
		pDC->SetTextColor(::GetSysColor(COLOR_WINDOWTEXT));
		pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
		return ::GetSysColorBrush(COLOR_WINDOW);
	}
	return CBaseDialog::OnCtlColor(pDC, pWnd, nCtlColor);
}

// ***************************************************************************

void CDisplayInformationGlDlg::layout()
{
	// the group box takes the page
	CFormLayout form = getLayout();
	const int x = FORM::PageMargin;
	const int width = FORM::PageWidth - 2 * FORM::PageMargin;
	const int innerX = x + FORM::GroupLeft;
	const int innerWidth = width - FORM::GroupLeft - FORM::GroupRight;
	const int bottom = FORM::PageHeight - FORM::PageMargin - FORM::GroupBottom;
	form.place(GetDlgItem(IDC_GL_GROUP), x, FORM::PageMargin, width, FORM::PageHeight - 2 * FORM::PageMargin);

	// the extensions have what the rows above them leave
	int y = layoutInfoRows(form, s_Labels, s_Values, s_RowCount, innerX, FORM::PageMargin + FORM::GroupTop, innerWidth) + FORM::Spacing;
	y += form.placeText(GetDlgItem(IDC_EXTENSION_TEXT), innerX, y, innerWidth) + FORM::Spacing;
	CWnd *extensions = GetDlgItem(IDC_EXTENSION);
	form.place(extensions, innerX, y, innerWidth, bottom - y);

	CRect textRect;
	extensions->GetClientRect(&textRect);
	int margin = FormMetrics.toPixels(s_TextMargin);
	textRect.DeflateRect(margin, margin, 0, 0);
	extensions->SendMessage(EM_SETRECT, 0, (LPARAM)&textRect);
}

// ***************************************************************************
