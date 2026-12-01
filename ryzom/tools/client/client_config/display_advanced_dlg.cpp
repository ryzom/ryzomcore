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

// display_advanced_dlg.cpp : implementation file
//

#include "StdAfx.h"
#include "client_config.h"
#include "display_advanced_dlg.h"

#include "client_config_common/settings.h"

// ***************************************************************************
// CDisplayAdvancedDlg dialog
// ***************************************************************************

CDisplayAdvancedDlg::CDisplayAdvancedDlg(CWnd *pParent /*=nullptr*/)
    : CBaseDialog(CDisplayAdvancedDlg::IDD, pParent)
{
	//{{AFX_DATA_INIT(CDisplayAdvancedDlg)
	//}}AFX_DATA_INIT
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CDisplayAdvancedDlg, CBaseDialog)
	//{{AFX_MSG_MAP(CDisplayAdvancedDlg)
	ON_BN_CLICKED(IDC_DISABLE_AGP_VERTICES, OnDisableAgpVertices)
	ON_BN_CLICKED(IDC_DISABLE_TEXTURE_SHADERS, OnDisableTextureShaders)
	ON_BN_CLICKED(IDC_DISABLE_VERTEX_PROGRAM, OnDisableVertexProgram)
	ON_BN_CLICKED(IDC_FORCE_DXTC, OnForceDxtc)
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************

void CDisplayAdvancedDlg::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	CheckDlgButton(IDC_FORCE_DXTC, settings.DisableTextureCompression ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_DISABLE_VERTEX_PROGRAM, settings.DisableVertexProgram ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_DISABLE_AGP_VERTICES, settings.DisableVertexAGP ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_DISABLE_TEXTURE_SHADERS, settings.DisableTextureShader ? BST_CHECKED : BST_UNCHECKED);
}

// ***************************************************************************

void CDisplayAdvancedDlg::save(CLIENT_CONFIG::CSettings &settings) const
{
	settings.DisableTextureCompression = IsDlgButtonChecked(IDC_FORCE_DXTC) == BST_CHECKED;
	settings.DisableVertexProgram = IsDlgButtonChecked(IDC_DISABLE_VERTEX_PROGRAM) == BST_CHECKED;
	settings.DisableVertexAGP = IsDlgButtonChecked(IDC_DISABLE_AGP_VERTICES) == BST_CHECKED;
	settings.DisableTextureShader = IsDlgButtonChecked(IDC_DISABLE_TEXTURE_SHADERS) == BST_CHECKED;
}

// ***************************************************************************

void CDisplayAdvancedDlg::layout()
{
	CFormLayout form = getLayout();
	const int x = FORM::PageMargin;
	const int width = FORM::PageWidth - 2 * FORM::PageMargin;
	int y = FORM::PageMargin;

	y += form.placeText(GetDlgItem(IDC_ADVANCED_TEXT), x, y, width) + FORM::Spacing;
	y += form.placeCheck(GetDlgItem(IDC_FORCE_DXTC), x, y, width) + FORM::Spacing;
	y += form.placeCheck(GetDlgItem(IDC_DISABLE_VERTEX_PROGRAM), x, y, width) + FORM::Spacing;
	y += form.placeCheck(GetDlgItem(IDC_DISABLE_AGP_VERTICES), x, y, width) + FORM::Spacing;
	form.placeCheck(GetDlgItem(IDC_DISABLE_TEXTURE_SHADERS), x, y, width);
}

// ***************************************************************************
// CDisplayAdvancedDlg message handlers
// ***************************************************************************

void CDisplayAdvancedDlg::OnDisableAgpVertices()
{
	changed();
}

// ***************************************************************************

void CDisplayAdvancedDlg::OnDisableTextureShaders()
{
	changed();
}

// ***************************************************************************

void CDisplayAdvancedDlg::OnDisableVertexProgram()
{
	changed();
}

// ***************************************************************************

void CDisplayAdvancedDlg::OnForceDxtc()
{
	changed();
}

// ***************************************************************************
