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

// general_dlg.cpp : implementation file
//

#include "StdAfx.h"
#include "client_config.h"
#include "general_dlg.h"
#include "client_configDlg.h"

#include "client_config_common/localization.h"
#include "client_config_common/settings.h"

// ***************************************************************************
// CGeneralDlg dialog
// ***************************************************************************

CGeneralDlg::CGeneralDlg(CWnd *pParent /*=nullptr*/)
    : CBaseDialog(CGeneralDlg::IDD, pParent)
    , m_Language(-1)
{
	//{{AFX_DATA_INIT(CGeneralDlg)
	//}}AFX_DATA_INIT
}

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CGeneralDlg, CBaseDialog)
	//{{AFX_MSG_MAP(CGeneralDlg)
	ON_BN_CLICKED(IDC_SLEEP, OnSleep)
	ON_BN_CLICKED(IDC_SAVE_CONFIG, OnSaveConfig)
	ON_CBN_SELCHANGE(IDC_LANGUAGE, OnSelchangeLanguage)
	ON_CBN_CLOSEUP(IDC_LANGUAGE, OnSelchangeLanguage)
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************
// CGeneralDlg message handlers
// ***************************************************************************

BOOL CGeneralDlg::OnInitDialog()
{
	CBaseDialog::OnInitDialog();

	// the languages of the game, each under its own name
	const std::vector<CLIENT_CONFIG::CLanguage> &languages = CLIENT_CONFIG::getLanguages();
	for (size_t i = 0; i < languages.size(); ++i)
	{
		::SendDlgItemMessageW(m_hWnd, IDC_LANGUAGE, CB_ADDSTRING, 0, (LPARAM)nlUtf8ToWide(languages[i].Name));
		m_LanguageCodes.push_back(languages[i].Code);
	}

	return TRUE; // return TRUE unless you set the focus to a control
	             // EXCEPTION: OCX Property Pages should return FALSE
}

// ***************************************************************************

void CGeneralDlg::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	int index = -1;
	for (size_t i = 0; i < m_LanguageCodes.size(); ++i)
	{
		if (m_LanguageCodes[i] == settings.LanguageCode)
			index = (int)i;
	}
	if (index < 0)
	{
		// a language of the file the game does not have: it is shown as it is written, and stays until another
		// one is chosen
		::SendDlgItemMessageW(m_hWnd, IDC_LANGUAGE, CB_ADDSTRING, 0, (LPARAM)nlUtf8ToWide(settings.LanguageCode));
		m_LanguageCodes.push_back(settings.LanguageCode);
		index = (int)m_LanguageCodes.size() - 1;
	}
	::SendDlgItemMessageW(m_hWnd, IDC_LANGUAGE, CB_SETCURSEL, index, 0);
	m_Language = index;

	CheckDlgButton(IDC_SAVE_CONFIG, settings.SaveConfig ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_SLEEP, settings.LowPriority ? BST_CHECKED : BST_UNCHECKED);
}

// ***************************************************************************

void CGeneralDlg::save(CLIENT_CONFIG::CSettings &settings) const
{
	int index = (int)::SendDlgItemMessageW(m_hWnd, IDC_LANGUAGE, CB_GETCURSEL, 0, 0);
	if (index >= 0 && index < (int)m_LanguageCodes.size())
		settings.LanguageCode = m_LanguageCodes[index];
	settings.SaveConfig = IsDlgButtonChecked(IDC_SAVE_CONFIG) == BST_CHECKED;
	settings.LowPriority = IsDlgButtonChecked(IDC_SLEEP) == BST_CHECKED;
}

// ***************************************************************************

void CGeneralDlg::layout()
{
	// the space under the list of languages
	const int languageSpace = 17;

	CFormLayout form = getLayout();
	const int x = FORM::PageMargin;
	const int width = FORM::PageWidth - 2 * FORM::PageMargin;
	int y = FORM::PageMargin;

	y += form.placeText(GetDlgItem(IDC_LANGUAGE_TEXT), x, y, width) + FORM::Spacing;
	form.placeCombo(GetDlgItem(IDC_LANGUAGE), x, y, width, FORM::FieldHeight);
	y += FORM::FieldHeight + FORM::Spacing + languageSpace;
	form.placeCheck(GetDlgItem(IDC_SAVE_CONFIG), x, y, width);

	// the advanced settings are at the bottom of the page
	CWnd *sleep = GetDlgItem(IDC_SLEEP);
	const int innerX = x + FORM::GroupLeft;
	const int innerWidth = width - FORM::GroupLeft - FORM::GroupRight;
	int groupHeight = FORM::GroupTop + form.checkHeight(sleep, innerX, innerWidth) + FORM::GroupBottom;
	int groupY = FORM::PageHeight - FORM::PageMargin - groupHeight;
	form.place(GetDlgItem(IDC_ADVANCED_GROUP), x, groupY, width, groupHeight);
	form.placeCheck(sleep, innerX, groupY + FORM::GroupTop, innerWidth);
}

// ***************************************************************************

void CGeneralDlg::OnSleep()
{
	changed();
}

// ***************************************************************************

void CGeneralDlg::OnSaveConfig()
{
	changed();
}

// ***************************************************************************

void CGeneralDlg::OnSelchangeLanguage()
{
	// while the list is open, the player is looking through it: the choice is the one the list closes with
	if (::SendDlgItemMessageW(m_hWnd, IDC_LANGUAGE, CB_GETDROPPEDSTATE, 0, 0))
		return;
	int index = (int)::SendDlgItemMessageW(m_hWnd, IDC_LANGUAGE, CB_GETCURSEL, 0, 0);
	if (isLoading() || index < 0 || index >= (int)m_LanguageCodes.size() || index == m_Language)
		return;
	m_Language = index;

	// Localize the windows
	((CClient_configDlg *)GetParent())->onLanguageSelected(m_LanguageCodes[index]);
	changed();
}

// ***************************************************************************
